#pragma once

#include "config.hpp"
#include "dsp.hpp"
#include "log.hpp"
#include "radio_click.hpp"
#include "radio_input.hpp"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

namespace pv {

struct Pose {
  Vec3 pos{};
  int env = PV_ENV_SURFACE;
  int radio_ptt = 0;  // bitmask: PV_RADIO_TX(1) | PV_RADIO_VEHICLE(2) | PV_RADIO_BASE(4)
  bool valid = false;
  // True once Lua or native UWEVoiceChat published a real world pose (not a mute seed).
  bool from_lua = false;
};

class EngineState {
 public:
  void SetConfig(const Config& cfg) {
    std::lock_guard<std::mutex> lock(mu_);
    cfg_ = cfg;
  }

  void SetRadioKey(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    cfg_.radio_key = key;
  }

  void SetSelfMute(bool muted) {
    std::lock_guard<std::mutex> lock(mu_);
    self_mute_ = muted;
  }

  bool SelfMute() const {
    std::lock_guard<std::mutex> lock(mu_);
    return self_mute_;
  }

  Config GetConfig() const {
    std::lock_guard<std::mutex> lock(mu_);
    return cfg_;
  }

  void SetLocal(double x, double y, double z, int env, int radio_ptt) {
    bool edge = false;
    bool press = false;
    float click_ms = 70.f;
    {
      std::lock_guard<std::mutex> lock(mu_);
      int next_flags = radio_ptt >= 0 ? radio_ptt : 0;
      if (self_mute_) {
        next_flags = 0;
      } else if (PollRadioKeyHeld(cfg_)) {
        next_flags |= PV_RADIO_TX;
      }
      const bool next_tx = (next_flags & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
      const bool prev_tx = (local_.radio_ptt & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
      local_.pos = {x, y, z};
      local_.env = env;
      if (prev_tx != next_tx) {
        edge = true;
        press = next_tx;
        click_ms = cfg_.radio_click_ms > 10.f ? cfg_.radio_click_ms : 70.f;
        QueueTxClickLocked(press, click_ms);
      }
      local_.radio_ptt = next_flags;
      local_.valid = true;
      local_.from_lua = true;
    }
    if (edge) {
      PlayLocalRadioClick(press);
    }
  }

  void SetLocalNativePosIfUnset(double x, double y, double z) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!local_.from_lua) {
      local_.pos = {x, y, z};
      local_.valid = true;
    }
  }

  void SetRadio(int radio_ptt) {
    bool edge = false;
    bool press = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      int next_flags = radio_ptt >= 0 ? radio_ptt : 0;
      if (self_mute_) {
        next_flags = 0;
      } else if (PollRadioKeyHeld(cfg_)) {
        next_flags |= PV_RADIO_TX;
      }
      const bool next_tx = (next_flags & PV_RADIO_TX) != 0;
      const int preserved_context = local_.radio_ptt & (PV_RADIO_VEHICLE | PV_RADIO_BASE);
      const int combined =
          (next_flags > 1) ? next_flags : (preserved_context | (next_tx ? PV_RADIO_TX : 0));
      const bool prev_active = (local_.radio_ptt & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
      const bool next_active = (combined & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
      if (prev_active != next_active) {
        edge = true;
        press = next_active;
        const float click_ms = cfg_.radio_click_ms > 10.f ? cfg_.radio_click_ms : 70.f;
        QueueTxClickLocked(press, click_ms);
      }
      local_.radio_ptt = combined;
    }
    if (edge) {
      PlayLocalRadioClick(press);
    }
  }

  // Called every frame from PV_Tick() in C++ so radio PTT responds immediately at 60+ Hz
  // even independent of Lua's async tick thread.
  bool SyncHardwareRadioKey(int& out_flags, std::string& out_key) {
    bool edge = false;
    bool press = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      out_key = cfg_.radio_key;
      const bool hw_down = !self_mute_ && PollRadioKeyHeld(cfg_);
      const int preserved_context = local_.radio_ptt & (PV_RADIO_VEHICLE | PV_RADIO_BASE);
      const int next_flags = self_mute_ ? 0 : (preserved_context | (hw_down ? PV_RADIO_TX : 0));
      const bool prev_active = (local_.radio_ptt & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
      const bool next_active = (next_flags & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
      if (prev_active != next_active) {
        edge = true;
        press = next_active;
        const float click_ms = cfg_.radio_click_ms > 10.f ? cfg_.radio_click_ms : 70.f;
        QueueTxClickLocked(press, click_ms);
      }
      local_.radio_ptt = next_flags;
      out_flags = next_flags;
    }
    if (edge) {
      PlayLocalRadioClick(press);
    }
    return edge;
  }

  // Poll Win32 key state (Proton-safe). Returns true if radio PTT is held.
  bool PollRadioKey() const {
    Config cfg;
    {
      std::lock_guard<std::mutex> lock(mu_);
      cfg = cfg_;
    }
    return PollRadioKeyHeld(cfg);
  }

  void SetRemote(uint64_t user_id, double x, double y, double z, int env, int radio_ptt) {
    std::lock_guard<std::mutex> lock(mu_);
    const int flags = radio_ptt >= 0 ? radio_ptt : 0;
    lua_radio_[user_id] = flags;
    auto& p = remotes_[user_id];
    p.pos = {x, y, z};
    p.env = env;
    p.from_lua = true;
    const int meta = meta_radio_.count(user_id) ? meta_radio_[user_id] : 0;
    const int next_flags = flags | (meta ? PV_RADIO_TX : 0);
    MaybeQueueRxClickLocked(user_id, (next_flags & PV_RADIO_TX) ? 1 : 0);
    p.radio_ptt = next_flags;
    p.valid = true;
  }

  // Update 3D position directly from native FUWEVoiceChatClient::Transform (60+ Hz)
  // while keeping Lua's environment & radio classification if already mapped.
  void UpdateNativeClientPose(uint64_t user_id, double x, double y, double z, bool has_valid_pos) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& p = remotes_[user_id];
    if (has_valid_pos && (std::fabs(x) > 0.01 || std::fabs(y) > 0.01 || std::fabs(z) > 0.01)) {
      p.pos = {x, y, z};
      p.from_lua = true;
      p.valid = true;
    } else if (!p.valid) {
      const double mute_dist = static_cast<double>(cfg_.proximity_max) * 1.25;
      p.pos = local_.valid ? Vec3{local_.pos.x + mute_dist, local_.pos.y, local_.pos.z}
                           : Vec3{mute_dist, 0, 0};
      p.env = local_.env;
      p.from_lua = false;
      p.valid = true;
    }
    const int lr = lua_radio_.count(user_id) ? lua_radio_[user_id] : 0;
    const int meta = meta_radio_.count(user_id) ? meta_radio_[user_id] : 0;
    p.radio_ptt = lr | (meta ? PV_RADIO_TX : 0);
  }

  // Compute virtual FMOD 3D coordinates for Hook_Update3DAttributes:
  // - Radio / VehicleRadio: place right at local listener position (zero FMOD distance attenuation).
  // - Proximity modes: place 1.5m (150 cm) from listener along the exact 3D unit vector toward speaker
  //   so FMOD renders true 3D directional panning without fighting our custom distance/medium gain.
  bool ComputeVirtual3DPosition(uint64_t user_id, const Vec3& raw_pos, Vec3& out_pos) const {
    std::lock_guard<std::mutex> lock(mu_);
    if (!local_.valid) {
      out_pos = raw_pos;
      return false;
    }
    const auto it = remotes_.find(user_id);
    const int lr = lua_radio_.count(user_id) ? lua_radio_.at(user_id) : 0;
    const int meta = meta_radio_.count(user_id) ? meta_radio_.at(user_id) : 0;
    const bool is_radio_tx = ((lr | (meta ? PV_RADIO_TX : 0)) & PV_RADIO_TX) != 0 ||
                             ((local_.radio_ptt & PV_RADIO_TX) != 0);
    if (is_radio_tx) {
      out_pos = local_.pos;
      return true;
    }
    const Vec3 spk = (it != remotes_.end() && it->second.valid && it->second.from_lua)
                         ? it->second.pos
                         : raw_pos;
    const double dx = spk.x - local_.pos.x;
    const double dy = spk.y - local_.pos.y;
    const double dz = spk.z - local_.pos.z;
    const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (len < 1.0) {
      out_pos = local_.pos;
      return true;
    }
    // Keep within 150 cm in FMOD space so FMOD applies full directional panning with 1.0 distance gain.
    const double virtual_dist = (len < 150.0) ? len : 150.0;
    const double inv = virtual_dist / len;
    out_pos = {local_.pos.x + dx * inv, local_.pos.y + dy * inv, local_.pos.z + dz * inv};
    return true;
  }

  void EnsureOpenMicRemote(uint64_t user_id) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = remotes_.find(user_id);
    if (it != remotes_.end() && it->second.valid && it->second.from_lua) {
      return;
    }
    auto& p = remotes_[user_id];
    if (!p.valid || !p.from_lua) {
      const double mute_dist = static_cast<double>(cfg_.proximity_max) * 1.25;
      p.pos = local_.valid ? Vec3{local_.pos.x + mute_dist, local_.pos.y, local_.pos.z}
                           : Vec3{mute_dist, 0, 0};
      p.env = local_.env;
      p.from_lua = false;
    }
    const int meta = meta_radio_.count(user_id) ? meta_radio_[user_id] : 0;
    const int next = meta ? PV_RADIO_TX : 0;
    MaybeQueueRxClickLocked(user_id, next);
    p.radio_ptt = next;
    p.valid = true;
  }

  void SetRemoteMetaRadio(uint64_t user_id, int radio_ptt) {
    std::lock_guard<std::mutex> lock(mu_);
    meta_radio_[user_id] = radio_ptt ? 1 : 0;
    auto it = remotes_.find(user_id);
    const int lr = lua_radio_.count(user_id) ? lua_radio_[user_id] : 0;
    const int next_flags = lr | (meta_radio_[user_id] ? PV_RADIO_TX : 0);
    MaybeQueueRxClickLocked(user_id, (next_flags & PV_RADIO_TX) ? 1 : 0);
    if (it != remotes_.end()) {
      it->second.radio_ptt = next_flags;
    }
  }

  void ClearRemote(uint64_t user_id) {
    std::lock_guard<std::mutex> lock(mu_);
    remotes_.erase(user_id);
    lua_radio_.erase(user_id);
    meta_radio_.erase(user_id);
    dsp_.erase(user_id);
    rx_click_remaining_.erase(user_id);
    rx_click_press_.erase(user_id);
    last_remote_radio_.erase(user_id);
  }

  void ClearAllRemotes() {
    std::lock_guard<std::mutex> lock(mu_);
    remotes_.clear();
    lua_radio_.clear();
    meta_radio_.clear();
    dsp_.clear();
    rx_click_remaining_.clear();
    rx_click_press_.clear();
    last_remote_radio_.clear();
  }

  bool LocalRadio() const {
    std::lock_guard<std::mutex> lock(mu_);
    return (local_.radio_ptt & PV_RADIO_TX) != 0;
  }

  int LocalRadioFlags() const {
    std::lock_guard<std::mutex> lock(mu_);
    return local_.radio_ptt;
  }

  Pose Local() const {
    std::lock_guard<std::mutex> lock(mu_);
    return local_;
  }

  bool TryGetRemote(uint64_t user_id, Pose& out) const {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = remotes_.find(user_id);
    if (it == remotes_.end() || !it->second.valid) {
      return false;
    }
    out = it->second;
    return true;
  }

  void ProcessReceived(uint64_t user_id, int16_t* data, size_t samples_per_channel, int sample_rate,
                       size_t channels) {
    PerUserDspState local_st;
    {
      std::lock_guard<std::mutex> lock(mu_);
      local_st = dsp_[user_id];
    }

    // Detect in-band 2475 Hz CTCSS radio pilot tone from remote sender and notch it out.
    const bool carrier_detected =
        DetectAndStripRadioPilot(local_st, data, samples_per_channel, sample_rate, channels);

    Config cfg;
    Pose local;
    Pose remote;
    bool have_remote = false;
    int rx_click_left = 0;
    bool rx_click_press = true;
    int monitor_left = 0;
    bool monitor_press = true;
    uint32_t static_rng = local_st.rng;
    {
      std::lock_guard<std::mutex> lock(mu_);
      cfg = cfg_;
      local = local_;

      // Update meta_radio_ from in-band pilot detection so long-range radio works automatically.
      const int prev_meta = meta_radio_.count(user_id) ? meta_radio_[user_id] : 0;
      const int next_meta = carrier_detected ? 1 : prev_meta;
      if (carrier_detected != (prev_meta != 0)) {
        meta_radio_[user_id] = carrier_detected ? 1 : 0;
        const int lr = lua_radio_.count(user_id) ? lua_radio_[user_id] : 0;
        const int next_flags = lr | (carrier_detected ? PV_RADIO_TX : 0);
        MaybeQueueRxClickLocked(user_id, (next_flags & PV_RADIO_TX) ? 1 : 0);
        if (remotes_.count(user_id)) {
          remotes_[user_id].radio_ptt = next_flags;
        }
      }
      (void)next_meta;

      const auto it = remotes_.find(user_id);
      if (it != remotes_.end() && it->second.valid) {
        remote = it->second;
        if (carrier_detected) {
          remote.radio_ptt |= PV_RADIO_TX;
        }
        have_remote = true;
      } else if ((meta_radio_.count(user_id) && meta_radio_[user_id]) || carrier_detected) {
        remote.valid = true;
        remote.radio_ptt = PV_RADIO_TX;
        remote.env = local.env;
        remote.pos = local.pos;
        have_remote = true;
      } else if (cfg.lobby_voice_fallback) {
        auto& seeded = remotes_[user_id];
        if (!seeded.from_lua) {
          const double mute_dist = static_cast<double>(cfg.proximity_max) * 1.25;
          seeded.pos = local.valid ? Vec3{local.pos.x + mute_dist, local.pos.y, local.pos.z}
                                   : Vec3{mute_dist, 0, 0};
          seeded.env = local.env;
          seeded.radio_ptt = 0;
          seeded.from_lua = false;
          seeded.valid = true;
        }
        remote = seeded;
        have_remote = seeded.valid;
      }

      if (have_remote) {
        auto cit = rx_click_remaining_.find(user_id);
        if (cit != rx_click_remaining_.end() && cit->second > 0) {
          rx_click_left = cit->second;
          rx_click_press = rx_click_press_[user_id];
        }
      }

      // Local TX sidetone into the first active receive stream this period.
      if (monitor_click_remaining_ > 0 && !monitor_click_consumed_) {
        monitor_left = monitor_click_remaining_;
        monitor_press = monitor_click_press_;
        monitor_click_consumed_ = true;
      }
    }

    if (!have_remote) {
      const size_t n = samples_per_channel * channels;
      for (size_t i = 0; i < n; ++i) {
        data[i] = 0;
      }
      return;
    }

    const bool remote_keyed = (remote.radio_ptt & PV_RADIO_TX) != 0;
    const bool local_keyed = (local.radio_ptt & PV_RADIO_TX) != 0;
    MixParams mix = ComputeMixEx(cfg, local.pos, local.env, local.radio_ptt, remote.pos, remote.env,
                                 remote.radio_ptt);

    // Local PTT: radio coloration, but keep proximity distance gain (never force full volume).
    if (!remote_keyed && local_keyed) {
      MixParams prox = ComputeMixEx(cfg, local.pos, local.env, 0, remote.pos, remote.env, 0);
      mix.mode = ((local.radio_ptt & PV_RADIO_VEHICLE) != 0 || local.env == PV_ENV_VEHICLE)
                     ? MixMode::VehicleRadio
                     : MixMode::Radio;
      mix.gain = prox.gain > 0.05f ? prox.gain : 0.05f;
      mix.use_band = true;
      mix.band_low = cfg.radio_band_low_hz;
      mix.band_high = cfg.radio_band_high_hz;
    }

    // Periodic diagnostics so we can verify attenuation tracks world distance.
    {
      static thread_local uint64_t s_log_n = 0;
      if ((++s_log_n % 200) == 0) {
        const float dist = Distance(local.pos, remote.pos);
        Log("mix uid=%llu dist=%.0f gain=%.3f mode=%d lua=%d radio_flags=%d local_env=%d "
            "remote_env=%d local=(%.0f,%.0f,%.0f) remote=(%.0f,%.0f,%.0f)",
            static_cast<unsigned long long>(user_id), dist, mix.gain, static_cast<int>(mix.mode),
            remote.from_lua ? 1 : 0, remote.radio_ptt, local.env, remote.env, local.pos.x,
            local.pos.y, local.pos.z, remote.pos.x, remote.pos.y, remote.pos.z);
      }
    }

    ApplyReceiveDsp(cfg, local_st, mix, data, samples_per_channel, sample_rate, channels);

    if ((mix.mode == MixMode::Radio || mix.mode == MixMode::VehicleRadio) &&
        cfg.radio_static_bed > 0.f) {
      const float bed =
          (mix.mode == MixMode::VehicleRadio) ? (cfg.radio_static_bed * 0.6f) : cfg.radio_static_bed;
      MixRadioStatic(data, samples_per_channel, channels, bed, static_rng);
      local_st.rng = static_rng;
    }

    if (rx_click_left > 0) {
      MixRadioClick(data, samples_per_channel, sample_rate, channels, rx_click_press, rx_click_left);
    }
    if (monitor_left > 0) {
      MixRadioClick(data, samples_per_channel, sample_rate, channels, monitor_press, monitor_left);
    }

    {
      std::lock_guard<std::mutex> lock(mu_);
      dsp_[user_id] = local_st;
      if (rx_click_remaining_.count(user_id)) {
        rx_click_remaining_[user_id] = rx_click_left;
      }
      if (monitor_click_consumed_) {
        monitor_click_remaining_ = monitor_left;
        if (monitor_click_remaining_ <= 0) {
          monitor_click_consumed_ = false;
        }
      }
    }
  }

  void ProcessCaptured(int16_t* data, size_t samples_per_channel, int sample_rate, size_t channels) {
    Config cfg;
    bool radio = false;
    bool muted = false;
    int click_left = 0;
    bool click_press = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      cfg = cfg_;
      muted = self_mute_;
      radio = (local_.radio_ptt & PV_RADIO_TX) != 0;
      click_left = click_samples_remaining_;
      click_press = click_press_;
      monitor_click_consumed_ = false;
    }

    if (muted && data) {
      const size_t n = samples_per_channel * channels;
      for (size_t i = 0; i < n; ++i) {
        data[i] = 0;
      }
      return;
    }

    // TX kerchunk on the wire so peers hear the keyclick.
    if (click_left > 0 && data) {
      MixRadioClick(data, samples_per_channel, sample_rate, channels, click_press, click_left);
      std::lock_guard<std::mutex> lock(mu_);
      click_samples_remaining_ = click_left;
    }

    if (!radio) {
      // Open mic for proximity — no radio TX coloring or pilot tone.
      return;
    }

    PerUserDspState local_st;
    {
      std::lock_guard<std::mutex> lock(mu_);
      local_st = capture_dsp_;
    }
    ApplyRadioTx(cfg, local_st, data, samples_per_channel, sample_rate, channels);
    if (cfg.radio_noise_level > 0.f) {
      MixRadioStatic(data, samples_per_channel, channels, cfg.radio_noise_level * 0.25f, local_st.rng);
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      capture_dsp_ = local_st;
    }
  }

  std::string StatusLine() const {
    std::lock_guard<std::mutex> lock(mu_);
    size_t mapped = 0;
    float nearest = -1.f;
    for (const auto& [id, p] : remotes_) {
      (void)id;
      if (!p.valid) {
        continue;
      }
      if (p.from_lua) {
        ++mapped;
      }
      if (local_.valid) {
        const float d = Distance(local_.pos, p.pos);
        if (nearest < 0.f || d < nearest) {
          nearest = d;
        }
      }
    }
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "local_env=%d radio=%d remotes=%zu mapped=%zu nearest=%.0f backend=uwe_native",
                  local_.env, local_.radio_ptt, remotes_.size(), mapped, nearest);
    return std::string(buf);
  }

 private:
  void QueueTxClickLocked(bool press, float click_ms) {
    const int rate = 48000;
    const float min_ms = press ? 115.f : 130.f;
    const float dur_ms = click_ms > min_ms ? click_ms : min_ms;
    const int n = static_cast<int>(rate * (dur_ms / 1000.f));
    click_samples_remaining_ = n > 0 ? n : 1;
    click_press_ = press;
    monitor_click_remaining_ = click_samples_remaining_;
    monitor_click_press_ = press;
    monitor_click_consumed_ = false;
  }

  void MaybeQueueRxClickLocked(uint64_t user_id, int next_radio) {
    const int prev = last_remote_radio_.count(user_id) ? last_remote_radio_[user_id] : -1;
    if (prev == next_radio) {
      return;
    }
    last_remote_radio_[user_id] = next_radio;
    if (prev < 0 && next_radio == 0) {
      return;  // initial idle — no release beep
    }
    const bool press = next_radio != 0;
    const float min_ms = press ? 115.f : 130.f;
    const float click_ms = cfg_.radio_click_ms > min_ms ? cfg_.radio_click_ms : min_ms;
    const int rate = 48000;
    rx_click_remaining_[user_id] = static_cast<int>(rate * (click_ms / 1000.f));
    rx_click_press_[user_id] = press;
  }

  mutable std::mutex mu_;
  Config cfg_{};
  Pose local_{};
  bool self_mute_ = false;
  std::unordered_map<uint64_t, Pose> remotes_;
  std::unordered_map<uint64_t, int> lua_radio_;
  std::unordered_map<uint64_t, int> meta_radio_;
  std::unordered_map<uint64_t, PerUserDspState> dsp_;
  std::unordered_map<uint64_t, int> last_remote_radio_;
  std::unordered_map<uint64_t, int> rx_click_remaining_;
  std::unordered_map<uint64_t, bool> rx_click_press_;
  PerUserDspState capture_dsp_{};
  int click_samples_remaining_ = 0;
  bool click_press_ = true;
  int monitor_click_remaining_ = 0;
  bool monitor_click_press_ = true;
  bool monitor_click_consumed_ = false;
};

}  // namespace pv

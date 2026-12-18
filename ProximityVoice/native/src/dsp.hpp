#pragma once

#include "config.hpp"
#include "proximity_voice_api.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace pv {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRadioPilotHz = 2475.f;
constexpr float kRadioPilotAmp = 0.028f;

struct Vec3 {
  double x = 0;
  double y = 0;
  double z = 0;
};

inline float Distance(const Vec3& a, const Vec3& b) {
  const double dx = a.x - b.x;
  const double dy = a.y - b.y;
  const double dz = a.z - b.z;
  return static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
}

// One-pole low-pass: y += a * (x - y)
struct OnePoleLpf {
  float z = 0.f;
  float a = 1.f;

  void SetCutoff(float hz, float sample_rate) {
    if (hz <= 0.f || sample_rate <= 0.f) {
      a = 1.f;
      return;
    }
    const float x = std::exp(-2.f * kPi * hz / sample_rate);
    a = 1.f - x;
    if (a < 0.f) {
      a = 0.f;
    }
    if (a > 1.f) {
      a = 1.f;
    }
  }

  float Process(float x) {
    z += a * (x - z);
    return z;
  }

  void Reset() { z = 0.f; }
};

// One-pole high-pass via DC blocker style: y = x - lpf(x)
struct OnePoleHpf {
  OnePoleLpf lpf;

  void SetCutoff(float hz, float sample_rate) { lpf.SetCutoff(hz, sample_rate); }

  float Process(float x) { return x - lpf.Process(x); }

  void Reset() { lpf.Reset(); }
};

struct BandPass {
  OnePoleLpf lpf;
  OnePoleLpf lpf2;
  OnePoleHpf hpf;

  void SetBand(float low_hz, float high_hz, float sample_rate) {
    hpf.SetCutoff(low_hz, sample_rate);
    lpf.SetCutoff(high_hz, sample_rate);
    lpf2.SetCutoff(high_hz * 1.15f, sample_rate);
  }

  float Process(float x) { return lpf2.Process(lpf.Process(hpf.Process(x))); }

  void Reset() {
    lpf.Reset();
    lpf2.Reset();
    hpf.Reset();
  }
};

// 2-pole Biquad Notch filter (used to strip the 2475 Hz radio CTCSS pilot tone on RX).
struct BiquadNotch {
  float b0 = 1.f, b1 = 0.f, b2 = 0.f;
  float a1 = 0.f, a2 = 0.f;
  float z1 = 0.f, z2 = 0.f;
  float configured_sr = 0.f;

  void Configure(float freq_hz, float q, float sample_rate) {
    if (sample_rate <= 0.f || freq_hz <= 0.f || freq_hz >= sample_rate * 0.48f) {
      b0 = 1.f;
      b1 = b2 = a1 = a2 = 0.f;
      configured_sr = sample_rate;
      return;
    }
    const float w0 = 2.f * kPi * freq_hz / sample_rate;
    const float cos_w0 = std::cos(w0);
    const float sin_w0 = std::sin(w0);
    const float alpha = sin_w0 / (2.f * (q > 0.1f ? q : 10.f));
    const float inv_a0 = 1.f / (1.f + alpha);
    b0 = 1.f * inv_a0;
    b1 = (-2.f * cos_w0) * inv_a0;
    b2 = 1.f * inv_a0;
    a1 = (-2.f * cos_w0) * inv_a0;
    a2 = (1.f - alpha) * inv_a0;
    configured_sr = sample_rate;
  }

  float Process(float x) {
    const float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }

  void Reset() { z1 = z2 = 0.f; }
};

// Zero-allocation Schroeder metallic room / cabin reverb (2 parallel combs + 1 allpass).
struct RoomReverb {
  static constexpr int kComb1Len = 911;   // ~19.0 ms @ 48 kHz
  static constexpr int kComb2Len = 1361;  // ~28.4 ms @ 48 kHz
  static constexpr int kApLen = 241;      // ~5.0 ms @ 48 kHz

  float comb1[kComb1Len]{};
  float comb2[kComb2Len]{};
  float ap[kApLen]{};
  int idx1 = 0;
  int idx2 = 0;
  int idx_ap = 0;
  float damp1 = 0.f;
  float damp2 = 0.f;

  void Reset() {
    std::memset(comb1, 0, sizeof(comb1));
    std::memset(comb2, 0, sizeof(comb2));
    std::memset(ap, 0, sizeof(ap));
    idx1 = idx2 = idx_ap = 0;
    damp1 = damp2 = 0.f;
  }

  // feedback in [0.25 .. 0.65], wet_mix in [0.0 .. 0.4], short_cabin = tighter reflections
  float Process(float x, float feedback, float wet_mix, bool short_cabin) {
    if (wet_mix <= 0.001f) {
      return x;
    }
    const int len1 = short_cabin ? 521 : kComb1Len;
    const int len2 = short_cabin ? 787 : kComb2Len;
    if (idx1 >= len1) idx1 = 0;
    if (idx2 >= len2) idx2 = 0;

    const float out1 = comb1[idx1];
    const float out2 = comb2[idx2];
    damp1 = out1 * 0.68f + damp1 * 0.32f;
    damp2 = out2 * 0.68f + damp2 * 0.32f;
    comb1[idx1] = x + damp1 * feedback;
    comb2[idx2] = x + damp2 * (feedback * 0.92f);
    if (++idx1 >= len1) idx1 = 0;
    if (++idx2 >= len2) idx2 = 0;

    const float comb_sum = (out1 + out2) * 0.5f;
    const float buf_ap = ap[idx_ap];
    const float ap_in = comb_sum + buf_ap * 0.5f;
    const float wet = buf_ap - ap_in * 0.5f;
    ap[idx_ap] = ap_in;
    if (++idx_ap >= kApLen) idx_ap = 0;

    return x * (1.f - wet_mix * 0.35f) + wet * wet_mix;
  }
};

struct PerUserDspState {
  OnePoleLpf lpf;
  OnePoleLpf lpf2;
  OnePoleHpf hpf;
  BandPass band;
  BiquadNotch pilot_notch_l;
  BiquadNotch pilot_notch_r;
  RoomReverb reverb;
  float pilot_phase = 0.f;
  float pilot_i_env = 0.f;
  float pilot_q_env = 0.f;
  float total_rms_env = 0.f;
  int pilot_hold_frames = 0;
  float noise_phase = 0.f;
  uint32_t rng = 0xA5A5u;
  int last_mode = -1;
  float last_sr = 0.f;
  float last_lpf_hz = -1.f;
  float last_hpf_hz = -1.f;
  float last_band_low = -1.f;
  float last_band_high = -1.f;
  bool last_use_band = false;
};

inline float SoftClip(float x, float drive) {
  const float d = drive < 0.1f ? 0.1f : drive;
  const float y = std::tanh(x * d);
  return y / std::tanh(d);
}

inline float NextNoise(PerUserDspState& st) {
  st.rng = st.rng * 1664525u + 1013904223u;
  const float u = static_cast<float>(st.rng & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu);
  return u * 2.f - 1.f;
}

enum class MixMode {
  Mute,
  Surface,
  Underwater,
  CrossMedium,
  Interior,
  Wall,
  Radio,
  VehicleCabin,
  VehicleRadio,
};

struct MixParams {
  MixMode mode = MixMode::Mute;
  float gain = 0.f;
  float lpf_hz = 0.f;
  float hpf_hz = 0.f;
  bool use_band = false;
  float band_low = 0.f;
  float band_high = 0.f;
  float reverb_mix = 0.f;
  float extra_static = 0.f;
};

inline float DistanceGain(float dist, float min_d, float max_d) {
  if (max_d <= min_d) {
    return dist <= max_d ? 1.f : 0.f;
  }
  if (dist <= min_d) {
    return 1.f;
  }
  if (dist >= max_d) {
    return 0.f;
  }
  const float t = (dist - min_d) / (max_d - min_d);
  // Quadratic falloff for a natural proximity curve.
  const float g = 1.f - t;
  return g * g;
}

// Compute acoustic mix from local & remote poses, environments, and radio flags.
// remote_radio / radio_flags supports both boolean (true/false) and bitflags
// (PV_RADIO_TX=1, PV_RADIO_VEHICLE=2, PV_RADIO_BASE=4).
inline MixParams ComputeMixEx(const Config& cfg, const Vec3& local, int local_env,
                              int local_radio_flags, const Vec3& remote, int remote_env,
                              int remote_radio_flags) {
  MixParams p;
  const float dist = Distance(local, remote);
  const bool remote_tx = (remote_radio_flags & PV_RADIO_TX) != 0;
  const bool vehicle_radio =
      ((remote_radio_flags | local_radio_flags) & PV_RADIO_VEHICLE) != 0 ||
      local_env == PV_ENV_VEHICLE || remote_env == PV_ENV_VEHICLE;
  const bool base_radio = ((remote_radio_flags | local_radio_flags) & PV_RADIO_BASE) != 0;

  if (remote_tx) {
    p.mode = vehicle_radio ? MixMode::VehicleRadio : MixMode::Radio;
    p.gain = 1.f;
    p.use_band = true;
    p.band_low = vehicle_radio ? cfg.vehicle_radio_band_low_hz : cfg.radio_band_low_hz;
    p.band_high = vehicle_radio ? cfg.vehicle_radio_band_high_hz : cfg.radio_band_high_hz;

    // Range check & edge-of-range static degradation when unlimited radio range is disabled.
    float max_r = cfg.radio_max;
    if (base_radio && cfg.base_radio_max > max_r) {
      max_r = cfg.base_radio_max;
    } else if (vehicle_radio && cfg.vehicle_radio_max > max_r) {
      max_r = cfg.vehicle_radio_max;
    }
    if (!cfg.radio_unlimited_range && max_r > 0.f) {
      if (dist >= max_r) {
        p.mode = MixMode::Mute;
        p.gain = 0.f;
        return p;
      }
      const float ratio = dist / max_r;
      if (ratio > 0.6f) {
        const float deg = (ratio - 0.6f) / 0.4f;
        p.gain = 1.f - deg * 0.6f;
        p.extra_static = deg * cfg.radio_noise_level * 1.5f;
      }
    }
    return p;
  }

  const bool local_veh = local_env == PV_ENV_VEHICLE;
  const bool remote_veh = remote_env == PV_ENV_VEHICLE;
  const bool local_in = local_env == PV_ENV_INTERIOR;
  const bool remote_in = remote_env == PV_ENV_INTERIOR;
  const bool local_uw = local_env == PV_ENV_UNDERWATER;
  const bool remote_uw = remote_env == PV_ENV_UNDERWATER;

  // Both players inside a vehicle (same cabin if within vehicle_cabin_radius, else vehicle-to-vehicle hull/radio).
  if (local_veh && remote_veh) {
    if (dist <= cfg.vehicle_cabin_radius) {
      p.mode = MixMode::VehicleCabin;
      p.gain = DistanceGain(dist, 0.f, cfg.vehicle_cabin_radius * 2.5f);
      if (p.gain < 0.55f) {
        p.gain = 0.55f;
      }
      p.hpf_hz = cfg.vehicle_cabin_hpf_hz;
      p.reverb_mix = cfg.vehicle_cabin_reverb_mix;
      return p;
    }
    // Two separate vehicles near each other in water: hull-to-hull muffled voice.
    p.mode = MixMode::Wall;
    p.gain = DistanceGain(dist, cfg.proximity_min * 0.5f, cfg.underwater_max) *
             (cfg.wall_attenuation * 1.5f);
    p.lpf_hz = cfg.wall_lpf_hz;
    if (p.gain <= 0.0001f) {
      p.mode = MixMode::Mute;
      p.gain = 0.f;
    }
    return p;
  }

  // Both players inside a habitat/base interior.
  if (local_in && remote_in) {
    p.mode = MixMode::Interior;
    if (dist <= cfg.interior_radius) {
      // Soft cabin falloff — keep a mild floor so quiet corners stay audible.
      p.gain = DistanceGain(dist, 0.f, cfg.interior_radius * 3.f);
      if (p.gain < 0.3f) {
        p.gain = 0.3f;
      }
    } else {
      p.gain = DistanceGain(dist, cfg.proximity_min, cfg.proximity_max);
    }
    p.hpf_hz = cfg.interior_hpf_hz;
    p.reverb_mix = cfg.interior_reverb_mix;
    return p;
  }

  // One player inside a base or vehicle hull, the other outside -> hull/wall occlusion.
  const bool local_enclosed = local_in || local_veh;
  const bool remote_enclosed = remote_in || remote_veh;
  if (local_enclosed != remote_enclosed) {
    p.mode = MixMode::Wall;
    p.gain = DistanceGain(dist, cfg.proximity_min, cfg.proximity_max) * cfg.wall_attenuation;
    p.lpf_hz = cfg.wall_lpf_hz;
    if (p.gain <= 0.0001f) {
      p.mode = MixMode::Mute;
      p.gain = 0.f;
    }
    return p;
  }

  // One player underwater, the other at the air surface -> water-air boundary muffling.
  if (local_uw != remote_uw) {
    p.mode = MixMode::CrossMedium;
    const float max_d = cfg.underwater_max;
    p.gain = DistanceGain(dist, cfg.proximity_min * 0.5f, max_d) * cfg.cross_medium_attenuation;
    p.lpf_hz = cfg.cross_medium_lpf_hz;
    if (p.gain <= 0.0001f) {
      p.mode = MixMode::Mute;
      p.gain = 0.f;
    }
    return p;
  }

  // Both players submerged underwater.
  if (local_uw && remote_uw) {
    p.mode = MixMode::Underwater;
    p.gain = DistanceGain(dist, cfg.proximity_min * 0.5f, cfg.underwater_max) * cfg.underwater_gain;
    p.lpf_hz = cfg.underwater_lpf_hz;
    if (p.gain <= 0.0001f) {
      p.mode = MixMode::Mute;
      p.gain = 0.f;
    }
    return p;
  }

  // Both players on the surface in open air.
  p.mode = MixMode::Surface;
  p.gain = DistanceGain(dist, cfg.proximity_min, cfg.proximity_max);
  if (p.gain <= 0.0001f) {
    p.mode = MixMode::Mute;
    p.gain = 0.f;
    return p;
  }
  // Light muffling only at long range.
  const float t = 1.f - p.gain;
  if (t > 0.35f) {
    p.lpf_hz = cfg.surface_muffle_lpf_hz;
  }
  return p;
}

inline MixParams ComputeMix(const Config& cfg, const Vec3& local, int local_env, const Vec3& remote,
                            int remote_env, bool remote_radio) {
  return ComputeMixEx(cfg, local, local_env, 0, remote, remote_env,
                      remote_radio ? PV_RADIO_TX : 0);
}

// Detect 2475 Hz CTCSS radio carrier pilot tone in incoming audio and notch it out.
// Returns true if the remote stream currently carries the Radio PTT pilot tone.
inline bool DetectAndStripRadioPilot(PerUserDspState& st, int16_t* data, size_t samples_per_channel,
                                     int sample_rate, size_t channels) {
  if (!data || samples_per_channel == 0 || channels == 0 || sample_rate <= 0) {
    return st.pilot_hold_frames > 0;
  }
  const float sr = static_cast<float>(sample_rate);
  if (st.pilot_notch_l.configured_sr != sr) {
    st.pilot_notch_l.Configure(kRadioPilotHz, 12.f, sr);
    st.pilot_notch_r.Configure(kRadioPilotHz, 12.f, sr);
  }

  const float phase_inc = 2.f * kPi * kRadioPilotHz / sr;
  float corr_i = 0.f;
  float corr_q = 0.f;
  float total_e = 0.f;

  for (size_t f = 0; f < samples_per_channel; ++f) {
    const float s0 = static_cast<float>(data[f * channels]) / 32768.f;
    corr_i += s0 * std::cos(st.pilot_phase);
    corr_q += s0 * std::sin(st.pilot_phase);
    total_e += s0 * s0;
    st.pilot_phase += phase_inc;
    if (st.pilot_phase >= 2.f * kPi) {
      st.pilot_phase -= 2.f * kPi;
    }
  }

  const float inv_n = 1.f / static_cast<float>(samples_per_channel);
  const float pilot_mag = 2.f * std::sqrt(corr_i * corr_i + corr_q * corr_q) * inv_n;
  const float rms = std::sqrt(total_e * inv_n);

  // Pilot tone is injected at ~0.028 amplitude (~ -31 dBFS) and survives Opus.
  const bool frame_has_pilot =
      (pilot_mag >= 0.0065f) && (rms < 0.001f || (pilot_mag / (rms + 0.0005f)) >= 0.045f);

  if (frame_has_pilot) {
    st.pilot_hold_frames = 18;  // ~360 ms hold at 20 ms frames
  } else if (st.pilot_hold_frames > 0) {
    --st.pilot_hold_frames;
  }

  if (st.pilot_hold_frames > 0) {
    for (size_t f = 0; f < samples_per_channel; ++f) {
      for (size_t c = 0; c < channels; ++c) {
        const size_t idx = f * channels + c;
        const float x = static_cast<float>(data[idx]) / 32768.f;
        const float y = (c == 0) ? st.pilot_notch_l.Process(x) : st.pilot_notch_r.Process(x);
        const float clamped = y > 1.f ? 1.f : (y < -1.f ? -1.f : y);
        data[idx] = static_cast<int16_t>(clamped * 32767.f);
      }
    }
  }

  return st.pilot_hold_frames > 0;
}

inline void ApplyReceiveDsp(const Config& cfg, PerUserDspState& st, const MixParams& mix,
                            int16_t* data, size_t samples_per_channel, int sample_rate,
                            size_t channels) {
  if (!data || samples_per_channel == 0 || channels == 0) {
    return;
  }

  if (mix.mode == MixMode::Mute || mix.gain <= 0.f) {
    st.last_mode = static_cast<int>(MixMode::Mute);
    const size_t n = samples_per_channel * channels;
    for (size_t i = 0; i < n; ++i) {
      data[i] = 0;
    }
    return;
  }

  const float sr = static_cast<float>(sample_rate > 0 ? sample_rate : 48000);
  const int mode_id = static_cast<int>(mix.mode);
  const bool mode_or_sr_changed = st.last_mode != mode_id || st.last_sr != sr;
  const bool lpf_changed = mix.lpf_hz != st.last_lpf_hz;
  const bool hpf_changed = mix.hpf_hz != st.last_hpf_hz;
  const bool band_changed = mix.use_band != st.last_use_band || mix.band_low != st.last_band_low ||
                            mix.band_high != st.last_band_high;
  if (mode_or_sr_changed || lpf_changed || hpf_changed || band_changed) {
    if (mode_or_sr_changed) {
      st.reverb.Reset();
    }
    st.last_mode = mode_id;
    st.last_sr = sr;
    st.last_lpf_hz = mix.lpf_hz;
    st.last_hpf_hz = mix.hpf_hz;
    st.last_use_band = mix.use_band;
    st.last_band_low = mix.band_low;
    st.last_band_high = mix.band_high;
    if (mix.use_band) {
      st.band.SetBand(mix.band_low, mix.band_high, sr);
    }
    if (mix.lpf_hz > 0.f) {
      st.lpf.SetCutoff(mix.lpf_hz, sr);
      st.lpf2.SetCutoff(mix.lpf_hz * 1.15f, sr);
    } else {
      st.lpf.SetCutoff(0.f, sr);  // passthrough
      st.lpf2.SetCutoff(0.f, sr);
    }
    if (mix.hpf_hz > 0.f) {
      st.hpf.SetCutoff(mix.hpf_hz, sr);
    } else {
      st.hpf.SetCutoff(0.f, sr);
    }
  }

  const bool is_radio = (mix.mode == MixMode::Radio || mix.mode == MixMode::VehicleRadio);
  const bool is_veh_radio = (mix.mode == MixMode::VehicleRadio);
  const float radio_noise =
      (is_veh_radio ? cfg.radio_noise_level * 0.55f : cfg.radio_noise_level) + mix.extra_static;
  const float radio_drive = is_veh_radio ? (cfg.radio_distortion * 0.8f) : cfg.radio_distortion;

  const size_t frames = samples_per_channel;
  for (size_t f = 0; f < frames; ++f) {
    for (size_t c = 0; c < channels; ++c) {
      const size_t i = f * channels + c;
      float s = static_cast<float>(data[i]) / 32768.f;

      if (is_radio) {
        s = st.band.Process(s);
        s = SoftClip(s, radio_drive);
        const float noise = NextNoise(st) * radio_noise;
        s = s + noise;
        if (std::fabs(s) < cfg.radio_squelch) {
          s *= 0.15f;
        }
        s *= mix.gain;
      } else {
        if (mix.hpf_hz > 0.f) {
          s = st.hpf.Process(s);
        }
        if (mix.lpf_hz > 0.f) {
          s = st.lpf.Process(s);
          if (mix.mode == MixMode::Underwater || mix.mode == MixMode::Wall ||
              mix.mode == MixMode::CrossMedium) {
            s = st.lpf2.Process(s);
          }
        }
        if (mix.mode == MixMode::Interior && c == 0) {
          s = st.reverb.Process(s, 0.52f, mix.reverb_mix, false);
        } else if (mix.mode == MixMode::VehicleCabin && c == 0) {
          s = st.reverb.Process(s, 0.38f, mix.reverb_mix, true);
        } else if (mix.mode == MixMode::Underwater) {
          s = SoftClip(s, 1.35f);
          s *= 0.92f;
        } else if (mix.mode == MixMode::Wall || mix.mode == MixMode::CrossMedium) {
          s = SoftClip(s, 1.2f);
        }
        s *= mix.gain;
      }

      if (s > 1.f) {
        s = 1.f;
      }
      if (s < -1.f) {
        s = -1.f;
      }
      data[i] = static_cast<int16_t>(s * 32767.f);
    }
  }
}

inline void ApplyRadioTx(const Config& cfg, PerUserDspState& st, int16_t* data,
                         size_t samples_per_channel, int sample_rate, size_t channels) {
  if (!data || samples_per_channel == 0 || channels == 0) {
    return;
  }
  const float sr = static_cast<float>(sample_rate > 0 ? sample_rate : 48000);
  if (st.last_mode != static_cast<int>(MixMode::Radio) || st.last_sr != sr) {
    st.last_mode = static_cast<int>(MixMode::Radio);
    st.last_sr = sr;
    st.band.SetBand(cfg.radio_band_low_hz, cfg.radio_band_high_hz, sr);
  }

  const float phase_inc = 2.f * kPi * kRadioPilotHz / sr;
  const size_t frames = samples_per_channel;
  for (size_t f = 0; f < frames; ++f) {
    const float pilot = std::sin(st.pilot_phase) * kRadioPilotAmp;
    st.pilot_phase += phase_inc;
    if (st.pilot_phase >= 2.f * kPi) {
      st.pilot_phase -= 2.f * kPi;
    }
    for (size_t c = 0; c < channels; ++c) {
      const size_t i = f * channels + c;
      float s = static_cast<float>(data[i]) / 32768.f;
      s = st.band.Process(s);
      s = SoftClip(s, cfg.radio_distortion * 0.9f);
      s += NextNoise(st) * (cfg.radio_noise_level * 0.35f) + pilot;
      if (s > 1.f) {
        s = 1.f;
      }
      if (s < -1.f) {
        s = -1.f;
      }
      data[i] = static_cast<int16_t>(s * 32767.f);
    }
  }
}

}  // namespace pv

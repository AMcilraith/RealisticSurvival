#include "config.hpp"

#include "log.hpp"

#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>

namespace pv {
namespace {

std::string Trim(std::string s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
    s.erase(s.begin());
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
    s.pop_back();
  }
  if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') ||
                        (s.front() == '\'' && s.back() == '\''))) {
    s = s.substr(1, s.size() - 2);
  }
  return s;
}

std::string StripComment(const std::string& line) {
  bool in_str = false;
  char quote = 0;
  for (size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if ((c == '"' || c == '\'') && (i == 0 || line[i - 1] != '\\')) {
      if (!in_str) {
        in_str = true;
        quote = c;
      } else if (c == quote) {
        in_str = false;
      }
    } else if (!in_str && c == '#') {
      return line.substr(0, i);
    }
  }
  return line;
}

bool ParseUint64(const std::string& s, uint64_t& out) {
  try {
    size_t idx = 0;
    out = std::stoull(s, &idx, 0);
    return idx == s.size();
  } catch (...) {
    return false;
  }
}

bool ParseFloat(const std::string& s, float& out) {
  try {
    size_t idx = 0;
    out = std::stof(s, &idx);
    return idx > 0;
  } catch (...) {
    return false;
  }
}

}  // namespace

bool LoadConfig(const char* path, Config& out) {
  if (!path || !*path) {
    Log("LoadConfig: empty path, using defaults");
    return true;
  }

  out.config_path = path;

  std::ifstream in(path);
  if (!in) {
    Log("LoadConfig: could not open '%s', using defaults", path);
    return false;
  }

  std::unordered_map<std::string, std::string> kv;
  std::string line;
  while (std::getline(in, line)) {
    line = Trim(StripComment(line));
    if (line.empty() || line.front() == '[') {
      continue;
    }
    const auto eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    const std::string key = Trim(line.substr(0, eq));
    const std::string val = Trim(line.substr(eq + 1));
    if (!key.empty()) {
      kv[key] = val;
    }
  }

  auto get = [&](const char* key) -> const std::string* {
    const auto it = kv.find(key);
    return it == kv.end() ? nullptr : &it->second;
  };

  if (const auto* v = get("discord_application_id")) {
    uint64_t id = 0;
    if (ParseUint64(*v, id)) {
      out.discord_application_id = id;
    } else {
      Log("LoadConfig: discord_application_id is not numeric yet ('%s')", v->c_str());
    }
  }
  if (const auto* v = get("lobby_secret")) {
    if (!v->empty()) {
      out.lobby_secret = *v;
    }
  }
  if (const auto* v = get("proximity_min")) {
    ParseFloat(*v, out.proximity_min);
  }
  if (const auto* v = get("proximity_max")) {
    ParseFloat(*v, out.proximity_max);
  }
  if (const auto* v = get("underwater_max")) {
    ParseFloat(*v, out.underwater_max);
  }
  if (const auto* v = get("interior_radius")) {
    ParseFloat(*v, out.interior_radius);
  }
  if (const auto* v = get("vehicle_cabin_radius")) {
    ParseFloat(*v, out.vehicle_cabin_radius);
  }
  if (const auto* v = get("cross_medium_attenuation")) {
    ParseFloat(*v, out.cross_medium_attenuation);
  }
  if (const auto* v = get("wall_attenuation")) {
    ParseFloat(*v, out.wall_attenuation);
  }

  // Prefer Packaged mod key names; accept shorter aliases too.
  if (const auto* v = get("underwater_lowpass_hz")) {
    ParseFloat(*v, out.underwater_lpf_hz);
  } else if (const auto* v = get("underwater_lpf_hz")) {
    ParseFloat(*v, out.underwater_lpf_hz);
  }
  if (const auto* v = get("cross_medium_lpf_hz")) {
    ParseFloat(*v, out.cross_medium_lpf_hz);
  }
  if (const auto* v = get("wall_lpf_hz")) {
    ParseFloat(*v, out.wall_lpf_hz);
  }
  if (const auto* v = get("interior_highpass_hz")) {
    ParseFloat(*v, out.interior_hpf_hz);
  } else if (const auto* v = get("interior_hpf_hz")) {
    ParseFloat(*v, out.interior_hpf_hz);
  }
  if (const auto* v = get("interior_reverb_mix")) {
    ParseFloat(*v, out.interior_reverb_mix);
  }
  if (const auto* v = get("vehicle_cabin_hpf_hz")) {
    ParseFloat(*v, out.vehicle_cabin_hpf_hz);
  }
  if (const auto* v = get("vehicle_cabin_reverb_mix")) {
    ParseFloat(*v, out.vehicle_cabin_reverb_mix);
  }
  if (const auto* v = get("surface_long_range_highshelf_hz")) {
    ParseFloat(*v, out.surface_muffle_lpf_hz);
  } else if (const auto* v = get("surface_muffle_lpf_hz")) {
    ParseFloat(*v, out.surface_muffle_lpf_hz);
  }
  if (const auto* v = get("underwater_gain")) {
    ParseFloat(*v, out.underwater_gain);
  }
  if (const auto* v = get("radio_bandpass_low_hz")) {
    ParseFloat(*v, out.radio_band_low_hz);
  } else if (const auto* v = get("radio_band_low_hz")) {
    ParseFloat(*v, out.radio_band_low_hz);
  }
  if (const auto* v = get("radio_bandpass_high_hz")) {
    ParseFloat(*v, out.radio_band_high_hz);
  } else if (const auto* v = get("radio_band_high_hz")) {
    ParseFloat(*v, out.radio_band_high_hz);
  }
  if (const auto* v = get("vehicle_radio_band_low_hz")) {
    ParseFloat(*v, out.vehicle_radio_band_low_hz);
  }
  if (const auto* v = get("vehicle_radio_band_high_hz")) {
    ParseFloat(*v, out.vehicle_radio_band_high_hz);
  }
  if (const auto* v = get("radio_noise_level")) {
    ParseFloat(*v, out.radio_noise_level);
  }
  if (const auto* v = get("radio_distortion")) {
    ParseFloat(*v, out.radio_distortion);
  }
  if (const auto* v = get("radio_squelch")) {
    ParseFloat(*v, out.radio_squelch);
  }
  if (const auto* v = get("radio_static_bed")) {
    ParseFloat(*v, out.radio_static_bed);
  }
  if (const auto* v = get("radio_click_ms")) {
    ParseFloat(*v, out.radio_click_ms);
  }
  if (const auto* v = get("radio_max")) {
    ParseFloat(*v, out.radio_max);
  }
  if (const auto* v = get("vehicle_radio_max")) {
    ParseFloat(*v, out.vehicle_radio_max);
  }
  if (const auto* v = get("base_radio_max")) {
    ParseFloat(*v, out.base_radio_max);
  }
  if (const auto* v = get("radio_unlimited_range")) {
    if (*v == "true" || *v == "1") {
      out.radio_unlimited_range = true;
    } else if (*v == "false" || *v == "0") {
      out.radio_unlimited_range = false;
    }
  }
  if (const auto* v = get("radio_key")) {
    out.radio_key = *v;
  }
  if (const auto* v = get("lobby_voice_fallback")) {
    if (*v == "true" || *v == "1") {
      out.lobby_voice_fallback = true;
    } else if (*v == "false" || *v == "0") {
      out.lobby_voice_fallback = false;
    }
  }
  if (const auto* v = get("enable_discord")) {
    if (*v == "true" || *v == "1") {
      out.enable_discord = true;
    } else if (*v == "false" || *v == "0") {
      out.enable_discord = false;
    }
  }
  if (const auto* v = get("discord_defer_ms")) {
    try {
      out.discord_defer_ms = std::stoi(*v);
    } catch (...) {
    }
    if (out.discord_defer_ms < 0) {
      out.discord_defer_ms = 0;
    }
  }
  if (const auto* v = get("discord_auto_authorize")) {
    if (*v == "true" || *v == "1") {
      out.discord_auto_authorize = true;
    } else if (*v == "false" || *v == "0") {
      out.discord_auto_authorize = false;
    }
  }
  if (const auto* v = get("discord_auth_mode")) {
    if (*v == "browser" || *v == "device") {
      out.discord_auth_mode = *v;
    }
  }
  if (const auto* v = get("voice_ipc")) {
    if (*v == "true" || *v == "1") {
      out.voice_ipc = true;
    } else if (*v == "false" || *v == "0") {
      out.voice_ipc = false;
    }
  }
  if (const auto* v = get("voice_ipc_addr")) {
    if (!v->empty()) {
      out.voice_ipc_addr = *v;
    }
  }
  if (const auto* v = get("discord_ipc")) {
    // Alias used in early docs.
    if (*v == "true" || *v == "1") {
      out.voice_ipc = true;
    } else if (*v == "false" || *v == "0") {
      out.voice_ipc = false;
    }
  }
  if (const auto* v = get("discord_ipc_addr")) {
    if (!v->empty()) {
      out.voice_ipc_addr = *v;
    }
  }
  if (const auto* v = get("voice_udp_port")) {
    try {
      out.voice_udp_port = std::stoi(*v);
    } catch (...) {
    }
  }
  if (const auto* v = get("voice_peers")) {
    out.voice_peers.clear();
    std::string cur;
    for (char c : *v) {
      if (c == ',' || c == ';') {
        cur = Trim(cur);
        if (!cur.empty()) {
          out.voice_peers.push_back(cur);
        }
        cur.clear();
      } else {
        cur += c;
      }
    }
    cur = Trim(cur);
    if (!cur.empty()) {
      out.voice_peers.push_back(cur);
    }
  }
  if (const auto* v = get("voice_backend")) {
    if (*v == "discord" || *v == "p2p") {
      out.voice_backend = *v;
    }
  }

  Log("LoadConfig: app_id=%llu lobby='%s' prox=[%.0f,%.0f] uw_max=%.0f interior=%.0f fallback=%d "
      "enable_discord=%d defer_ms=%d auto_auth=%d auth_mode='%s' voice_ipc=%d addr='%s' backend='%s'",
      static_cast<unsigned long long>(out.discord_application_id), out.lobby_secret.c_str(),
      out.proximity_min, out.proximity_max, out.underwater_max, out.interior_radius,
      out.lobby_voice_fallback ? 1 : 0, out.enable_discord ? 1 : 0, out.discord_defer_ms,
      out.discord_auto_authorize ? 1 : 0, out.discord_auth_mode.c_str(), out.voice_ipc ? 1 : 0,
      out.voice_ipc_addr.c_str(), out.voice_backend.c_str());
  return true;
}

}  // namespace pv

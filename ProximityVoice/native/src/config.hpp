#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pv {

struct Config {
  uint64_t discord_application_id = 0;
  std::string lobby_secret = "proximity-voice-default";
  // Absolute/relative path to config.toml (set by LoadConfig); used for token cache location.
  std::string config_path;

  // Distances in Unreal units (cm). Defaults match the plan (~5m / ~40m / ~15-20m).
  float proximity_min = 500.f;
  float proximity_max = 4000.f;
  float underwater_max = 1800.f;
  float interior_radius = 2500.f;
  float vehicle_cabin_radius = 850.f;
  float cross_medium_attenuation = 0.25f;
  float wall_attenuation = 0.12f;

  float underwater_lpf_hz = 1000.f;
  float cross_medium_lpf_hz = 600.f;
  float wall_lpf_hz = 400.f;
  float interior_hpf_hz = 120.f;
  float interior_reverb_mix = 0.22f;
  float vehicle_cabin_hpf_hz = 150.f;
  float vehicle_cabin_reverb_mix = 0.14f;
  float surface_muffle_lpf_hz = 3500.f;
  float underwater_gain = 0.85f;

  float radio_band_low_hz = 300.f;
  float radio_band_high_hz = 2800.f;
  float vehicle_radio_band_low_hz = 240.f;
  float vehicle_radio_band_high_hz = 3300.f;
  float radio_noise_level = 0.12f;
  float radio_distortion = 2.4f;
  float radio_squelch = 0.015f;
  float radio_static_bed = 0.035f;  // continuous hiss while receiving radio
  float radio_click_ms = 70.f;      // TX/RX kerchunk length

  // Radio max distances in cm (0 = unlimited).
  float radio_max = 50000.f;          // 500m handheld suit radio
  float vehicle_radio_max = 150000.f; // 1500m vehicle transceiver (Tadpole / sub)
  float base_radio_max = 250000.f;    // 2500m habitat base radio
  bool radio_unlimited_range = true;  // allow global radio when true

  std::string radio_key = "LALT";

  // When true, lobby peers without a Lua pose are mute-seeded (gain 0) so voice
  // receive stays open; real attenuation only applies after a mapped world pose.
  bool lobby_voice_fallback = true;

  // Legacy Discord switch — default false (native Subnautica 2 UWEVoiceChat is used).
  bool enable_discord = false;

  // Delay Discord Social SDK Client/Authorize until after game audio (FMOD) finishes
  // loading. Immediate init races Proton audio and hard-crashes Subnautica 2 on load.
  int discord_defer_ms = 10000;

  // When true and no usable token cache exists, start OAuth (device or browser).
  // Prefer discord_auth_mode=device under Proton — browser Authorize often ACCESS_VIOLATIONs.
  bool discord_auto_authorize = true;

  // "device" = GetTokenFromDevice (console-style code at discord.com/activate).
  // "browser" = Authorize overlay/browser (crashes often under Proton/Wine).
  std::string discord_auth_mode = "device";

  // Standalone proximity voice host (pv_voice_host) — no Discord Social SDK.
  // Game DLL connects over TCP; host owns mic/speakers + UDP peer voice.
  bool voice_ipc = false;
  std::string voice_ipc_addr = "127.0.0.1:27800";
  int voice_udp_port = 27801;
  // Optional WAN peers "ip:port,ip:port" (LAN peers auto-discover).
  std::vector<std::string> voice_peers;

  // Host voice transport: "discord" (Social SDK, no open ports) or "p2p" (UDP).
  std::string voice_backend = "discord";
};

bool LoadConfig(const char* path, Config& out);

}  // namespace pv

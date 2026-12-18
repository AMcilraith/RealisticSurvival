#include "proximity_voice_api.h"

#include "config.hpp"
#include "engine_state.hpp"
#include "log.hpp"
#include "radio_input.hpp"
#include "uwe_voice_bridge.hpp"

#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#  include <windows.h>
#endif

namespace {

std::mutex g_mu;
std::unique_ptr<pv::EngineState> g_state;
std::unique_ptr<pv::UweVoiceBridge> g_uwe;
bool g_inited = false;
pv::Config g_cfg{};
std::string g_extra_status;
std::string g_pending_steam_name;

std::string SanitizeTsvField(std::string s) {
  for (char& c : s) {
    if (c == '\t' || c == '\n' || c == '\r') {
      c = ' ';
    }
  }
  return s;
}

int CopyCString(char* buf, int buf_len, const std::string& s) {
  if (!buf || buf_len <= 0) {
    return -1;
  }
  if (static_cast<int>(s.size()) >= buf_len) {
    return -1;
  }
  std::memcpy(buf, s.c_str(), s.size() + 1);
  return static_cast<int>(s.size());
}

void SetupFileLog(const char* config_toml_path) {
  namespace fs = std::filesystem;
  try {
    fs::path cfg = config_toml_path ? fs::path(config_toml_path) : fs::path();
    fs::path log_path =
        cfg.empty() ? fs::path("Mods/ProximityVoice/proximity_voice.log")
                    : cfg.parent_path() / "proximity_voice.log";
    pv::SetLogFilePath(log_path.string());
  } catch (...) {
    pv::SetLogFilePath("proximity_voice.log");
  }
}

}  // namespace

extern "C" {

int PV_Init(const char* config_toml_path) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (g_inited) {
    pv::Log("PV_Init: already initialized (native UWEVoiceChat mode)");
    return 0;
  }

  SetupFileLog(config_toml_path);
  pv::LoadConfig(config_toml_path, g_cfg);

  g_state = std::make_unique<pv::EngineState>();
  g_state->SetConfig(g_cfg);

  g_uwe = std::make_unique<pv::UweVoiceBridge>();
  const bool hooked = g_uwe->Init(g_cfg, g_state.get());
  if (!g_pending_steam_name.empty()) {
    g_uwe->SetLocalSteamName(g_pending_steam_name);
  }

  g_extra_status = hooked ? "uwe_native_hooked" : "uwe_native_standby";
  g_inited = true;

  pv::Log("PV_Init: native Subnautica 2 UWEVoiceChat bridge initialized (hooked=%d) path=%s",
          hooked ? 1 : 0, config_toml_path ? config_toml_path : "(null)");
  return 0;
}

void PV_Shutdown(void) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (g_uwe) {
    g_uwe->Shutdown();
    g_uwe.reset();
  }
  g_state.reset();
  g_inited = false;
  g_extra_status = "shutdown";
  pv::Log("PV_Shutdown");
}

void PV_Tick(void) {
  pv::UweVoiceBridge* uwe = nullptr;
  bool radio_edge = false;
  int radio_flags = 0;
  std::string radio_key;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_state) {
      radio_edge = g_state->SyncHardwareRadioKey(radio_flags, radio_key);
    }
    uwe = g_uwe.get();
  }
  if (radio_edge) {
    const bool active = (radio_flags & (PV_RADIO_TX | PV_RADIO_BASE)) != 0;
    pv::Log("Radio PTT transition ptt=%s key=%s flags=%d", active ? "true" : "false",
            radio_key.c_str(), radio_flags);
    if (uwe) {
      uwe->OnLocalRadioChanged(radio_flags);
    }
  }
  if (uwe) {
    uwe->Tick();
  }
}

void PV_SetLocalState(double x, double y, double z, int env, int radio_ptt) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state) {
    return;
  }
  const bool was_radio = g_state->LocalRadio();
  g_state->SetLocal(x, y, z, env, radio_ptt);
  const bool is_radio = g_state->LocalRadio();
  if (was_radio != is_radio && g_uwe) {
    g_uwe->OnLocalRadioChanged(radio_ptt);
  }
}

void PV_SetRemotePose(uint64_t discord_user_id, double x, double y, double z, int env,
                      int radio_ptt) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state) {
    return;
  }
  g_state->SetRemote(discord_user_id, x, y, z, env, radio_ptt);
}

void PV_ClearRemotePose(uint64_t discord_user_id) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state) {
    return;
  }
  g_state->ClearRemote(discord_user_id);
}

void PV_SetRadio(int radio_ptt) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state) {
    return;
  }
  if (g_state->SelfMute()) {
    radio_ptt = 0;
  }
  const bool was_radio = g_state->LocalRadio();
  g_state->SetRadio(radio_ptt);
  const bool is_radio = g_state->LocalRadio();
  if (was_radio != is_radio) {
    pv::Log("Radio PTT transition ptt=%s flags=%d", is_radio ? "true" : "false", radio_ptt);
  }
  if (g_uwe) {
    g_uwe->OnLocalRadioChanged(radio_ptt);
  }
}

void PV_SetRadioKey(const char* key_name) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state || !key_name) {
    return;
  }
  const std::string key = pv::NormalizeRadioKey(key_name);
  g_state->SetRadioKey(key);
  pv::Log("PV_SetRadioKey: %s", key.c_str());
}

void PV_SetSelfMute(int muted) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state) {
    return;
  }
  const bool m = muted != 0;
  g_state->SetSelfMute(m);
  if (m) {
    g_state->SetRadio(0);
  }
  pv::Log("PV_SetSelfMute: %d", m ? 1 : 0);
  if (g_uwe) {
    g_uwe->SetSelfMute(m);
    if (m) {
      g_uwe->OnLocalRadioChanged(0);
    }
  }
}

int PV_IsKeyDown(int virtual_key) {
#ifdef _WIN32
  if (virtual_key <= 0 || virtual_key > 0xff) {
    return 0;
  }
  return (GetAsyncKeyState(virtual_key) & 0x8000) != 0 ? 1 : 0;
#else
  (void)virtual_key;
  return 0;
#endif
}

int PV_GetStatus(char* buf, int buf_len) {
  if (!buf || buf_len <= 0) {
    return 0;
  }
  std::string line;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_inited || !g_state) {
      line = "status=not_initialized";
    } else {
      line = "status=" + g_extra_status + " " + g_state->StatusLine();
      if (g_uwe) {
        line += " " + g_uwe->Status();
      }
      line += " build=uwe_native";
    }
  }
  if (static_cast<int>(line.size()) >= buf_len) {
    line.resize(static_cast<size_t>(buf_len - 1));
  }
  std::memcpy(buf, line.c_str(), line.size() + 1);
  return static_cast<int>(line.size());
}

void PV_SetLocalSteamName(const char* steam_name) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_pending_steam_name = steam_name ? steam_name : "";
  if (g_uwe) {
    g_uwe->SetLocalSteamName(g_pending_steam_name);
  }
}

int PV_GetLocalDiscordName(char* buf, int buf_len) {
  std::string name;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_uwe) {
      name = g_uwe->LocalPlayerName();
    }
    if (name.empty()) {
      name = g_pending_steam_name;
    }
    if (name.empty()) {
      return -1;
    }
  }
  return CopyCString(buf, buf_len, name);
}

int PV_GetLobbyMembers(char* buf, int buf_len) {
  if (!buf || buf_len <= 0) {
    return -1;
  }
  std::string out;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_uwe) {
      return -1;
    }
    const auto members = g_uwe->Members();
    for (const auto& m : members) {
      out += std::to_string(m.user_id);
      out += '\t';
      out += SanitizeTsvField(m.pretty_name);
      out += '\t';
      out += SanitizeTsvField(m.pretty_name);
      out += '\n';
    }
  }
  if (static_cast<int>(out.size()) >= buf_len) {
    return -1;
  }
  std::memcpy(buf, out.c_str(), out.size() + 1);
  return static_cast<int>(out.size());
}

int PV_PollRadioKey(void) {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_state) {
    return 0;
  }
  return g_state->PollRadioKey() ? 1 : 0;
}

void PV_SetInWorld(int in_world) {
  std::lock_guard<std::mutex> lock(g_mu);
  const bool v = in_world != 0;
  if (g_uwe) {
    g_uwe->SetInWorld(v);
  }
  if (!v && g_state) {
    g_state->ClearAllRemotes();
  }
}

}  // extern "C"

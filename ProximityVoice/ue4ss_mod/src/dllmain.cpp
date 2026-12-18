#include "ProximityVoiceMod.hpp"

#include <DynamicOutput/DynamicOutput.hpp>
#include <Helpers/String.hpp>

#include "proximity_voice_api.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using namespace RC;

namespace fs = std::filesystem;

namespace {

constexpr size_t kStatusBuf = 1024;
constexpr size_t kLobbyBuf = 8192;

std::string Narrow(StringViewType s) {
  return to_string(s);
}

std::string FindConfigPath() {
  // Prefer mod folder next to this DLL: .../Mods/ProximityVoice/config.toml
  // UE4SS loads dlls/main.dll from that mod directory.
  try {
    // Working directory is typically ue4ss/; mod lives under Mods/ProximityVoice/
    const fs::path candidates[] = {
        fs::path("Mods") / "ProximityVoice" / "config.toml",
        fs::path("ue4ss") / "Mods" / "ProximityVoice" / "config.toml",
    };
    for (const auto& p : candidates) {
      if (fs::exists(p)) {
        return fs::absolute(p).string();
      }
    }
  } catch (...) {
  }
  return "Mods/ProximityVoice/config.toml";
}

}  // namespace

namespace ProximityVoice {

ProximityVoiceMod::ProximityVoiceMod() {
  ModName = STR("ProximityVoice");
  ModVersion = STR("2.0.0");
  ModDescription = STR("Native Subnautica 2 UWEVoiceChat proximity / underwater / interior / vehicle / radio voice");
  ModAuthors = STR("RealisticSurvival");

  Output::send<LogLevel::Verbose>(
      STR("[ProximityVoice] C++ mod constructed (Native Subnautica 2 UWEVoiceChat + DSP)\n"));
}

ProximityVoiceMod::~ProximityVoiceMod() {
  PV_Shutdown();
}

void ProximityVoiceMod::TryInitDiscord() {
  if (discord_ready_) {
    return;
  }
  if (config_path_.empty()) {
    config_path_ = FindConfigPath();
  }
  const int rc = PV_Init(config_path_.c_str());
  if (rc == 0) {
    discord_ready_ = true;
    Output::send<LogLevel::Verbose>(STR("[ProximityVoice] PV_Init ok ({})\n"),
                                    ensure_str(config_path_));
  } else {
    Output::send<LogLevel::Warning>(STR("[ProximityVoice] PV_Init failed rc={} path={}\n"),
                                    rc,
                                    ensure_str(config_path_));
  }
}

void ProximityVoiceMod::on_unreal_init() {
  TryInitDiscord();
}

void ProximityVoiceMod::on_update() {
  if (discord_ready_) {
    PV_Tick();
  }
}

void ProximityVoiceMod::RegisterLuaApi(LuaMadeSimple::Lua& lua) {
  lua.register_function("PV_Init", [](const LuaMadeSimple::Lua& L) -> int {
    const auto path = std::string{L.get_string()};
    L.set_integer(PV_Init(path.c_str()));
    return 1;
  });
  lua.register_function("PV_Shutdown", [](const LuaMadeSimple::Lua& L) -> int {
    (void)L;
    PV_Shutdown();
    return 0;
  });
  lua.register_function("PV_Tick", [](const LuaMadeSimple::Lua& L) -> int {
    (void)L;
    PV_Tick();
    return 0;
  });
  lua.register_function("PV_SetLocalState", [](const LuaMadeSimple::Lua& L) -> int {
    const double x = L.get_number(1);
    const double y = L.get_number(2);
    const double z = L.get_number(3);
    const int env = static_cast<int>(L.get_integer(4));
    const int radio = static_cast<int>(L.get_integer(5));
    PV_SetLocalState(x, y, z, env, radio);
    return 0;
  });
  lua.register_function("PV_SetRemotePose", [](const LuaMadeSimple::Lua& L) -> int {
    // Discord snowflake as string to avoid Lua number precision loss.
    const auto id_str = std::string{L.get_string(1)};
    uint64_t id = 0;
    try {
      id = std::stoull(id_str);
    } catch (...) {
      L.throw_error("PV_SetRemotePose: discord_user_id must be a decimal string");
    }
    const double x = L.get_number(2);
    const double y = L.get_number(3);
    const double z = L.get_number(4);
    const int env = static_cast<int>(L.get_integer(5));
    const int radio = static_cast<int>(L.get_integer(6));
    PV_SetRemotePose(id, x, y, z, env, radio);
    return 0;
  });
  lua.register_function("PV_ClearRemotePose", [](const LuaMadeSimple::Lua& L) -> int {
    const auto id_str = std::string{L.get_string(1)};
    uint64_t id = 0;
    try {
      id = std::stoull(id_str);
    } catch (...) {
      L.throw_error("PV_ClearRemotePose: discord_user_id must be a decimal string");
    }
    PV_ClearRemotePose(id);
    return 0;
  });
  lua.register_function("PV_SetRadio", [](const LuaMadeSimple::Lua& L) -> int {
    PV_SetRadio(static_cast<int>(L.get_integer(1)));
    return 0;
  });
  lua.register_function("PV_SetRadioKey", [](const LuaMadeSimple::Lua& L) -> int {
    const auto key = std::string{L.get_string(1)};
    PV_SetRadioKey(key.c_str());
    return 0;
  });
  lua.register_function("PV_SetSelfMute", [](const LuaMadeSimple::Lua& L) -> int {
    PV_SetSelfMute(static_cast<int>(L.get_integer(1)));
    return 0;
  });
  lua.register_function("PV_IsKeyDown", [](const LuaMadeSimple::Lua& L) -> int {
    L.set_bool(PV_IsKeyDown(static_cast<int>(L.get_integer(1))) != 0);
    return 1;
  });
  lua.register_function("PV_PollRadioKey", [](const LuaMadeSimple::Lua& L) -> int {
    L.set_integer(PV_PollRadioKey());
    return 1;
  });
  lua.register_function("PV_GetStatus", [](const LuaMadeSimple::Lua& L) -> int {
    char buf[kStatusBuf]{};
    const int n = PV_GetStatus(buf, static_cast<int>(sizeof(buf)));
    if (n < 0) {
      L.set_string("");
    } else {
      L.set_string(buf);
    }
    return 1;
  });
  lua.register_function("PV_SetLocalSteamName", [](const LuaMadeSimple::Lua& L) -> int {
    const auto name = std::string{L.get_string(1)};
    PV_SetLocalSteamName(name.c_str());
    return 0;
  });
  lua.register_function("PV_GetLocalDiscordName", [](const LuaMadeSimple::Lua& L) -> int {
    char buf[kStatusBuf]{};
    const int n = PV_GetLocalDiscordName(buf, static_cast<int>(sizeof(buf)));
    if (n < 0) {
      L.set_string("");
    } else {
      L.set_string(buf);
    }
    return 1;
  });
  lua.register_function("PV_GetLobbyMembers", [](const LuaMadeSimple::Lua& L) -> int {
    char buf[kLobbyBuf]{};
    const int n = PV_GetLobbyMembers(buf, static_cast<int>(sizeof(buf)));
    if (n < 0) {
      L.set_string("");
    } else {
      L.set_string(buf);
    }
    return 1;
  });
  lua.register_function("PV_SetInWorld", [](const LuaMadeSimple::Lua& L) -> int {
    PV_SetInWorld(static_cast<int>(L.get_integer(1)));
    return 0;
  });
  lua.register_function("PV_IsNativeReady", [](const LuaMadeSimple::Lua& L) -> int {
    L.set_bool(true);
    return 1;
  });
}

auto ProximityVoiceMod::on_lua_start(StringViewType mod_name,
                                     LuaMadeSimple::Lua& lua,
                                     LuaMadeSimple::Lua& main_lua,
                                     LuaMadeSimple::Lua& /*async_lua*/,
                                     LuaMadeSimple::Lua* /*hook_lua*/) -> void {
  if (Narrow(mod_name) != "ProximityVoice") {
    return;
  }
  TryInitDiscord();
  RegisterLuaApi(lua);
  if (&main_lua != &lua) {
    RegisterLuaApi(main_lua);
  }
  Output::send<LogLevel::Verbose>(STR("[ProximityVoice] Registered PV_* Lua API on main_lua (no FFI)\n"));
}

}  // namespace ProximityVoice

#define PV_MOD_API __declspec(dllexport)
extern "C" {
PV_MOD_API RC::CppUserModBase* start_mod() {
  return new ProximityVoice::ProximityVoiceMod();
}
PV_MOD_API void uninstall_mod(RC::CppUserModBase* mod) {
  delete mod;
}
}

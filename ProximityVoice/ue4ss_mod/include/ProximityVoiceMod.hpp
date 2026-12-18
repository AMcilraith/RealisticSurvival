#pragma once

#include <Mod/CppUserModBase.hpp>
#include <LuaMadeSimple/LuaMadeSimple.hpp>

#include <string>

namespace ProximityVoice {

class ProximityVoiceMod final : public RC::CppUserModBase {
 public:
  ProximityVoiceMod();
  ~ProximityVoiceMod() override;

  auto on_unreal_init() -> void override;
  auto on_update() -> void override;

  // Register PV_* globals into the matching Lua mod (no LuaJIT FFI required).
  auto on_lua_start(RC::StringViewType mod_name,
                    RC::LuaMadeSimple::Lua& lua,
                    RC::LuaMadeSimple::Lua& main_lua,
                    RC::LuaMadeSimple::Lua& async_lua,
                    RC::LuaMadeSimple::Lua* hook_lua) -> void override;

 private:
  bool discord_ready_ = false;
  std::string config_path_;
  void TryInitDiscord();
  static void RegisterLuaApi(RC::LuaMadeSimple::Lua& lua);
};

}  // namespace ProximityVoice

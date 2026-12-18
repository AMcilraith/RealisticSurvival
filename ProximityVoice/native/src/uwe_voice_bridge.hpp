#pragma once

#include "config.hpp"
#include "engine_state.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace pv {

struct NativeVoiceMember {
  uint64_t user_id = 0;
  std::string pretty_name;
  std::string eos_id;
  int32_t player_id = 0;
  bool is_speaking = false;
};

class UweVoiceBridge {
 public:
  UweVoiceBridge() = default;
  ~UweVoiceBridge();

  bool Init(const Config& cfg, EngineState* state);
  void Shutdown();
  void Tick();

  void OnLocalRadioChanged(int radio_flags);
  void SetSelfMute(bool muted);
  void SetLocalSteamName(const std::string& steam_name);
  void SetInWorld(bool in_world);

  std::string LocalPlayerName() const;
  std::vector<NativeVoiceMember> Members() const;
  std::string Status() const;
  bool HooksInstalled() const { return hooks_installed_; }

 private:
  bool hooks_installed_ = false;
  EngineState* state_ = nullptr;
};

}  // namespace pv

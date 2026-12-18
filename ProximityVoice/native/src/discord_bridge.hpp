#pragma once

#include "config.hpp"
#include "engine_state.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace pv {

struct LobbyMemberInfo {
  uint64_t user_id = 0;
  std::string discord_name;
  std::string steam_name;
};

class DiscordBridge {
 public:
  DiscordBridge();
  ~DiscordBridge();

  DiscordBridge(const DiscordBridge&) = delete;
  DiscordBridge& operator=(const DiscordBridge&) = delete;

  bool Init(const Config& cfg, EngineState* state);
  void Shutdown();
  void Tick();
  void OnLocalRadioChanged(int radio_ptt);
  void SetSelfMute(bool muted);

  void SetLocalSteamName(const std::string& steam_name);
  // Join Discord voice lobby only while the game reports an active world.
  void SetInWorld(bool in_world);
  bool InWorld() const { return want_in_world_.load(); }
  std::string LocalDiscordName() const;
  uint64_t LocalDiscordUserId() const { return local_user_id_.load(); }
  std::vector<LobbyMemberInfo> LobbyMembers() const;

  bool Ready() const { return ready_.load(); }
  uint64_t LobbyId() const { return lobby_id_.load(); }
  std::string Status() const;

 private:
  void PumpCallbacks();
  void PublishMemberMetadata(int radio_ptt);
  void SyncRemoteRadioFromLobby();
  void RefreshLobbyMemberCache();
  void TryJoinLobby();
  void LeaveLobby();
  void StartVoice(uint64_t lobby_id);
  std::unordered_map<std::string, std::string> BuildMemberMeta(int radio_ptt) const;
  void ConnectWithAccessToken(const std::string& access_token);
  void BeginAuthorize();
  void BeginBrowserAuthorize();
  void BeginDeviceAuthorize();
  void PersistTokens(const std::string& access, const std::string& refresh);
  void WriteAuthHint(const char* detail);
  void WriteAuthorizeUrl(const std::string& url);
  void WriteAuthorizeUrl(const std::string& url, bool also_open);
  void TryOpenUrl(const std::string& url);

  EngineState* state_ = nullptr;
  Config cfg_{};
  std::string token_cache_path_;
  std::atomic<bool> ready_{false};
  std::atomic<bool> joined_{false};
  std::atomic<bool> want_in_world_{false};
  std::atomic<bool> join_in_flight_{false};
  std::atomic<uint64_t> lobby_id_{0};
  std::atomic<int> published_radio_{-1};
  std::atomic<bool> want_self_mute_{false};
  std::string status_ = "uninitialized";

  mutable std::mutex identity_mu_;
  std::string local_steam_name_;
  std::string local_discord_name_;
  std::string published_steam_name_;
  std::atomic<uint64_t> local_user_id_{0};
  std::vector<LobbyMemberInfo> lobby_members_;

#ifdef PV_HAS_DISCORD_SDK
  struct Sdk;
  std::unique_ptr<Sdk> sdk_;
#endif
};

}  // namespace pv

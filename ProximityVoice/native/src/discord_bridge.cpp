#include "discord_bridge.hpp"

#include "log.hpp"
#include "shell_open_hook.hpp"
#include "token_cache.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <shellapi.h>
#  include <windows.h>
#endif

#ifdef PV_HAS_DISCORD_SDK
#  if defined(_WIN32) && !defined(DISCORD_API)
#    define DISCORD_API __declspec(dllimport)
#  endif
#  define DISCORDPP_IMPLEMENTATION
#  include <discordpp.h>
#endif

namespace pv {

namespace {

std::string ConfigDir(const std::string& config_path) {
  const auto slash = config_path.find_last_of("/\\");
  if (slash == std::string::npos) {
    return ".";
  }
  return config_path.substr(0, slash);
}

std::string HostDirBesideExe() {
#ifdef _WIN32
  char buf[MAX_PATH]{};
  const DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) {
    return ".";
  }
  std::string path(buf, n);
  const auto slash = path.find_last_of("/\\");
  if (slash == std::string::npos) {
    return ".";
  }
  return path.substr(0, slash);
#else
  return ".";
#endif
}

std::string ExtractAuthorizeUrl(const std::string& text) {
  const std::string marker = "https://discord.com/oauth2/authorize";
  const auto pos = text.find(marker);
  if (pos == std::string::npos) {
    return {};
  }
  size_t end = pos;
  while (end < text.size()) {
    const unsigned char c = static_cast<unsigned char>(text[end]);
    if (c <= 32 || c == '"' || c == '\'' || c == ')' || c == ']' || c == '>' || c == '<' ||
        c == ',') {
      break;
    }
    ++end;
  }
  return text.substr(pos, end - pos);
}

}  // namespace

#ifdef PV_HAS_DISCORD_SDK

struct DiscordBridge::Sdk {
  std::shared_ptr<discordpp::Client> client;
  std::shared_ptr<discordpp::Call> call;
  std::string code_verifier;
  bool auth_started = false;
};

DiscordBridge::DiscordBridge() = default;
DiscordBridge::~DiscordBridge() { Shutdown(); }

std::unordered_map<std::string, std::string> DiscordBridge::BuildMemberMeta(int radio_ptt) const {
  std::unordered_map<std::string, std::string> member_meta;
  member_meta["radio_ptt"] = radio_ptt ? "1" : "0";
  member_meta["mod"] = "ProximityVoice";
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    if (!local_steam_name_.empty()) {
      member_meta["steam_name"] = local_steam_name_;
    }
  }
  return member_meta;
}

void DiscordBridge::PersistTokens(const std::string& access, const std::string& refresh) {
  if (token_cache_path_.empty()) {
    return;
  }
  TokenCache cache;
  cache.access_token = access;
  cache.refresh_token = refresh;
  SaveTokenCache(token_cache_path_, cache);
}

void DiscordBridge::ConnectWithAccessToken(const std::string& access_token) {
  if (!sdk_ || !sdk_->client) {
    return;
  }
  auto client = sdk_->client;
  // Mirrors UDiscordLocalPlayerSubsystem::Connect(Token) from Discord's Unreal plugin.
  client->UpdateToken(discordpp::AuthorizationTokenType::Bearer, access_token,
                      [this, client](const discordpp::ClientResult& result) {
                        if (!result.Successful()) {
                          Log("Discord: UpdateToken failed: %s", result.Error().c_str());
                          status_ = "token_update_failed";
                          BeginAuthorize();
                          return;
                        }
                        Log("Discord: Connect() (cached/refreshed token)");
                        status_ = "connecting";
                        client->Connect();
                      });
}

void DiscordBridge::WriteAuthorizeUrl(const std::string& url) {
  WriteAuthorizeUrl(url, /*also_open=*/true);
}

void DiscordBridge::WriteAuthorizeUrl(const std::string& url, bool also_open) {
  if (url.empty()) {
    return;
  }
  static std::string last;
  if (url == last) {
    return;
  }
  last = url;

  const std::string host_dir = HostDirBesideExe();
  const std::string cfg_dir = ConfigDir(cfg_.config_path);
  const std::string paths[] = {
      host_dir + "/discord_authorize.url",
      cfg_dir + "/discord_authorize.url",
  };
  for (const auto& path : paths) {
    std::ofstream out(path, std::ios::trunc);
    if (out) {
      out << url << '\n';
      Log("Discord: wrote authorize URL to %s", path.c_str());
    }
  }

  std::cout << "\n======== Discord authorize URL ========\n"
            << url << "\n"
            << "Open that link in a browser on this machine if a window did not appear.\n"
            << "=======================================\n"
            << std::flush;
  Log("Discord: authorize URL %s", url.c_str());
  if (also_open) {
    TryOpenUrl(url);
  }
}

void DiscordBridge::TryOpenUrl(const std::string& url) {
  if (url.empty()) {
    return;
  }
#ifdef _WIN32
  const HINSTANCE rc =
      ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  const auto code = reinterpret_cast<intptr_t>(rc);
  if (code <= 32) {
    Log("Discord: ShellExecute open failed (code=%ld) — use discord_authorize.url / xdg-open",
        static_cast<long>(code));
  } else {
    Log("Discord: ShellExecute open requested (default browser via ShellExecute)");
  }
#else
  const std::string cmd = "xdg-open '" + url + "' >/dev/null 2>&1 &";
  if (std::system(cmd.c_str()) != 0) {
    Log("Discord: xdg-open failed — open the printed URL manually");
  }
#endif
}

void DiscordBridge::WriteAuthHint(const char* detail) {
  if (cfg_.config_path.empty()) {
    return;
  }
  const std::string dir = ConfigDir(cfg_.config_path);
  const std::string path = dir + "/discord_auth.txt";
  std::ofstream out(path, std::ios::trunc);
  if (!out) {
    return;
  }
  out << "ProximityVoice Discord login\n"
      << "============================\n"
      << detail << "\n\n"
      << "Windows: pv_voice_host.exe opens your default browser via ShellExecute.\n"
      << "Linux/Wine: run-voice-host.sh also opens via xdg-open; see discord_authorize.url.\n\n"
      << "1. Complete Discord authorization in the browser window.\n"
      << "2. The host listens for http://127.0.0.1:<port>/callback — leave it running.\n"
      << "3. Wait until proximity_voice_host.log says Ready / in_lobby.\n"
      << "4. After login succeeds, set discord_auto_authorize=false in config.toml\n"
      << "   so subsequent launches reuse discord_token.cache.\n\n"
      << "Fallback: open discord_authorize.url (next to the host or config) manually.\n";
  Log("Discord: wrote auth instructions to %s", path.c_str());
}

void DiscordBridge::BeginAuthorize() {
  if (!cfg_.discord_auto_authorize) {
    Log("Discord: authorize skipped (discord_auto_authorize=false). "
        "Set discord_auto_authorize=true once to log in, then set it false again.");
    status_ = "auth_required";
    WriteAuthHint("authorize is disabled in config (discord_auto_authorize=false).");
    return;
  }
  if (!sdk_ || !sdk_->client) {
    return;
  }
  if (cfg_.discord_auth_mode == "browser") {
    BeginBrowserAuthorize();
  } else {
    BeginDeviceAuthorize();
  }
}

void DiscordBridge::BeginDeviceAuthorize() {
  if (!sdk_ || !sdk_->client) {
    return;
  }
  auto client = sdk_->client;
  discordpp::DeviceAuthorizationArgs args{};
  args.SetClientId(cfg_.discord_application_id);
  args.SetScopes(discordpp::Client::GetDefaultCommunicationScopes());

  status_ = "authorizing_device";
  WriteAuthHint("Device auth started. Check Discord (or discord.com/activate) for the code.");
  Log("Discord: device authorize started — open https://discord.com/activate and approve");

  client->GetTokenFromDevice(
      args, [this, client](const discordpp::ClientResult& result, std::string accessToken,
                           std::string refreshToken,
                           discordpp::AuthorizationTokenType /*tokenType*/, int32_t /*expiresIn*/,
                           std::string /*scopes*/) {
        if (!result.Successful()) {
          Log("Discord: GetTokenFromDevice failed: %s", result.Error().c_str());
          status_ = "auth_failed";
          return;
        }
        Log("Discord: GetTokenFromDevice ok");
        PersistTokens(accessToken, refreshToken);
        ConnectWithAccessToken(accessToken);
      });
}

void DiscordBridge::BeginBrowserAuthorize() {
  if (!sdk_ || !sdk_->client) {
    return;
  }
  auto client = sdk_->client;
  auto codeVerifier = client->CreateAuthorizationCodeVerifier();
  sdk_->code_verifier = codeVerifier.Verifier();

  discordpp::AuthorizationArgs args{};
  args.SetClientId(cfg_.discord_application_id);
  args.SetScopes(discordpp::Client::GetDefaultCommunicationScopes());
  args.SetCodeChallenge(codeVerifier.Challenge());

  const uint64_t app_id = cfg_.discord_application_id;
  client->Authorize(args, [this, client, codeVerifier, app_id](
                              const discordpp::ClientResult& result, std::string code,
                              std::string redirectUri) {
    if (!result.Successful()) {
      Log("Discord: Authorize failed: %s", result.Error().c_str());
      status_ = "auth_failed";
      return;
    }
    Log("Discord: Authorize ok, exchanging token");
    client->GetToken(app_id, code, codeVerifier.Verifier(), redirectUri,
                     [this, client](const discordpp::ClientResult& result, std::string accessToken,
                                    std::string refreshToken,
                                    discordpp::AuthorizationTokenType /*tokenType*/,
                                    int32_t /*expiresIn*/, std::string /*scopes*/) {
                       if (!result.Successful()) {
                         Log("Discord: GetToken failed: %s", result.Error().c_str());
                         status_ = "token_failed";
                         return;
                       }
                       PersistTokens(accessToken, refreshToken);
                       ConnectWithAccessToken(accessToken);
                     });
  });

  status_ = "authorizing_browser";
  WriteAuthHint("Browser Authorize started. The host opens your default browser "
                "(Windows ShellExecute / Linux xdg-open). If nothing opens, use "
                "discord_authorize.url.");
  Log("Discord: browser Authorize started (complete the Discord prompt)");
}

bool DiscordBridge::Init(const Config& cfg, EngineState* state) {
  Shutdown();
  cfg_ = cfg;
  state_ = state;
  token_cache_path_ = TokenCachePathForUser(cfg_.discord_application_id, cfg_.config_path.c_str());
  Log("Discord: token cache path=%s", token_cache_path_.c_str());
  sdk_ = std::make_unique<Sdk>();
  sdk_->client = std::make_shared<discordpp::Client>();
  status_ = "initializing";

  if (cfg_.discord_application_id == 0) {
    Log("Discord: discord_application_id is 0 — set it in config.toml");
    status_ = "missing_app_id";
    return false;
  }

  // Intercept Discord SDK ShellExecute so we print/save the OAuth URL.
  // also_open=false: SDK's original ShellExecute still opens the default browser
  // (Windows) or winebrowser (Wine); avoid a duplicate open from TryOpenUrl.
  InstallShellOpenHook([this](const std::string& url) { WriteAuthorizeUrl(url, false); });

  auto client = sdk_->client;
  EngineState* engine = state_;
  (void)engine;

  // Also scrape authorize URLs from SDK logs when present.
  client->AddLogCallback(
      [this](const std::string& message, discordpp::LoggingSeverity /*severity*/) {
        if (const std::string url = ExtractAuthorizeUrl(message); !url.empty()) {
          WriteAuthorizeUrl(url);
        }
      },
      discordpp::LoggingSeverity::Info);

  client->SetStatusChangedCallback(
      [this, client](discordpp::Client::Status status, discordpp::Client::Error error,
                             int32_t errorDetail) {
        if (status == discordpp::Client::Status::Ready) {
          Log("Discord: client Ready (lobby deferred until in-world)");
          ready_.store(true);
          status_ = want_in_world_.load() ? "ready" : "ready_waiting_world";

          // Capture local Discord display name when available.
          try {
            if (auto user = client->GetCurrentUserV2()) {
              std::string name;
              if (!user->DisplayName().empty()) {
                name = user->DisplayName();
              } else if (!user->Username().empty()) {
                name = user->Username();
              }
              local_user_id_.store(user->Id());
              if (!name.empty()) {
                std::lock_guard<std::mutex> lock(identity_mu_);
                local_discord_name_ = std::move(name);
              }
              Log("Discord: local user id=%llu name='%s'",
                  static_cast<unsigned long long>(local_user_id_.load()),
                  LocalDiscordName().c_str());
            }
          } catch (...) {
            // Optional API surface varies by SDK revision.
          }

          // Do not CreateOrJoinLobby in menus / client lobby — wait for SetInWorld(true).
          if (want_in_world_.load()) {
            TryJoinLobby();
          }
        } else if (error != discordpp::Client::Error::None) {
          Log("Discord: status error=%d detail=%d", static_cast<int>(error), errorDetail);
          status_ = "error";
        }
      });

  // Prefer cached tokens (same idea as Unreal plugin Connect(Token)) before opening a browser.
  TokenCache cached;
  const bool have_cache = LoadTokenCache(token_cache_path_, cached);
  if (have_cache && !cached.refresh_token.empty()) {
    Log("Discord: refreshing cached token");
    status_ = "refreshing_token";
    const uint64_t app_id = cfg_.discord_application_id;
    const std::string prior_refresh = cached.refresh_token;
    const std::string prior_access = cached.access_token;
    client->RefreshToken(
        app_id, prior_refresh,
        [this, client, prior_refresh, prior_access](
            const discordpp::ClientResult& result, std::string accessToken, std::string refreshToken,
            discordpp::AuthorizationTokenType /*tokenType*/, int32_t /*expiresIn*/,
            std::string /*scopes*/) {
          if (!result.Successful()) {
            Log("Discord: RefreshToken failed: %s", result.Error().c_str());
            // Never wipe the cache on soft failure — empty cache forces Authorize next launch.
            if (!prior_access.empty()) {
              Log("Discord: falling back to cached access token");
              ConnectWithAccessToken(prior_access);
              return;
            }
            BeginAuthorize();
            return;
          }
          TokenCache keep;
          keep.access_token = accessToken;
          keep.refresh_token = refreshToken.empty() ? prior_refresh : refreshToken;
          SaveTokenCache(token_cache_path_, keep);
          ConnectWithAccessToken(accessToken);
        });
  } else if (have_cache && !cached.access_token.empty()) {
    Log("Discord: using cached access token");
    ConnectWithAccessToken(cached.access_token);
  } else {
    BeginAuthorize();
  }

  sdk_->auth_started = true;
  return true;
}

void DiscordBridge::TryJoinLobby() {
  if (!sdk_ || !sdk_->client || !state_) {
    return;
  }
  if (!ready_.load() || !want_in_world_.load()) {
    return;
  }
  if (joined_.load() || join_in_flight_.load()) {
    return;
  }
  join_in_flight_.store(true);
  status_ = "joining_lobby";

  auto client = sdk_->client;
  EngineState* engine = state_;
  std::unordered_map<std::string, std::string> lobby_meta;
  const int radio = engine && engine->LocalRadio() ? 1 : 0;
  auto member_meta = BuildMemberMeta(radio);

  Log("Discord: CreateOrJoinLobby (in-world)");
  client->CreateOrJoinLobbyWithMetadata(
      cfg_.lobby_secret, lobby_meta, member_meta,
      [this, client, engine](const discordpp::ClientResult& result, uint64_t lobbyId) {
        join_in_flight_.store(false);
        if (!want_in_world_.load()) {
          // Left the world while the join was in flight — drop immediately.
          if (result.Successful() && lobbyId != 0) {
            client->EndCall(lobbyId, []() {});
            client->LeaveLobby(lobbyId, [](const discordpp::ClientResult&) {});
          }
          status_ = "ready_waiting_world";
          return;
        }
        if (!result.Successful()) {
          Log("Discord: CreateOrJoinLobby failed: %s", result.Error().c_str());
          status_ = "lobby_failed";
          return;
        }
        Log("Discord: joined lobby %llu", static_cast<unsigned long long>(lobbyId));
        lobby_id_.store(lobbyId);
        joined_.store(true);
        status_ = "in_lobby";
        published_radio_.store(engine && engine->LocalRadio() ? 1 : 0);
        {
          std::lock_guard<std::mutex> lock(identity_mu_);
          published_steam_name_ = local_steam_name_;
        }
        StartVoice(lobbyId);
        RefreshLobbyMemberCache();
      });
}

void DiscordBridge::LeaveLobby() {
  if (!sdk_ || !sdk_->client) {
    joined_.store(false);
    lobby_id_.store(0);
    if (state_) {
      state_->ClearAllRemotes();
    }
    {
      std::lock_guard<std::mutex> lock(identity_mu_);
      lobby_members_.clear();
    }
    status_ = ready_.load() ? "ready_waiting_world" : status_;
    return;
  }
  const uint64_t lobby = lobby_id_.load();
  if (lobby != 0) {
    Log("Discord: leaving lobby %llu (not in-world)", static_cast<unsigned long long>(lobby));
    sdk_->client->EndCall(lobby, []() {});
    sdk_->client->LeaveLobby(lobby, [](const discordpp::ClientResult&) {});
  }
  if (sdk_->call) {
    sdk_->call.reset();
  }
  joined_.store(false);
  lobby_id_.store(0);
  published_radio_.store(-1);
  if (state_) {
    state_->ClearAllRemotes();
  }
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    lobby_members_.clear();
    published_steam_name_.clear();
  }
  status_ = ready_.load() ? "ready_waiting_world" : status_;
}

void DiscordBridge::SetInWorld(bool in_world) {
  const bool prev = want_in_world_.exchange(in_world);
  if (prev == in_world) {
    return;
  }
  Log("Discord: in_world=%d", in_world ? 1 : 0);
  if (in_world) {
    TryJoinLobby();
  } else {
    LeaveLobby();
  }
}

void DiscordBridge::StartVoice(uint64_t lobby_id) {
  if (!sdk_ || !sdk_->client || !state_) {
    return;
  }
  auto client = sdk_->client;
  EngineState* engine = state_;

  discordpp::Call call = client->StartCallWithAudioCallbacks(
      lobby_id,
      [engine](uint64_t userId, int16_t* data, size_t samplesPerChannel, int sampleRate,
               size_t channels, bool& outShouldMuteData) {
        outShouldMuteData = false;
        if (engine && data) {
          engine->ProcessReceived(userId, data, samplesPerChannel, sampleRate, channels);
        }
      },
      [engine](int16_t* data, uint64_t samplesPerChannel, int32_t sampleRate, uint64_t channels) {
        if (engine && data) {
          engine->ProcessCaptured(data, static_cast<size_t>(samplesPerChannel), sampleRate,
                                  static_cast<size_t>(channels));
        }
      });

  if (call) {
    sdk_->call = std::make_shared<discordpp::Call>(std::move(call));
    // Default Discord Social SDK call mode can be PTT / muted — force open mic.
    try {
      sdk_->call->SetAudioMode(discordpp::AudioModeType::MODE_VAD);
      sdk_->call->SetSelfMute(want_self_mute_.load());
      sdk_->call->SetSelfDeaf(false);
      Log("Discord: call audio MODE_VAD self_mute=%d", want_self_mute_.load() ? 1 : 0);
    } catch (...) {
      Log("Discord: failed to configure call audio mode");
    }
    status_ = "in_call";
    Log("Discord: StartCallWithAudioCallbacks ok");
  } else {
    status_ = "already_in_call_or_null";
    Log("Discord: StartCallWithAudioCallbacks returned invalid call");
  }
}

void DiscordBridge::PublishMemberMetadata(int radio_ptt) {
  if (!sdk_ || !sdk_->client || !joined_.load()) {
    return;
  }

  std::string steam;
  bool steam_changed = false;
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    steam = local_steam_name_;
    steam_changed = (steam != published_steam_name_);
  }

  const int prev_radio = published_radio_.load();
  if (prev_radio == radio_ptt && !steam_changed) {
    return;
  }
  published_radio_.store(radio_ptt);
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    published_steam_name_ = steam;
  }

  std::unordered_map<std::string, std::string> lobby_meta;
  auto member_meta = BuildMemberMeta(radio_ptt);

  sdk_->client->CreateOrJoinLobbyWithMetadata(
      cfg_.lobby_secret, lobby_meta, member_meta,
      [](const discordpp::ClientResult& result, uint64_t /*lobbyId*/) {
        if (!result.Successful()) {
          Log("Discord: member metadata update failed: %s", result.Error().c_str());
        }
      });
}

void DiscordBridge::SyncRemoteRadioFromLobby() {
  if (!sdk_ || !sdk_->client || !state_ || !joined_.load()) {
    return;
  }
  const uint64_t lobby = lobby_id_.load();
  if (lobby == 0) {
    return;
  }
  auto handle = sdk_->client->GetLobbyHandle(lobby);
  if (!handle) {
    return;
  }
  for (const auto& member : handle->LobbyMembers()) {
    const uint64_t id = member.Id();
    int radio = 0;
    const auto meta = member.Metadata();
    const auto it = meta.find("radio_ptt");
    if (it != meta.end() && (it->second == "1" || it->second == "true")) {
      radio = 1;
    }
    state_->SetRemoteMetaRadio(id, radio);
  }
}

void DiscordBridge::RefreshLobbyMemberCache() {
  if (!sdk_ || !sdk_->client || !joined_.load()) {
    return;
  }
  const uint64_t lobby = lobby_id_.load();
  if (lobby == 0) {
    return;
  }
  auto handle = sdk_->client->GetLobbyHandle(lobby);
  if (!handle) {
    return;
  }

  std::vector<LobbyMemberInfo> members;
  const uint64_t self_id = local_user_id_.load();
  for (const auto& member : handle->LobbyMembers()) {
    LobbyMemberInfo info;
    info.user_id = member.Id();
    const auto meta = member.Metadata();
    const auto steam_it = meta.find("steam_name");
    if (steam_it != meta.end()) {
      info.steam_name = steam_it->second;
    }
    try {
      if (auto user = member.User()) {
        if (!user->DisplayName().empty()) {
          info.discord_name = user->DisplayName();
        } else if (!user->Username().empty()) {
          info.discord_name = user->Username();
        }
      }
    } catch (...) {
    }
    // Seed engine remotes for peer call participants so receive is never hard-muted.
    if (state_ && cfg_.lobby_voice_fallback && info.user_id != 0 && info.user_id != self_id) {
      state_->EnsureOpenMicRemote(info.user_id);
      try {
        if (sdk_->call) {
          sdk_->call->SetLocalMute(info.user_id, false);
          sdk_->call->SetParticipantVolume(info.user_id, 100.f);
        }
      } catch (...) {
      }
    }
    members.push_back(std::move(info));
  }

  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    lobby_members_ = std::move(members);
  }
}

void DiscordBridge::PumpCallbacks() {
#if defined(_MSC_VER)
  // Discord Social SDK can raise native faults under Proton; never let them
  // take down the game process without a log line. (MSVC SEH only — MinGW lacks __try.)
  __try {
    discordpp::RunCallbacks();
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    Log("Discord: SEH exception in RunCallbacks (code=0x%08lX) — skipping tick",
        static_cast<unsigned long>(GetExceptionCode()));
  }
#else
  discordpp::RunCallbacks();
#endif
}

void DiscordBridge::Tick() {
  PumpCallbacks();
  if (!joined_.load()) {
    return;
  }
  // Throttle lobby/radio polling — every-frame CreateOrJoin + metadata spam
  // under Proton has been associated with ACCESS_VIOLATION crash dumps.
  static auto last_heavy = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (last_heavy.time_since_epoch().count() != 0 &&
      now - last_heavy < std::chrono::milliseconds(500)) {
    return;
  }
  last_heavy = now;
  if (state_) {
    OnLocalRadioChanged(state_->LocalRadio() ? 1 : 0);
  }
  SyncRemoteRadioFromLobby();
  RefreshLobbyMemberCache();
}

void DiscordBridge::OnLocalRadioChanged(int radio_ptt) { PublishMemberMetadata(radio_ptt); }

void DiscordBridge::SetSelfMute(bool muted) {
  want_self_mute_.store(muted);
  if (state_) {
    state_->SetSelfMute(muted);
  }
  if (sdk_ && sdk_->call) {
    try {
      sdk_->call->SetSelfMute(muted);
      Log("Discord: SetSelfMute=%d", muted ? 1 : 0);
    } catch (...) {
      Log("Discord: SetSelfMute failed");
    }
  }
}

void DiscordBridge::SetLocalSteamName(const std::string& steam_name) {
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    local_steam_name_ = steam_name;
  }
  if (joined_.load()) {
    const int radio = state_ && state_->LocalRadio() ? 1 : 0;
    PublishMemberMetadata(radio);
  }
}

std::string DiscordBridge::LocalDiscordName() const {
  std::lock_guard<std::mutex> lock(identity_mu_);
  return local_discord_name_;
}

std::vector<LobbyMemberInfo> DiscordBridge::LobbyMembers() const {
  std::lock_guard<std::mutex> lock(identity_mu_);
  return lobby_members_;
}

void DiscordBridge::Shutdown() {
  UninstallShellOpenHook();
  want_in_world_.store(false);
  join_in_flight_.store(false);
  if (sdk_ && sdk_->client) {
    const uint64_t lobby = lobby_id_.load();
    if (lobby != 0) {
      sdk_->client->EndCall(lobby, []() {});
      sdk_->client->LeaveLobby(lobby, [](const discordpp::ClientResult&) {});
    }
  }
  sdk_.reset();
  ready_.store(false);
  joined_.store(false);
  lobby_id_.store(0);
  published_radio_.store(-1);
  state_ = nullptr;
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    lobby_members_.clear();
    published_steam_name_.clear();
  }
  status_ = "shutdown";
}

std::string DiscordBridge::Status() const {
  std::string s = status_;
  s += " sdk=on";
  s += want_in_world_.load() ? " in_world=1" : " in_world=0";
  if (lobby_id_.load()) {
    s += " lobby=" + std::to_string(lobby_id_.load());
  }
  if (local_user_id_.load()) {
    s += " me=" + std::to_string(local_user_id_.load());
  }
  return s;
}

#else  // !PV_HAS_DISCORD_SDK

DiscordBridge::DiscordBridge() = default;
DiscordBridge::~DiscordBridge() { Shutdown(); }

std::unordered_map<std::string, std::string> DiscordBridge::BuildMemberMeta(int radio_ptt) const {
  std::unordered_map<std::string, std::string> member_meta;
  member_meta["radio_ptt"] = radio_ptt ? "1" : "0";
  member_meta["mod"] = "ProximityVoice";
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    if (!local_steam_name_.empty()) {
      member_meta["steam_name"] = local_steam_name_;
    }
  }
  return member_meta;
}

bool DiscordBridge::Init(const Config& cfg, EngineState* state) {
  cfg_ = cfg;
  state_ = state;
  ready_.store(true);
  status_ = "stub_no_sdk";
  Log("Discord: built WITHOUT PV_HAS_DISCORD_SDK — voice is stubbed (DSP/API still active)");
  Log("Discord: set DISCORD_SOCIAL_SDK_ROOT and rebuild with SDK to enable real voice");
  if (cfg_.discord_application_id == 0) {
    Log("Discord stub: discord_application_id unset (ok for structure validation)");
  }
  return true;
}

void DiscordBridge::ConnectWithAccessToken(const std::string&) {}
void DiscordBridge::BeginAuthorize() {}
void DiscordBridge::BeginBrowserAuthorize() {}
void DiscordBridge::BeginDeviceAuthorize() {}
void DiscordBridge::WriteAuthHint(const char*) {}
void DiscordBridge::WriteAuthorizeUrl(const std::string&) {}
void DiscordBridge::WriteAuthorizeUrl(const std::string&, bool) {}
void DiscordBridge::TryOpenUrl(const std::string&) {}
void DiscordBridge::PersistTokens(const std::string&, const std::string&) {}

void DiscordBridge::Shutdown() {
  state_ = nullptr;
  ready_.store(false);
  joined_.store(false);
  lobby_id_.store(0);
  {
    std::lock_guard<std::mutex> lock(identity_mu_);
    lobby_members_.clear();
  }
  status_ = "shutdown";
}

void DiscordBridge::Tick() {}

void DiscordBridge::OnLocalRadioChanged(int /*radio_ptt*/) {}

void DiscordBridge::SetSelfMute(bool muted) {
  want_self_mute_.store(muted);
  if (state_) {
    state_->SetSelfMute(muted);
  }
}

void DiscordBridge::PublishMemberMetadata(int /*radio_ptt*/) {}

void DiscordBridge::SyncRemoteRadioFromLobby() {}

void DiscordBridge::RefreshLobbyMemberCache() {}

void DiscordBridge::StartVoice(uint64_t /*lobby_id*/) {}

void DiscordBridge::PumpCallbacks() {}

void DiscordBridge::SetLocalSteamName(const std::string& steam_name) {
  std::lock_guard<std::mutex> lock(identity_mu_);
  local_steam_name_ = steam_name;
}

void DiscordBridge::TryJoinLobby() {}
void DiscordBridge::LeaveLobby() {
  joined_.store(false);
  lobby_id_.store(0);
  if (state_) {
    state_->ClearAllRemotes();
  }
  std::lock_guard<std::mutex> lock(identity_mu_);
  lobby_members_.clear();
}

void DiscordBridge::SetInWorld(bool in_world) {
  want_in_world_.store(in_world);
  if (!in_world) {
    LeaveLobby();
  }
}

std::string DiscordBridge::LocalDiscordName() const {
  std::lock_guard<std::mutex> lock(identity_mu_);
  return local_discord_name_;
}

std::vector<LobbyMemberInfo> DiscordBridge::LobbyMembers() const {
  std::lock_guard<std::mutex> lock(identity_mu_);
  return lobby_members_;
}

std::string DiscordBridge::Status() const {
  return status_ + " sdk=off" + (want_in_world_.load() ? " in_world=1" : " in_world=0");
}

#endif

}  // namespace pv

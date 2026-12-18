#pragma once

#include <cstdint>
#include <string>

namespace pv {

struct TokenCache {
  std::string access_token;
  std::string refresh_token;
};

// Legacy path next to config.toml: <dir>/discord_token.cache
std::string TokenCachePathBesideConfig(const char* config_toml_path);

// Per-OS-user local app data: %LOCALAPPDATA%\ProximityVoice\discord_token_<appid>.cache
// Migrates legacy beside-config cache once. Falls back to beside-config if AppData fails.
std::string TokenCachePathForUser(uint64_t discord_application_id, const char* config_toml_path);

bool LoadTokenCache(const std::string& path, TokenCache& out);
bool SaveTokenCache(const std::string& path, const TokenCache& tokens);
void ClearTokenCache(const std::string& path);

}  // namespace pv

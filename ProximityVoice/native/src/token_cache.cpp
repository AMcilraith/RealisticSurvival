#include "token_cache.hpp"

#include "log.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shlobj.h>
#else
#  include <sys/stat.h>
#endif

namespace pv {
namespace {

std::string DirName(const std::string& path) {
  const auto slash = path.find_last_of("/\\");
  if (slash == std::string::npos) {
    return ".";
  }
  if (slash == 0) {
    return path.substr(0, 1);
  }
  return path.substr(0, slash);
}

bool EnsureDir(const std::string& path) {
#ifdef _WIN32
  return CreateDirectoryA(path.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
#else
  return mkdir(path.c_str(), 0700) == 0 || errno == EEXIST;
#endif
}

bool FileExists(const std::string& path) {
  std::ifstream in(path);
  return static_cast<bool>(in);
}

void CopyFileContents(const std::string& from, const std::string& to) {
  std::ifstream in(from, std::ios::binary);
  if (!in) {
    return;
  }
  std::ofstream out(to, std::ios::binary | std::ios::trunc);
  if (!out) {
    return;
  }
  out << in.rdbuf();
}

}  // namespace

std::string TokenCachePathBesideConfig(const char* config_toml_path) {
  if (!config_toml_path || !*config_toml_path) {
    return "discord_token.cache";
  }
  return DirName(config_toml_path) + "/discord_token.cache";
}

std::string TokenCachePathForUser(uint64_t discord_application_id, const char* config_toml_path) {
  char name[96];
  if (discord_application_id != 0) {
    std::snprintf(name, sizeof(name), "discord_token_%llu.cache",
                  static_cast<unsigned long long>(discord_application_id));
  } else {
    std::snprintf(name, sizeof(name), "discord_token.cache");
  }

#ifdef _WIN32
  char appdata[MAX_PATH]{};
  if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appdata))) {
    const std::string dir = std::string(appdata) + "\\ProximityVoice";
    if (EnsureDir(dir)) {
      const std::string user_path = dir + "\\" + name;
      const std::string legacy = TokenCachePathBesideConfig(config_toml_path);
      // One-time migrate from shared mod-folder cache into per-user storage.
      if (!FileExists(user_path) && FileExists(legacy)) {
        CopyFileContents(legacy, user_path);
        Log("TokenCache: migrated %s → %s", legacy.c_str(), user_path.c_str());
      }
      return user_path;
    }
  }
#else
  (void)config_toml_path;
  const char* home = std::getenv("HOME");
  const char* xdg = std::getenv("XDG_DATA_HOME");
  std::string dir;
  if (xdg && *xdg) {
    dir = std::string(xdg) + "/ProximityVoice";
  } else if (home && *home) {
    dir = std::string(home) + "/.local/share/ProximityVoice";
  }
  if (!dir.empty() && EnsureDir(dir)) {
    return dir + "/" + name;
  }
#endif

  return TokenCachePathBesideConfig(config_toml_path);
}

bool LoadTokenCache(const std::string& path, TokenCache& out) {
  out = {};
  std::ifstream in(path);
  if (!in) {
    return false;
  }
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("access_token=", 0) == 0) {
      out.access_token = line.substr(13);
    } else if (line.rfind("refresh_token=", 0) == 0) {
      out.refresh_token = line.substr(14);
    }
  }
  return !out.access_token.empty() || !out.refresh_token.empty();
}

bool SaveTokenCache(const std::string& path, const TokenCache& tokens) {
  // Ensure parent directory exists for per-user paths.
  const auto slash = path.find_last_of("/\\");
  if (slash != std::string::npos) {
    EnsureDir(path.substr(0, slash));
  }
  std::ofstream out(path, std::ios::trunc);
  if (!out) {
    Log("TokenCache: failed to write %s", path.c_str());
    return false;
  }
  out << "access_token=" << tokens.access_token << "\n";
  out << "refresh_token=" << tokens.refresh_token << "\n";
  Log("TokenCache: saved %s", path.c_str());
  return true;
}

void ClearTokenCache(const std::string& path) {
  std::ofstream out(path, std::ios::trunc);
  (void)out;
}

}  // namespace pv

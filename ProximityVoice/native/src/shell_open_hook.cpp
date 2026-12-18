#include "shell_open_hook.hpp"

#include "log.hpp"

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

namespace pv {

namespace {

AuthorizeUrlHandler g_handler;
std::mutex g_mu;
std::atomic<bool> g_installed{false};

#ifdef _WIN32

using ShellExecuteA_t = HINSTANCE(WINAPI*)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT);
using ShellExecuteW_t = HINSTANCE(WINAPI*)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT);

ShellExecuteA_t g_orig_ShellExecuteA = nullptr;
ShellExecuteW_t g_orig_ShellExecuteW = nullptr;
void** g_iat_ShellExecuteA = nullptr;
void** g_iat_ShellExecuteW = nullptr;

std::string Narrow(const wchar_t* w) {
  if (!w) {
    return {};
  }
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (n <= 1) {
    return {};
  }
  std::string out(static_cast<size_t>(n - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
  return out;
}

void MaybeHandleUrl(const char* file) {
  if (!file) {
    return;
  }
  const std::string url(file);
  if (url.rfind("https://discord.com/oauth2/authorize", 0) != 0 &&
      url.rfind("http://discord.com/oauth2/authorize", 0) != 0) {
    return;
  }
  AuthorizeUrlHandler handler;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    handler = g_handler;
  }
  if (handler) {
    handler(url);
  }
}

HINSTANCE WINAPI HookedShellExecuteA(HWND hwnd, LPCSTR op, LPCSTR file, LPCSTR params,
                                     LPCSTR dir, INT show) {
  MaybeHandleUrl(file);
  if (g_orig_ShellExecuteA) {
    return g_orig_ShellExecuteA(hwnd, op, file, params, dir, show);
  }
  return reinterpret_cast<HINSTANCE>(static_cast<intptr_t>(31));  // SE_ERR_NOASSOC fallback
}

HINSTANCE WINAPI HookedShellExecuteW(HWND hwnd, LPCWSTR op, LPCWSTR file, LPCWSTR params,
                                     LPCWSTR dir, INT show) {
  const std::string utf8 = Narrow(file);
  if (!utf8.empty()) {
    MaybeHandleUrl(utf8.c_str());
  }
  if (g_orig_ShellExecuteW) {
    return g_orig_ShellExecuteW(hwnd, op, file, params, dir, show);
  }
  return reinterpret_cast<HINSTANCE>(static_cast<intptr_t>(31));
}

void** FindIatEntry(HMODULE module, const char* dll_name, const char* func_name) {
  if (!module) {
    return nullptr;
  }
  auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(module);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
    return nullptr;
  }
  auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(module) + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) {
    return nullptr;
  }
  const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir.VirtualAddress) {
    return nullptr;
  }
  auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(reinterpret_cast<uint8_t*>(module) +
                                                          dir.VirtualAddress);
  for (; desc->Name; ++desc) {
    const char* name = reinterpret_cast<const char*>(reinterpret_cast<uint8_t*>(module) + desc->Name);
    if (_stricmp(name, dll_name) != 0) {
      continue;
    }
    auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(reinterpret_cast<uint8_t*>(module) +
                                                     desc->FirstThunk);
    auto* orig = reinterpret_cast<IMAGE_THUNK_DATA*>(
        reinterpret_cast<uint8_t*>(module) +
        (desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk));
    for (; thunk->u1.Function; ++thunk, ++orig) {
      if (IMAGE_SNAP_BY_ORDINAL(orig->u1.Ordinal)) {
        continue;
      }
      auto* ibn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(reinterpret_cast<uint8_t*>(module) +
                                                         orig->u1.AddressOfData);
      if (std::strcmp(reinterpret_cast<const char*>(ibn->Name), func_name) == 0) {
        return reinterpret_cast<void**>(&thunk->u1.Function);
      }
    }
  }
  return nullptr;
}

bool PatchIat(void** entry, void* hook, void** out_original) {
  if (!entry || !hook) {
    return false;
  }
  DWORD old_protect = 0;
  if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &old_protect)) {
    return false;
  }
  if (out_original) {
    *out_original = *entry;
  }
  *entry = hook;
  VirtualProtect(entry, sizeof(void*), old_protect, &old_protect);
  return true;
}

#endif  // _WIN32

}  // namespace

bool InstallShellOpenHook(AuthorizeUrlHandler on_url) {
#ifdef _WIN32
  {
    std::lock_guard<std::mutex> lock(g_mu);
    g_handler = std::move(on_url);
  }
  if (g_installed.load()) {
    return true;
  }

  HMODULE discord = GetModuleHandleA("discord_partner_sdk.dll");
  if (!discord) {
    discord = LoadLibraryA("discord_partner_sdk.dll");
  }
  if (!discord) {
    Log("Discord: ShellExecute hook skipped — discord_partner_sdk.dll not loaded");
    return false;
  }

  g_iat_ShellExecuteA = FindIatEntry(discord, "SHELL32.dll", "ShellExecuteA");
  if (!g_iat_ShellExecuteA) {
    g_iat_ShellExecuteA = FindIatEntry(discord, "shell32.dll", "ShellExecuteA");
  }
  g_iat_ShellExecuteW = FindIatEntry(discord, "SHELL32.dll", "ShellExecuteW");
  if (!g_iat_ShellExecuteW) {
    g_iat_ShellExecuteW = FindIatEntry(discord, "shell32.dll", "ShellExecuteW");
  }

  bool ok = false;
  if (g_iat_ShellExecuteA) {
    void* orig = nullptr;
    if (PatchIat(g_iat_ShellExecuteA, reinterpret_cast<void*>(&HookedShellExecuteA), &orig)) {
      g_orig_ShellExecuteA = reinterpret_cast<ShellExecuteA_t>(orig);
      ok = true;
    }
  }
  if (g_iat_ShellExecuteW) {
    void* orig = nullptr;
    if (PatchIat(g_iat_ShellExecuteW, reinterpret_cast<void*>(&HookedShellExecuteW), &orig)) {
      g_orig_ShellExecuteW = reinterpret_cast<ShellExecuteW_t>(orig);
      ok = true;
    }
  }

  if (ok) {
    g_installed.store(true);
    Log("Discord: ShellExecute hook installed (prints/opens authorize URL on Windows & Wine)");
  } else {
    Log("Discord: ShellExecute hook not installed — SDK may still open the browser itself");
  }
  return ok;
#else
  (void)on_url;
  return false;
#endif
}

void UninstallShellOpenHook() {
#ifdef _WIN32
  if (!g_installed.load()) {
    return;
  }
  if (g_iat_ShellExecuteA && g_orig_ShellExecuteA) {
    PatchIat(g_iat_ShellExecuteA, reinterpret_cast<void*>(g_orig_ShellExecuteA), nullptr);
  }
  if (g_iat_ShellExecuteW && g_orig_ShellExecuteW) {
    PatchIat(g_iat_ShellExecuteW, reinterpret_cast<void*>(g_orig_ShellExecuteW), nullptr);
  }
  g_iat_ShellExecuteA = nullptr;
  g_iat_ShellExecuteW = nullptr;
  g_orig_ShellExecuteA = nullptr;
  g_orig_ShellExecuteW = nullptr;
  g_installed.store(false);
  std::lock_guard<std::mutex> lock(g_mu);
  g_handler = {};
#endif
}

}  // namespace pv

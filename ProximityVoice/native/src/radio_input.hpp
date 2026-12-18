#pragma once

#include "config.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  undef near
#  undef far
#endif

namespace pv {

inline std::string NormalizeRadioKey(std::string key) {
  key.erase(std::remove_if(key.begin(), key.end(),
                           [](unsigned char c) { return c == ' ' || c == '_' || c == '-'; }),
            key.end());
  for (char& c : key) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return key;
}

// Reliable under Proton/Wine: poll Win32 virtual keys for radio PTT.
inline bool PollRadioKeyHeld(const Config& cfg) {
#ifdef _WIN32
  const std::string key = NormalizeRadioKey(cfg.radio_key);
  auto down = [](int vk) -> bool {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
  };

  if (key == "ALT" || key == "MENU") {
    return down(VK_MENU) || down(VK_LMENU) || down(VK_RMENU);
  }
  if (key == "LALT" || key == "LEFTALT") {
    return down(VK_LMENU) || down(VK_MENU);
  }
  if (key == "RALT" || key == "RIGHTALT") {
    return down(VK_RMENU) || down(VK_MENU);
  }
  if (key.size() == 1) {
    const char c = key[0];
    if (c >= 'A' && c <= 'Z') {
      return down(static_cast<int>(c));
    }
    if (c >= '0' && c <= '9') {
      return down(static_cast<int>(c));
    }
  }
  if (key.size() >= 2 && key[0] == 'F') {
    bool digits = true;
    for (size_t i = 1; i < key.size(); ++i) {
      if (key[i] < '0' || key[i] > '9') {
        digits = false;
        break;
      }
    }
    if (digits) {
      const int n = std::stoi(key.substr(1));
      if (n >= 1 && n <= 24) {
        return down(0x70 + (n - 1));  // VK_F1=0x70 … VK_F13=0x7C
      }
    }
  }
  // Default: both Alts
  return down(VK_MENU) || down(VK_LMENU) || down(VK_RMENU);
#else
  (void)cfg;
  return false;
#endif
}

}  // namespace pv

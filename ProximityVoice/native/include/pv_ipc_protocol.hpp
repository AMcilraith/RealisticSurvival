#pragma once

// Shared game↔host IPC for standalone proximity voice (no Discord SDK).
// Framing: little-endian uint32 payload length, then UTF-8 JSON object.

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace pv {
namespace ipc {

inline constexpr const char* kDefaultAddr = "127.0.0.1:27800";
inline constexpr uint16_t kDefaultTcpPort = 27800;
inline constexpr uint16_t kDefaultUdpPort = 27801;

inline uint64_t HashNameFnv1a64(const char* s) {
  uint64_t h = 14695981039346656037ull;
  if (!s) {
    return h;
  }
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
    h ^= static_cast<uint64_t>(*p);
    h *= 1099511628211ull;
  }
  return h ? h : 1ull;
}

inline uint32_t HashLobby(const std::string& secret) {
  uint32_t h = 2166136261u;
  for (unsigned char c : secret) {
    h ^= c;
    h *= 16777619u;
  }
  return h ? h : 1u;
}

// Minimal JSON string escape (for values we control).
inline std::string JsonEscape(const std::string& s) {
  std::string o;
  o.reserve(s.size() + 8);
  for (char c : s) {
    switch (c) {
      case '\\':
        o += "\\\\";
        break;
      case '"':
        o += "\\\"";
        break;
      case '\n':
        o += "\\n";
        break;
      case '\r':
        o += "\\r";
        break;
      case '\t':
        o += "\\t";
        break;
      default:
        o += c;
        break;
    }
  }
  return o;
}

inline bool JsonExtractString(const std::string& json, const char* key, std::string& out) {
  const std::string needle = std::string("\"") + key + "\"";
  const auto k = json.find(needle);
  if (k == std::string::npos) {
    return false;
  }
  auto colon = json.find(':', k + needle.size());
  if (colon == std::string::npos) {
    return false;
  }
  auto q1 = json.find('"', colon + 1);
  if (q1 == std::string::npos) {
    return false;
  }
  std::string value;
  for (size_t i = q1 + 1; i < json.size(); ++i) {
    if (json[i] == '\\' && i + 1 < json.size()) {
      value += json[i + 1];
      ++i;
      continue;
    }
    if (json[i] == '"') {
      out = value;
      return true;
    }
    value += json[i];
  }
  return false;
}

inline bool JsonExtractNumber(const std::string& json, const char* key, double& out) {
  const std::string needle = std::string("\"") + key + "\"";
  const auto k = json.find(needle);
  if (k == std::string::npos) {
    return false;
  }
  auto colon = json.find(':', k + needle.size());
  if (colon == std::string::npos) {
    return false;
  }
  size_t i = colon + 1;
  while (i < json.size() && (json[i] == ' ' || json[i] == '\t')) {
    ++i;
  }
  try {
    size_t idx = 0;
    out = std::stod(json.substr(i), &idx);
    return idx > 0;
  } catch (...) {
    return false;
  }
}

inline bool JsonExtractInt(const std::string& json, const char* key, int64_t& out) {
  double d = 0;
  if (!JsonExtractNumber(json, key, d)) {
    return false;
  }
  out = static_cast<int64_t>(d);
  return true;
}

inline bool JsonExtractU64(const std::string& json, const char* key, uint64_t& out) {
  // Prefer string form for large IDs.
  std::string s;
  if (JsonExtractString(json, key, s)) {
    try {
      out = std::stoull(s);
      return true;
    } catch (...) {
    }
  }
  int64_t i = 0;
  if (JsonExtractInt(json, key, i) && i >= 0) {
    out = static_cast<uint64_t>(i);
    return true;
  }
  return false;
}

inline bool JsonExtractBoolish(const std::string& json, const char* key, bool& out) {
  int64_t i = 0;
  if (JsonExtractInt(json, key, i)) {
    out = i != 0;
    return true;
  }
  std::string s;
  if (JsonExtractString(json, key, s)) {
    out = (s == "true" || s == "1");
    return true;
  }
  const std::string needle = std::string("\"") + key + "\"";
  const auto k = json.find(needle);
  if (k == std::string::npos) {
    return false;
  }
  auto colon = json.find(':', k + needle.size());
  if (colon == std::string::npos) {
    return false;
  }
  if (json.find("true", colon) == colon + 1 || json.find(" true", colon) != std::string::npos) {
    // naive
  }
  const auto t = json.find("true", colon);
  const auto f = json.find("false", colon);
  if (t != std::string::npos && (f == std::string::npos || t < f) && t < colon + 12) {
    out = true;
    return true;
  }
  if (f != std::string::npos && f < colon + 12) {
    out = false;
    return true;
  }
  return false;
}

inline std::string Frame(const std::string& json) {
  const uint32_t n = static_cast<uint32_t>(json.size());
  std::string out(4 + json.size(), '\0');
  std::memcpy(out.data(), &n, 4);
  std::memcpy(out.data() + 4, json.data(), json.size());
  return out;
}

}  // namespace ipc
}  // namespace pv

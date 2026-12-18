#pragma once

#include <cstdarg>
#include <cstdio>
#include <mutex>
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

inline std::mutex& LogMutex() {
  static std::mutex mu;
  return mu;
}

inline std::string& LogFilePath() {
  static std::string path;
  return path;
}

inline void SetLogFilePath(const std::string& path) {
  std::lock_guard<std::mutex> lock(LogMutex());
  LogFilePath() = path;
}

inline void Log(const char* fmt, ...) {
  char line[1024];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(line, sizeof(line), fmt, args);
  va_end(args);

  std::lock_guard<std::mutex> lock(LogMutex());
  std::fputs("[ProximityVoice] ", stderr);
  std::fputs(line, stderr);
  std::fputc('\n', stderr);
  std::fflush(stderr);

  const std::string& path = LogFilePath();
  if (!path.empty()) {
    if (FILE* f = std::fopen(path.c_str(), "a")) {
#ifdef _WIN32
      SYSTEMTIME st{};
      GetLocalTime(&st);
      std::fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u.%03u %s\n", st.wYear, st.wMonth, st.wDay,
                   st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, line);
#else
      std::fprintf(f, "%s\n", line);
#endif
      std::fclose(f);
    }
  }
}

}  // namespace pv

// Tiny Windows helper registered as Wine's https open handler.
// Writes the Discord OAuth URL for the Linux launcher (xdg-open) and then
// forwards to winebrowser so native Wine browser open still works when possible.

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

std::string ExeDir() {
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
}

void WriteUrlFile(const std::string& url) {
  const std::string path = ExeDir() + "\\discord_authorize.url";
  if (FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fwrite(url.data(), 1, url.size(), f);
    std::fputc('\n', f);
    std::fclose(f);
  }
  std::fprintf(stderr, "pv_url_relay: %s\n", url.c_str());
  std::fflush(stderr);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2 || !argv[1] || !argv[1][0]) {
    std::fprintf(stderr, "Usage: pv_url_relay.exe <url>\n");
    return 1;
  }
  const std::string url = argv[1];
  WriteUrlFile(url);

  // Prefer winebrowser so HKCU WineBrowser (xdg-open) still applies.
  const char* browser = "C:\\windows\\system32\\winebrowser.exe";
  const std::string cmd = std::string("\"") + browser + "\" \"" + url + "\"";
  STARTUPINFOA si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  char* mutable_cmd = _strdup(cmd.c_str());
  const BOOL ok =
      CreateProcessA(nullptr, mutable_cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
  std::free(mutable_cmd);
  if (ok) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
  }

  // Fallback: ShellExecute open
  const HINSTANCE rc =
      ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  return reinterpret_cast<intptr_t>(rc) > 32 ? 0 : 2;
}

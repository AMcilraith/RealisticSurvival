#include "ipc_client.hpp"

#include "log.hpp"
#include "pv_ipc_protocol.hpp"

#include <cerrno>
#include <cstring>
#include <sstream>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  pragma comment(lib, "ws2_32.lib")
using socklen_t = int;
static int closesocket_compat(int s) { return closesocket(s); }
static void set_nonblocking(int s) {
  u_long mode = 1;
  ioctlsocket(s, FIONBIO, &mode);
}
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <unistd.h>
static int closesocket_compat(int s) { return ::close(s); }
static void set_nonblocking(int s) {
  fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
}
#endif

namespace pv {
namespace {

void EnsureWsa() {
#ifdef _WIN32
  static bool once = false;
  if (!once) {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    once = true;
  }
#endif
}

bool ParseHostPort(const std::string& hp, std::string& host, uint16_t& port) {
  const auto colon = hp.rfind(':');
  if (colon == std::string::npos) {
    return false;
  }
  host = hp.substr(0, colon);
  try {
    port = static_cast<uint16_t>(std::stoi(hp.substr(colon + 1)));
  } catch (...) {
    return false;
  }
  return !host.empty() && port != 0;
}

}  // namespace

IpcClient::IpcClient() = default;

IpcClient::~IpcClient() { Disconnect(); }

bool IpcClient::Connect(const std::string& host_port) {
  EnsureWsa();
  Disconnect();
  addr_ = host_port;
  std::string host;
  uint16_t port = 0;
  if (!ParseHostPort(host_port, host, port)) {
    Log("IpcClient: bad addr '%s'", host_port.c_str());
    status_ = "ipc_bad_addr";
    return false;
  }

  fd_ = static_cast<int>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
  if (fd_ < 0) {
    status_ = "ipc_socket_fail";
    return false;
  }

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
    closesocket_compat(fd_);
    fd_ = -1;
    status_ = "ipc_bad_host";
    return false;
  }

  // Non-blocking connect + short select timeout — a blocking connect under
  // Proton/Wine can stall the game thread for tens of seconds when the host
  // is not listening (feels like a freeze, then crash dump).
  set_nonblocking(fd_);
  const int rc = ::connect(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  if (rc != 0) {
#ifdef _WIN32
    const int err = WSAGetLastError();
    const bool in_progress = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
    const int err = errno;
    const bool in_progress = (err == EINPROGRESS || err == EWOULDBLOCK);
#endif
    if (!in_progress) {
      closesocket_compat(fd_);
      fd_ = -1;
      status_ = "ipc_connect_fail";
      Log("IpcClient: connect failed to %s", host_port.c_str());
      return false;
    }
    fd_set wset;
    FD_ZERO(&wset);
    FD_SET(static_cast<unsigned>(fd_), &wset);
    timeval tv{};
    tv.tv_sec = 0;
    tv.tv_usec = 150000;  // 150ms
#ifdef _WIN32
    const int sel = ::select(0, nullptr, &wset, nullptr, &tv);
#else
    const int sel = ::select(fd_ + 1, nullptr, &wset, nullptr, &tv);
#endif
    if (sel <= 0) {
      closesocket_compat(fd_);
      fd_ = -1;
      status_ = "ipc_connect_fail";
      Log("IpcClient: connect failed to %s", host_port.c_str());
      return false;
    }
    int so_error = 0;
    socklen_t len = sizeof(so_error);
    if (getsockopt(fd_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_error), &len) != 0 ||
        so_error != 0) {
      closesocket_compat(fd_);
      fd_ = -1;
      status_ = "ipc_connect_fail";
      Log("IpcClient: connect failed to %s", host_port.c_str());
      return false;
    }
  }
  status_ = "ipc_connected";
  Log("IpcClient: connected to %s", host_port.c_str());
  return true;
}

void IpcClient::Disconnect() {
  if (fd_ >= 0) {
    closesocket_compat(fd_);
    fd_ = -1;
  }
  recv_buf_.clear();
}

bool IpcClient::Connected() const { return fd_ >= 0; }

void IpcClient::SendJson(const std::string& json) {
  if (fd_ < 0) {
    return;
  }
  const std::string frame = ipc::Frame(json);
  size_t off = 0;
  while (off < frame.size()) {
#ifdef _WIN32
    const int n = ::send(fd_, frame.data() + off, static_cast<int>(frame.size() - off), 0);
#else
    const ssize_t n = ::send(fd_, frame.data() + off, frame.size() - off, 0);
#endif
    if (n <= 0) {
      Disconnect();
      status_ = "ipc_send_fail";
      return;
    }
    off += static_cast<size_t>(n);
  }
}

void IpcClient::SendHello(const std::string& steam_name) {
  SendJson("{\"op\":\"hello\",\"steam_name\":\"" + ipc::JsonEscape(steam_name) + "\"}");
}

void IpcClient::SendLocal(double x, double y, double z, int env, int radio) {
  std::ostringstream oss;
  oss << "{\"op\":\"local\",\"x\":" << x << ",\"y\":" << y << ",\"z\":" << z << ",\"env\":" << env
      << ",\"radio\":" << (radio ? 1 : 0) << "}";
  SendJson(oss.str());
}

void IpcClient::SendRemote(uint64_t id, double x, double y, double z, int env, int radio) {
  std::ostringstream oss;
  oss << "{\"op\":\"remote\",\"id\":\"" << id << "\",\"x\":" << x << ",\"y\":" << y << ",\"z\":" << z
      << ",\"env\":" << env << ",\"radio\":" << (radio ? 1 : 0) << "}";
  SendJson(oss.str());
}

void IpcClient::SendClearRemote(uint64_t id) {
  std::ostringstream oss;
  oss << "{\"op\":\"clear_remote\",\"id\":\"" << id << "\"}";
  SendJson(oss.str());
}

void IpcClient::SendRadio(int radio) {
  std::ostringstream oss;
  oss << "{\"op\":\"radio\",\"radio\":" << (radio ? 1 : 0) << "}";
  SendJson(oss.str());
}

void IpcClient::SendRadioKey(const std::string& key) {
  SendJson("{\"op\":\"radio_key\",\"key\":\"" + ipc::JsonEscape(key) + "\"}");
}

void IpcClient::SendSelfMute(int muted) {
  std::ostringstream oss;
  oss << "{\"op\":\"self_mute\",\"v\":" << (muted ? 1 : 0) << "}";
  SendJson(oss.str());
}

void IpcClient::SendInWorld(int in_world) {
  std::ostringstream oss;
  oss << "{\"op\":\"in_world\",\"v\":" << (in_world ? 1 : 0) << "}";
  SendJson(oss.str());
}

void IpcClient::HandleFrame(const std::string& json) {
  std::string op;
  if (!ipc::JsonExtractString(json, "op", op)) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (op == "status") {
    ipc::JsonExtractString(json, "status", status_);
    ipc::JsonExtractString(json, "local_name", local_name_);
  } else if (op == "members") {
    // Rebuild TSV from crude scan of id/name/steam_name triples.
    members_tsv_.clear();
    size_t pos = 0;
    while ((pos = json.find("\"id\"", pos)) != std::string::npos) {
      std::string id_s, name, steam;
      // Temporary slice from this object start
      const auto brace = json.rfind('{', pos);
      const auto end = json.find('}', pos);
      if (brace == std::string::npos || end == std::string::npos || end <= brace) {
        ++pos;
        continue;
      }
      const std::string obj = json.substr(brace, end - brace + 1);
      if (!ipc::JsonExtractString(obj, "id", id_s)) {
        uint64_t idn = 0;
        if (ipc::JsonExtractU64(obj, "id", idn)) {
          id_s = std::to_string(idn);
        }
      }
      ipc::JsonExtractString(obj, "name", name);
      ipc::JsonExtractString(obj, "steam_name", steam);
      if (!id_s.empty()) {
        members_tsv_ += id_s;
        members_tsv_ += '\t';
        members_tsv_ += name;
        members_tsv_ += '\t';
        members_tsv_ += steam;
        members_tsv_ += '\n';
      }
      pos = end + 1;
    }
  }
}

void IpcClient::Tick() {
  if (fd_ < 0) {
    return;
  }
  char tmp[4096];
  for (;;) {
#ifdef _WIN32
    const int n = recv(fd_, tmp, sizeof(tmp), 0);
#else
    const ssize_t n = ::recv(fd_, tmp, sizeof(tmp), 0);
#endif
    if (n == 0) {
      Disconnect();
      status_ = "ipc_disconnected";
      return;
    }
    if (n < 0) {
#ifdef _WIN32
      if (WSAGetLastError() == WSAEWOULDBLOCK) {
        break;
      }
#else
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      }
#endif
      Disconnect();
      status_ = "ipc_recv_fail";
      return;
    }
    recv_buf_.append(tmp, static_cast<size_t>(n));
  }
  while (recv_buf_.size() >= 4) {
    uint32_t len = 0;
    std::memcpy(&len, recv_buf_.data(), 4);
    if (len > 1u << 20) {
      Disconnect();
      return;
    }
    if (recv_buf_.size() < 4 + len) {
      break;
    }
    const std::string json = recv_buf_.substr(4, len);
    recv_buf_.erase(0, 4 + len);
    HandleFrame(json);
  }
}

std::string IpcClient::Status() const {
  std::lock_guard<std::mutex> lock(mu_);
  return status_;
}

std::string IpcClient::LocalName() const {
  std::lock_guard<std::mutex> lock(mu_);
  return local_name_;
}

std::string IpcClient::MembersTsv() const {
  std::lock_guard<std::mutex> lock(mu_);
  return members_tsv_;
}

}  // namespace pv

#include "ipc_server.hpp"

#include "pv_ipc_protocol.hpp"

#include <cerrno>
#include <cstring>
#include <iostream>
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
  const int flags = fcntl(s, F_GETFL, 0);
  fcntl(s, F_SETFL, flags | O_NONBLOCK);
}
#endif

namespace pv {

namespace {
std::once_flag g_wsa_once;
void EnsureSockets() {
#ifdef _WIN32
  std::call_once(g_wsa_once, []() {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
  });
#else
  (void)g_wsa_once;
#endif
}
}  // namespace

IpcServer::IpcServer() = default;

IpcServer::~IpcServer() { Stop(); }

bool IpcServer::Start(uint16_t port) {
  EnsureSockets();
  Stop();
  listen_fd_ = static_cast<int>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
  if (listen_fd_ < 0) {
    return false;
  }
  int yes = 1;
  setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  // Bind all interfaces so a Proton game (separate prefix) can reach this host
  // via Linux 127.0.0.1. Loopback-only binds often stay inside Wine's stack.
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);
  if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    closesocket_compat(listen_fd_);
    listen_fd_ = -1;
    return false;
  }
  if (listen(listen_fd_, 1) < 0) {
    closesocket_compat(listen_fd_);
    listen_fd_ = -1;
    return false;
  }
  set_nonblocking(listen_fd_);
  std::cout << "pv_voice_host: IPC listening on 0.0.0.0:" << port
            << " (game connects to 127.0.0.1:" << port << ")" << std::endl;
  return true;
}

void IpcServer::Stop() {
  CloseClientLocked();
  if (listen_fd_ >= 0) {
    closesocket_compat(listen_fd_);
    listen_fd_ = -1;
  }
}

void IpcServer::CloseClientLocked() {
  const int fd = client_fd_.exchange(-1);
  if (fd >= 0) {
    closesocket_compat(fd);
  }
  recv_buf_.clear();
}

void IpcServer::Poll() {
  if (listen_fd_ < 0) {
    return;
  }
  if (client_fd_.load() < 0) {
    sockaddr_in peer{};
    socklen_t len = sizeof(peer);
    const int c = static_cast<int>(
        ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&peer), &len));
    if (c >= 0) {
      set_nonblocking(c);
      client_fd_.store(c);
      recv_buf_.clear();
      std::cout << "pv_voice_host: game connected via IPC" << std::endl;
    }
  }
  if (client_fd_.load() >= 0) {
    if (!ReadFramesFromClient()) {
      std::cout << "pv_voice_host: game disconnected" << std::endl;
      CloseClientLocked();
    }
  }
}

bool IpcServer::ReadFramesFromClient() {
  const int fd = client_fd_.load();
  if (fd < 0) {
    return false;
  }
  char tmp[4096];
  for (;;) {
#ifdef _WIN32
    const int n = recv(fd, tmp, sizeof(tmp), 0);
#else
    const ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
#endif
    if (n == 0) {
      return false;
    }
    if (n < 0) {
#ifdef _WIN32
      const int err = WSAGetLastError();
      if (err == WSAEWOULDBLOCK) {
        break;
      }
#else
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      }
#endif
      return false;
    }
    recv_buf_.append(tmp, static_cast<size_t>(n));
  }

  while (recv_buf_.size() >= 4) {
    uint32_t len = 0;
    std::memcpy(&len, recv_buf_.data(), 4);
    if (len > 1u << 20) {
      return false;
    }
    if (recv_buf_.size() < 4 + len) {
      break;
    }
    const std::string json = recv_buf_.substr(4, len);
    recv_buf_.erase(0, 4 + len);
    if (handler_) {
      handler_(json);
    }
  }
  return true;
}

void IpcServer::Send(const std::string& json) {
  const int fd = client_fd_.load();
  if (fd < 0) {
    return;
  }
  const std::string frame = ipc::Frame(json);
  std::lock_guard<std::mutex> lock(send_mu_);
  size_t off = 0;
  while (off < frame.size()) {
#ifdef _WIN32
    const int n = ::send(fd, frame.data() + off, static_cast<int>(frame.size() - off), 0);
#else
    const ssize_t n = ::send(fd, frame.data() + off, frame.size() - off, 0);
#endif
    if (n <= 0) {
      return;
    }
    off += static_cast<size_t>(n);
  }
}

void IpcServer::PublishStatus(const std::string& status, const std::string& local_name) {
  std::ostringstream oss;
  oss << "{\"op\":\"status\",\"status\":\"" << ipc::JsonEscape(status) << "\",\"local_name\":\""
      << ipc::JsonEscape(local_name) << "\"}";
  Send(oss.str());
}

void IpcServer::PublishMembers(const std::vector<IpcMember>& members) {
  std::ostringstream oss;
  oss << "{\"op\":\"members\",\"members\":[";
  for (size_t i = 0; i < members.size(); ++i) {
    if (i) {
      oss << ',';
    }
    oss << "{\"id\":\"" << members[i].id << "\",\"name\":\"" << ipc::JsonEscape(members[i].name)
        << "\",\"steam_name\":\"" << ipc::JsonEscape(members[i].steam_name) << "\"}";
  }
  oss << "]}";
  Send(oss.str());
}

}  // namespace pv

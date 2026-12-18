#include "peer_net.hpp"

#include <chrono>
#include <cstring>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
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

#pragma pack(push, 1)
struct PacketHdr {
  char magic[4];  // PVVC
  uint8_t version;
  uint8_t type;
  uint16_t reserved;
  uint64_t peer_id;
  uint32_t lobby_hash;
};
#pragma pack(pop)

enum : uint8_t { kDiscover = 1, kPose = 2, kAudio = 3 };

void EnsureSockets() {
#ifdef _WIN32
  static bool once = false;
  if (!once) {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    once = true;
  }
#endif
}

bool ParseHostPort(const std::string& hp, sockaddr_in& out) {
  const auto colon = hp.rfind(':');
  if (colon == std::string::npos) {
    return false;
  }
  const std::string host = hp.substr(0, colon);
  const int port = std::stoi(hp.substr(colon + 1));
  out = {};
  out.sin_family = AF_INET;
  out.sin_port = htons(static_cast<uint16_t>(port));
  return inet_pton(AF_INET, host.c_str(), &out.sin_addr) == 1;
}

}  // namespace

PeerNet::PeerNet() = default;
PeerNet::~PeerNet() { Stop(); }

bool PeerNet::Start(uint16_t udp_port, uint32_t lobby_hash, uint64_t local_id,
                    const std::string& local_name) {
  EnsureSockets();
  Stop();
  port_ = udp_port;
  lobby_hash_ = lobby_hash;
  local_id_ = local_id;
  local_name_ = local_name;

  fd_ = static_cast<int>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
  if (fd_ < 0) {
    return false;
  }
  int yes = 1;
  setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
  setsockopt(fd_, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(udp_port);
  if (bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    closesocket_compat(fd_);
    fd_ = -1;
    return false;
  }
  set_nonblocking(fd_);
  std::cout << "pv_voice_host: UDP voice on *:" << udp_port << " lobby_hash=" << lobby_hash
            << " peer_id=" << local_id << std::endl;
  return true;
}

void PeerNet::Stop() {
  if (fd_ >= 0) {
    closesocket_compat(fd_);
    fd_ = -1;
  }
}

void PeerNet::SetLocalName(const std::string& name) {
  std::lock_guard<std::mutex> lock(mu_);
  local_name_ = name;
}

void PeerNet::SetLocalId(uint64_t id) {
  std::lock_guard<std::mutex> lock(mu_);
  local_id_ = id ? id : 1ull;
}

void PeerNet::AddStaticPeer(const std::string& host_port) {
  sockaddr_in sa{};
  if (!ParseHostPort(host_port, sa)) {
    std::cerr << "pv_voice_host: bad peer '" << host_port << "'\n";
    return;
  }
  SockAddrStore store{};
  std::memcpy(store.data, &sa, sizeof(sa));
  store.len = sizeof(sa);
  std::lock_guard<std::mutex> lock(mu_);
  static_peers_.push_back(store);
  std::cout << "pv_voice_host: static peer " << host_port << std::endl;
}

bool PeerNet::SendTo(const SockAddrStore& to, const void* data, size_t n) {
  if (fd_ < 0 || to.len <= 0) {
    return false;
  }
#ifdef _WIN32
  return ::sendto(fd_, reinterpret_cast<const char*>(data), static_cast<int>(n), 0,
                  reinterpret_cast<const sockaddr*>(to.data), to.len) >= 0;
#else
  return ::sendto(fd_, data, n, 0, reinterpret_cast<const sockaddr*>(to.data),
                  static_cast<socklen_t>(to.len)) >= 0;
#endif
}

void PeerNet::SendDiscover() {
  PacketHdr hdr{};
  std::memcpy(hdr.magic, "PVVC", 4);
  hdr.version = 1;
  hdr.type = kDiscover;
  hdr.peer_id = local_id_;
  hdr.lobby_hash = lobby_hash_;

  std::string name;
  {
    std::lock_guard<std::mutex> lock(mu_);
    name = local_name_;
  }
  std::vector<uint8_t> pkt(sizeof(hdr) + 2 + name.size());
  std::memcpy(pkt.data(), &hdr, sizeof(hdr));
  const uint16_t nlen = static_cast<uint16_t>(name.size());
  std::memcpy(pkt.data() + sizeof(hdr), &nlen, 2);
  if (!name.empty()) {
    std::memcpy(pkt.data() + sizeof(hdr) + 2, name.data(), name.size());
  }

  // LAN broadcast
  sockaddr_in bcast{};
  bcast.sin_family = AF_INET;
  bcast.sin_port = htons(port_);
  bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);
  SockAddrStore bstore{};
  std::memcpy(bstore.data, &bcast, sizeof(bcast));
  bstore.len = sizeof(bcast);
  SendTo(bstore, pkt.data(), pkt.size());

  std::lock_guard<std::mutex> lock(mu_);
  for (const auto& sp : static_peers_) {
    SendTo(sp, pkt.data(), pkt.size());
  }
  for (const auto& kv : addrs_) {
    SendTo(kv.second, pkt.data(), pkt.size());
  }
}

void PeerNet::SendPose(double x, double y, double z, int env, int radio) {
  PacketHdr hdr{};
  std::memcpy(hdr.magic, "PVVC", 4);
  hdr.version = 1;
  hdr.type = kPose;
  hdr.peer_id = local_id_;
  hdr.lobby_hash = lobby_hash_;

  std::vector<uint8_t> pkt(sizeof(hdr) + sizeof(double) * 3 + sizeof(int32_t) * 2);
  size_t off = 0;
  std::memcpy(pkt.data() + off, &hdr, sizeof(hdr));
  off += sizeof(hdr);
  std::memcpy(pkt.data() + off, &x, 8);
  off += 8;
  std::memcpy(pkt.data() + off, &y, 8);
  off += 8;
  std::memcpy(pkt.data() + off, &z, 8);
  off += 8;
  const int32_t e = env;
  const int32_t r = radio;
  std::memcpy(pkt.data() + off, &e, 4);
  off += 4;
  std::memcpy(pkt.data() + off, &r, 4);

  std::lock_guard<std::mutex> lock(mu_);
  for (const auto& kv : addrs_) {
    SendTo(kv.second, pkt.data(), pkt.size());
  }
  for (const auto& sp : static_peers_) {
    SendTo(sp, pkt.data(), pkt.size());
  }
}

void PeerNet::SendAudio(const int16_t* pcm, size_t samples) {
  if (!pcm || samples == 0 || samples > 2000) {
    return;
  }
  PacketHdr hdr{};
  std::memcpy(hdr.magic, "PVVC", 4);
  hdr.version = 1;
  hdr.type = kAudio;
  hdr.peer_id = local_id_;
  hdr.lobby_hash = lobby_hash_;

  const uint32_t seq = ++audio_seq_;
  const uint16_t ns = static_cast<uint16_t>(samples);
  std::vector<uint8_t> pkt(sizeof(hdr) + 4 + 2 + samples * 2);
  size_t off = 0;
  std::memcpy(pkt.data() + off, &hdr, sizeof(hdr));
  off += sizeof(hdr);
  std::memcpy(pkt.data() + off, &seq, 4);
  off += 4;
  std::memcpy(pkt.data() + off, &ns, 2);
  off += 2;
  std::memcpy(pkt.data() + off, pcm, samples * 2);

  std::lock_guard<std::mutex> lock(mu_);
  for (const auto& kv : addrs_) {
    if (kv.first == local_id_) {
      continue;
    }
    SendTo(kv.second, pkt.data(), pkt.size());
  }
  for (const auto& sp : static_peers_) {
    SendTo(sp, pkt.data(), pkt.size());
  }
}

void PeerNet::HandlePacket(const uint8_t* data, size_t n, const SockAddrStore& from, uint64_t now_ms) {
  if (n < sizeof(PacketHdr)) {
    return;
  }
  PacketHdr hdr{};
  std::memcpy(&hdr, data, sizeof(hdr));
  if (std::memcmp(hdr.magic, "PVVC", 4) != 0 || hdr.version != 1) {
    return;
  }
  if (hdr.lobby_hash != lobby_hash_ || hdr.peer_id == local_id_) {
    return;
  }

  {
    std::lock_guard<std::mutex> lock(mu_);
    addrs_[hdr.peer_id] = from;
  }

  if (hdr.type == kDiscover) {
    std::string name;
    if (n >= sizeof(hdr) + 2) {
      uint16_t nlen = 0;
      std::memcpy(&nlen, data + sizeof(hdr), 2);
      if (sizeof(hdr) + 2 + nlen <= n) {
        name.assign(reinterpret_cast<const char*>(data + sizeof(hdr) + 2), nlen);
      }
    }
    PeerInfo info;
    {
      std::lock_guard<std::mutex> lock(mu_);
      info = peers_[hdr.peer_id];
      info.id = hdr.peer_id;
      if (!name.empty()) {
        info.name = name;
      }
      info.last_ms = now_ms;
      // Encode address string for UI
      const auto* sa = reinterpret_cast<const sockaddr_in*>(from.data);
      char ip[64]{};
      inet_ntop(AF_INET, &sa->sin_addr, ip, sizeof(ip));
      info.addr = std::string(ip) + ":" + std::to_string(ntohs(sa->sin_port));
      peers_[hdr.peer_id] = info;
    }
    if (on_peer_) {
      on_peer_(info);
    }
    return;
  }

  if (hdr.type == kPose && n >= sizeof(hdr) + 8 * 3 + 8) {
    double x, y, z;
    int32_t env, radio;
    size_t off = sizeof(hdr);
    std::memcpy(&x, data + off, 8);
    off += 8;
    std::memcpy(&y, data + off, 8);
    off += 8;
    std::memcpy(&z, data + off, 8);
    off += 8;
    std::memcpy(&env, data + off, 4);
    off += 4;
    std::memcpy(&radio, data + off, 4);
    PeerInfo info;
    {
      std::lock_guard<std::mutex> lock(mu_);
      info = peers_[hdr.peer_id];
      info.id = hdr.peer_id;
      info.x = x;
      info.y = y;
      info.z = z;
      info.env = env;
      info.radio = radio;
      info.has_pose = true;
      info.last_ms = now_ms;
      peers_[hdr.peer_id] = info;
    }
    if (on_peer_) {
      on_peer_(info);
    }
    return;
  }

  if (hdr.type == kAudio && n >= sizeof(hdr) + 6) {
    uint16_t ns = 0;
    std::memcpy(&ns, data + sizeof(hdr) + 4, 2);
    const size_t need = sizeof(hdr) + 6 + static_cast<size_t>(ns) * 2;
    if (n < need || ns == 0) {
      return;
    }
    const auto* pcm = reinterpret_cast<const int16_t*>(data + sizeof(hdr) + 6);
    {
      std::lock_guard<std::mutex> lock(mu_);
      auto& p = peers_[hdr.peer_id];
      p.id = hdr.peer_id;
      p.last_ms = now_ms;
    }
    if (on_audio_) {
      on_audio_(hdr.peer_id, pcm, ns);
    }
  }
}

void PeerNet::Poll(uint64_t now_ms) {
  if (fd_ < 0) {
    return;
  }
  if (now_ms - last_discover_ms_ > 2000) {
    last_discover_ms_ = now_ms;
    SendDiscover();
  }

  for (;;) {
    uint8_t buf[4096];
    SockAddrStore from{};
#ifdef _WIN32
    int flen = sizeof(from.data);
    const int n = ::recvfrom(fd_, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                             reinterpret_cast<sockaddr*>(from.data), &flen);
    if (n < 0) {
      if (WSAGetLastError() == WSAEWOULDBLOCK) {
        break;
      }
      break;
    }
    from.len = flen;
#else
    socklen_t flen = sizeof(from.data);
    const ssize_t n =
        ::recvfrom(fd_, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(from.data), &flen);
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      }
      break;
    }
    from.len = static_cast<int>(flen);
#endif
    HandlePacket(buf, static_cast<size_t>(n), from, now_ms);
  }

  // Drop stale peers
  std::lock_guard<std::mutex> lock(mu_);
  for (auto it = peers_.begin(); it != peers_.end();) {
    if (now_ms - it->second.last_ms > 10000) {
      addrs_.erase(it->first);
      it = peers_.erase(it);
    } else {
      ++it;
    }
  }
}

std::vector<PeerInfo> PeerNet::Peers() const {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<PeerInfo> out;
  out.reserve(peers_.size());
  for (const auto& kv : peers_) {
    out.push_back(kv.second);
  }
  return out;
}

}  // namespace pv

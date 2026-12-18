#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace pv {

struct PeerInfo {
  uint64_t id = 0;
  std::string name;
  std::string addr;  // "ip:port"
  double x = 0, y = 0, z = 0;
  int env = 0;
  int radio = 0;
  bool has_pose = false;
  uint64_t last_ms = 0;
};

// UDP lobby voice: discovery + PCM frames keyed by lobby_secret.
class PeerNet {
 public:
  using AudioHandler = std::function<void(uint64_t peer_id, const int16_t* pcm, size_t samples)>;
  using PeerHandler = std::function<void(const PeerInfo& peer)>;

  PeerNet();
  ~PeerNet();

  bool Start(uint16_t udp_port, uint32_t lobby_hash, uint64_t local_id, const std::string& local_name);
  void Stop();
  void AddStaticPeer(const std::string& host_port);
  void Poll(uint64_t now_ms);
  void SendDiscover();
  void SendPose(double x, double y, double z, int env, int radio);
  void SendAudio(const int16_t* pcm, size_t samples);

  void SetAudioHandler(AudioHandler h) { on_audio_ = std::move(h); }
  void SetPeerHandler(PeerHandler h) { on_peer_ = std::move(h); }

  std::vector<PeerInfo> Peers() const;
  void SetLocalName(const std::string& name);
  void SetLocalId(uint64_t id);

 private:
  struct SockAddrStore {
    uint8_t data[28]{};
    int len = 0;
  };

  bool SendTo(const SockAddrStore& to, const void* data, size_t n);
  void HandlePacket(const uint8_t* data, size_t n, const SockAddrStore& from, uint64_t now_ms);

  int fd_ = -1;
  uint16_t port_ = 0;
  uint32_t lobby_hash_ = 0;
  uint64_t local_id_ = 0;
  std::string local_name_;
  uint32_t audio_seq_ = 0;
  uint64_t last_discover_ms_ = 0;
  mutable std::mutex mu_;
  std::unordered_map<uint64_t, PeerInfo> peers_;
  std::unordered_map<uint64_t, SockAddrStore> addrs_;
  std::vector<SockAddrStore> static_peers_;
  AudioHandler on_audio_;
  PeerHandler on_peer_;
};

}  // namespace pv

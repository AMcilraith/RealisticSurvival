#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pv {

struct IpcMember {
  uint64_t id = 0;
  std::string name;
  std::string steam_name;
};

// TCP server: one game client. Length-prefixed JSON frames.
class IpcServer {
 public:
  using MessageHandler = std::function<void(const std::string& json)>;

  IpcServer();
  ~IpcServer();

  bool Start(uint16_t port);
  void Stop();
  void Poll();  // accept + read; invoke handler on main/host thread

  void SetHandler(MessageHandler h) { handler_ = std::move(h); }
  void Send(const std::string& json);
  void PublishStatus(const std::string& status, const std::string& local_name);
  void PublishMembers(const std::vector<IpcMember>& members);

  bool ClientConnected() const { return client_fd_.load() >= 0; }

 private:
  void CloseClientLocked();
  bool ReadFramesFromClient();

  int listen_fd_ = -1;
  std::atomic<int> client_fd_{-1};
  std::mutex send_mu_;
  std::string recv_buf_;
  MessageHandler handler_;
};

}  // namespace pv

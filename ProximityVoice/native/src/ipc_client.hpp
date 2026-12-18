#pragma once

#include "config.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace pv {

// TCP client from game DLL → pv_voice_host.
class IpcClient {
 public:
  IpcClient();
  ~IpcClient();

  bool Connect(const std::string& host_port);
  void Disconnect();
  bool Connected() const;

  void SendHello(const std::string& steam_name);
  void SendLocal(double x, double y, double z, int env, int radio);
  void SendRemote(uint64_t id, double x, double y, double z, int env, int radio);
  void SendClearRemote(uint64_t id);
  void SendRadio(int radio);
  void SendRadioKey(const std::string& key);
  void SendSelfMute(int muted);
  void SendInWorld(int in_world);
  void Tick();  // read host→game frames (status/members)

  std::string Status() const;
  std::string LocalName() const;
  std::string MembersTsv() const;  // id\tname\tsteam\n

 private:
  void SendJson(const std::string& json);
  void HandleFrame(const std::string& json);

  mutable std::mutex mu_;
  int fd_ = -1;
  std::string recv_buf_;
  std::string status_ = "ipc_disconnected";
  std::string local_name_;
  std::string members_tsv_;
  std::string addr_;
};

}  // namespace pv

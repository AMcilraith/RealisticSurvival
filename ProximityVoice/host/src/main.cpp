#include "audio_engine.hpp"
#include "config.hpp"
#include "discord_bridge.hpp"
#include "engine_state.hpp"
#include "ipc_server.hpp"
#include "log.hpp"
#include "peer_net.hpp"
#include "pv_ipc_protocol.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

std::atomic<bool> g_run{true};

void OnSignal(int) { g_run.store(false); }

void PrintUsage(const char* argv0) {
  std::cerr
      << "Usage: " << argv0 << " --config <config.toml> [options]\n"
      << "  Proximity voice host (Discord Social SDK default — no open ports).\n"
      << "  Proton: run the Windows .exe via the run-voice-host.sh Wine wrapper.\n"
      << "\n"
      << "  --ipc-port N       TCP IPC (default 27800)\n"
      << "  --backend discord|p2p\n"
      << "  --udp-port N       p2p only\n"
      << "  --peer ip:port     p2p only\n";
}

uint16_t ParsePort(const std::string& addr, uint16_t fallback) {
  const auto colon = addr.rfind(':');
  if (colon == std::string::npos) {
    return fallback;
  }
  try {
    return static_cast<uint16_t>(std::stoi(addr.substr(colon + 1)));
  } catch (...) {
    return fallback;
  }
}

void SetupHostLog(const std::string& config_path) {
  try {
    const auto dir = std::filesystem::path(config_path).parent_path();
    pv::SetLogFilePath((dir / "proximity_voice_host.log").string());
  } catch (...) {
    pv::SetLogFilePath("proximity_voice_host.log");
  }
}

int RunDiscordBackend(pv::Config cfg, uint16_t ipc_port) {
#ifndef PV_HAS_DISCORD_SDK
  std::cerr << "This build was compiled without Discord Social SDK.\n"
            << "Rebuild the Windows host with the SDK, or use --backend p2p.\n";
  return 1;
#else
  // Host owns Discord — never load SDK inside the game under Proton.
  cfg.enable_discord = true;
  if (cfg.discord_auth_mode.empty()) {
    cfg.discord_auth_mode = "browser";
  }
  // Prefer browser OAuth on desktop (device auth asserts CanAuthorizeDevice).
  if (cfg.discord_auth_mode == "device") {
    std::cout << "pv_voice_host: switching auth_mode device→browser (desktop-safe)\n";
    cfg.discord_auth_mode = "browser";
  }
  cfg.discord_auto_authorize = true;

  if (cfg.discord_application_id == 0) {
    std::cerr << "discord_application_id missing in config.toml\n";
    return 1;
  }

  pv::EngineState engine;
  engine.SetConfig(cfg);

  pv::DiscordBridge discord;
  if (!discord.Init(cfg, &engine)) {
    std::cerr << "Discord Init failed — check application id / Public Client / logs\n";
    return 1;
  }

  pv::IpcServer ipc;
  if (!ipc.Start(ipc_port)) {
    std::cerr << "Failed to bind IPC port " << ipc_port << "\n";
    return 1;
  }

  std::string local_name;

  ipc.SetHandler([&](const std::string& json) {
    std::string op;
    if (!pv::ipc::JsonExtractString(json, "op", op)) {
      return;
    }
    if (op == "hello" || op == "steam_name") {
      std::string name;
      if (pv::ipc::JsonExtractString(json, "steam_name", name) && !name.empty()) {
        local_name = name;
        discord.SetLocalSteamName(name);
        std::cout << "pv_voice_host: steam_name='" << name << "'\n";
      }
      return;
    }
    if (op == "local") {
      double x = 0, y = 0, z = 0;
      int64_t env = 0, radio = 0;
      pv::ipc::JsonExtractNumber(json, "x", x);
      pv::ipc::JsonExtractNumber(json, "y", y);
      pv::ipc::JsonExtractNumber(json, "z", z);
      pv::ipc::JsonExtractInt(json, "env", env);
      pv::ipc::JsonExtractInt(json, "radio", radio);
      engine.SetLocal(x, y, z, static_cast<int>(env), static_cast<int>(radio));
      return;
    }
    if (op == "remote") {
      uint64_t id = 0;
      double x = 0, y = 0, z = 0;
      int64_t env = 0, radio = 0;
      if (!pv::ipc::JsonExtractU64(json, "id", id)) {
        return;
      }
      pv::ipc::JsonExtractNumber(json, "x", x);
      pv::ipc::JsonExtractNumber(json, "y", y);
      pv::ipc::JsonExtractNumber(json, "z", z);
      pv::ipc::JsonExtractInt(json, "env", env);
      pv::ipc::JsonExtractInt(json, "radio", radio);
      engine.SetRemote(id, x, y, z, static_cast<int>(env), static_cast<int>(radio));
      return;
    }
    if (op == "clear_remote") {
      uint64_t id = 0;
      if (pv::ipc::JsonExtractU64(json, "id", id)) {
        engine.ClearRemote(id);
      }
      return;
    }
    if (op == "radio") {
      int64_t radio = 0;
      pv::ipc::JsonExtractInt(json, "radio", radio);
      engine.SetRadio(static_cast<int>(radio));
      discord.OnLocalRadioChanged(radio ? 1 : 0);
      return;
    }
    if (op == "radio_key") {
      std::string key;
      if (pv::ipc::JsonExtractString(json, "key", key) && !key.empty()) {
        engine.SetRadioKey(key);
      }
      return;
    }
    if (op == "self_mute") {
      int64_t v = 0;
      pv::ipc::JsonExtractInt(json, "v", v);
      discord.SetSelfMute(v != 0);
      return;
    }
    if (op == "in_world") {
      int64_t v = 0;
      pv::ipc::JsonExtractInt(json, "v", v);
      discord.SetInWorld(v != 0);
      if (v == 0) {
        engine.ClearAllRemotes();
      }
      return;
    }
    if (op == "ping") {
      ipc.Send("{\"op\":\"pong\"}");
    }
  });

  std::cout << "pv_voice_host: Discord backend — lobby='" << cfg.lobby_secret << "'\n";
  std::cout << "Lobby joins only after the game reports in_world (not menus).\n";
  std::cout << "Complete Discord login in the browser if prompted. No UDP ports needed.\n";
  std::cout << "IPC bound on 0.0.0.0:" << ipc_port
            << " (game connects to 127.0.0.1:" << ipc_port << ")\n";
  std::cout << "Host exits ~20s after the game disconnects (map reloads reconnect within grace).\n";
  std::cout.flush();
  std::cerr.flush();

  auto last_status = std::chrono::steady_clock::now();
  bool ever_connected = false;
  bool waiting_exit = false;
  auto disconnect_since = std::chrono::steady_clock::now();
  // Map loads / UE4SS restarts briefly drop IPC — wait before quitting.
  constexpr auto kDisconnectGrace = std::chrono::seconds(20);

  while (g_run.load()) {
    ipc.Poll();
    discord.Tick();

    const bool connected = ipc.ClientConnected();
    if (connected) {
      ever_connected = true;
      waiting_exit = false;
    } else if (ever_connected) {
      if (!waiting_exit) {
        waiting_exit = true;
        disconnect_since = std::chrono::steady_clock::now();
        std::cout << "pv_voice_host: game disconnected — will exit in "
                  << kDisconnectGrace.count() << "s if it does not reconnect\n";
      } else if (std::chrono::steady_clock::now() - disconnect_since > kDisconnectGrace) {
        std::cout << "pv_voice_host: game stayed disconnected — shutting down "
                     "(exiting because game left)\n";
        g_run.store(false);
        break;
      }
    }

    const auto now = std::chrono::steady_clock::now();
    if (now - last_status > std::chrono::seconds(2)) {
      last_status = now;
      std::vector<pv::IpcMember> members;
      for (const auto& m : discord.LobbyMembers()) {
        members.push_back({m.user_id, m.discord_name, m.steam_name});
      }
      const std::string dn = discord.LocalDiscordName();
      if (local_name.empty() && !dn.empty()) {
        local_name = dn;
      }
      ipc.PublishMembers(members);
      ipc.PublishStatus(discord.Status() + " " + engine.StatusLine() +
                            " ipc=" + (connected ? "up" : "waiting"),
                        local_name.empty() ? dn : local_name);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  discord.Shutdown();
  ipc.Stop();
  return 0;
#endif
}

int RunP2pBackend(pv::Config cfg, uint16_t ipc_port, uint16_t udp_port,
                  std::vector<std::string> peers) {
  std::string local_name = "player";
  uint64_t local_id = pv::ipc::HashNameFnv1a64(local_name.c_str());
  const uint32_t lobby_hash = pv::ipc::HashLobby(cfg.lobby_secret);

  pv::EngineState engine;
  engine.SetConfig(cfg);

  pv::IpcServer ipc;
  pv::PeerNet net;
  pv::AudioEngine audio;

  if (!ipc.Start(ipc_port)) {
    std::cerr << "Failed to bind IPC port " << ipc_port << "\n";
    return 1;
  }
  if (!net.Start(udp_port, lobby_hash, local_id, local_name)) {
    std::cerr << "Failed to bind UDP port " << udp_port << "\n";
    return 1;
  }
  for (const auto& p : peers) {
    net.AddStaticPeer(p);
  }

  net.SetPeerHandler([&](const pv::PeerInfo& peer) {
    if (peer.has_pose) {
      engine.SetRemote(peer.id, peer.x, peer.y, peer.z, peer.env, peer.radio);
      engine.SetRemoteMetaRadio(peer.id, peer.radio);
    } else if (cfg.lobby_voice_fallback) {
      engine.EnsureOpenMicRemote(peer.id);
    }
  });

  net.SetAudioHandler([&](uint64_t peer_id, const int16_t* pcm, size_t samples) {
    audio.PushRemotePcm(peer_id, pcm, samples);
  });

  if (!audio.Start(&engine, 48000)) {
    std::cerr << "Audio init failed (check mic/speaker permissions)\n";
    return 1;
  }
  audio.SetCaptureHandler([&](const int16_t* pcm, size_t samples) { net.SendAudio(pcm, samples); });

  ipc.SetHandler([&](const std::string& json) {
    std::string op;
    if (!pv::ipc::JsonExtractString(json, "op", op)) {
      return;
    }
    if (op == "hello" || op == "steam_name") {
      std::string name;
      if (pv::ipc::JsonExtractString(json, "steam_name", name) && !name.empty()) {
        local_name = name;
        local_id = pv::ipc::HashNameFnv1a64(name.c_str());
        net.SetLocalName(name);
        net.SetLocalId(local_id);
        std::cout << "pv_voice_host: steam_name='" << name << "' id=" << local_id << "\n";
      }
      return;
    }
    if (op == "local") {
      double x = 0, y = 0, z = 0;
      int64_t env = 0, radio = 0;
      pv::ipc::JsonExtractNumber(json, "x", x);
      pv::ipc::JsonExtractNumber(json, "y", y);
      pv::ipc::JsonExtractNumber(json, "z", z);
      pv::ipc::JsonExtractInt(json, "env", env);
      pv::ipc::JsonExtractInt(json, "radio", radio);
      engine.SetLocal(x, y, z, static_cast<int>(env), static_cast<int>(radio));
      net.SendPose(x, y, z, static_cast<int>(env), static_cast<int>(radio));
      return;
    }
    if (op == "remote") {
      uint64_t id = 0;
      double x = 0, y = 0, z = 0;
      int64_t env = 0, radio = 0;
      if (!pv::ipc::JsonExtractU64(json, "id", id)) {
        return;
      }
      pv::ipc::JsonExtractNumber(json, "x", x);
      pv::ipc::JsonExtractNumber(json, "y", y);
      pv::ipc::JsonExtractNumber(json, "z", z);
      pv::ipc::JsonExtractInt(json, "env", env);
      pv::ipc::JsonExtractInt(json, "radio", radio);
      engine.SetRemote(id, x, y, z, static_cast<int>(env), static_cast<int>(radio));
      return;
    }
    if (op == "clear_remote") {
      uint64_t id = 0;
      if (pv::ipc::JsonExtractU64(json, "id", id)) {
        engine.ClearRemote(id);
      }
      return;
    }
    if (op == "radio") {
      int64_t radio = 0;
      pv::ipc::JsonExtractInt(json, "radio", radio);
      engine.SetRadio(static_cast<int>(radio));
      const auto pose = engine.Local();
      net.SendPose(pose.pos.x, pose.pos.y, pose.pos.z, pose.env, radio ? 1 : 0);
      return;
    }
    if (op == "radio_key") {
      std::string key;
      if (pv::ipc::JsonExtractString(json, "key", key) && !key.empty()) {
        engine.SetRadioKey(key);
      }
      return;
    }
    if (op == "self_mute") {
      int64_t v = 0;
      pv::ipc::JsonExtractInt(json, "v", v);
      engine.SetSelfMute(v != 0);
      if (v != 0) {
        engine.SetRadio(0);
      }
      return;
    }
    if (op == "in_world") {
      int64_t v = 0;
      pv::ipc::JsonExtractInt(json, "v", v);
      if (v == 0) {
        engine.ClearAllRemotes();
      }
      return;
    }
    if (op == "ping") {
      ipc.Send("{\"op\":\"pong\"}");
    }
  });

  std::cout << "pv_voice_host: p2p backend — lobby='" << cfg.lobby_secret
            << "' (UDP peers; open firewall if WAN)\n";
  std::cout << "Host exits ~20s after the game disconnects (map reloads reconnect within grace).\n";

  auto last_status = std::chrono::steady_clock::now();
  bool ever_connected = false;
  bool waiting_exit = false;
  auto disconnect_since = std::chrono::steady_clock::now();
  constexpr auto kDisconnectGrace = std::chrono::seconds(20);

  while (g_run.load()) {
    const auto now = std::chrono::steady_clock::now();
    const uint64_t now_ms = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());

    ipc.Poll();
    net.Poll(now_ms);

    const bool connected = ipc.ClientConnected();
    if (connected) {
      ever_connected = true;
      waiting_exit = false;
    } else if (ever_connected) {
      if (!waiting_exit) {
        waiting_exit = true;
        disconnect_since = now;
        std::cout << "pv_voice_host: game disconnected — will exit in "
                  << kDisconnectGrace.count() << "s if it does not reconnect\n";
      } else if (now - disconnect_since > kDisconnectGrace) {
        std::cout << "pv_voice_host: game stayed disconnected — shutting down "
                     "(exiting because game left)\n";
        g_run.store(false);
        break;
      }
    }

    if (now - last_status > std::chrono::seconds(2)) {
      last_status = now;
      const auto peers_now = net.Peers();
      std::vector<pv::IpcMember> members;
      members.push_back({local_id, local_name, local_name});
      for (const auto& p : peers_now) {
        members.push_back(
            {p.id, p.name.empty() ? std::to_string(p.id) : p.name, p.name});
      }
      ipc.PublishMembers(members);
      ipc.PublishStatus(engine.StatusLine() + " peers=" + std::to_string(peers_now.size()) +
                            " ipc=" + (ipc.ClientConnected() ? "up" : "waiting"),
                        local_name);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  audio.Stop();
  net.Stop();
  ipc.Stop();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::string config_path;
  uint16_t ipc_port = pv::ipc::kDefaultTcpPort;
  uint16_t udp_port = pv::ipc::kDefaultUdpPort;
  std::vector<std::string> peers;
  std::string backend_override;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if ((a == "--config" || a == "-c") && i + 1 < argc) {
      config_path = argv[++i];
    } else if (a == "--ipc-port" && i + 1 < argc) {
      ipc_port = static_cast<uint16_t>(std::stoi(argv[++i]));
    } else if (a == "--udp-port" && i + 1 < argc) {
      udp_port = static_cast<uint16_t>(std::stoi(argv[++i]));
    } else if (a == "--peer" && i + 1 < argc) {
      peers.emplace_back(argv[++i]);
    } else if (a == "--backend" && i + 1 < argc) {
      backend_override = argv[++i];
    } else if (a == "--help" || a == "-h") {
      PrintUsage(argv[0]);
      return 0;
    } else {
      std::cerr << "Unknown arg: " << a << "\n";
      PrintUsage(argv[0]);
      return 1;
    }
  }

  if (config_path.empty()) {
    PrintUsage(argv[0]);
    return 1;
  }

  std::signal(SIGINT, OnSignal);
#ifndef _WIN32
  std::signal(SIGTERM, OnSignal);
#endif

  SetupHostLog(config_path);

  pv::Config cfg;
  if (!pv::LoadConfig(config_path.c_str(), cfg)) {
    std::cerr << "Warning: could not fully load config; using defaults where needed\n";
  }
  if (!cfg.voice_ipc_addr.empty()) {
    ipc_port = ParsePort(cfg.voice_ipc_addr, ipc_port);
  }
  if (cfg.voice_udp_port > 0) {
    udp_port = static_cast<uint16_t>(cfg.voice_udp_port);
  }
  for (const auto& p : cfg.voice_peers) {
    peers.push_back(p);
  }

  std::string backend = backend_override.empty() ? cfg.voice_backend : backend_override;
  if (backend != "p2p" && backend != "discord") {
    backend = "discord";
  }

  if (backend == "discord") {
    return RunDiscordBackend(cfg, ipc_port);
  }
  return RunP2pBackend(cfg, ipc_port, udp_port, peers);
}

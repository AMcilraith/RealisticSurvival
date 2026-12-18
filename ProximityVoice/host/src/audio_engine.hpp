#pragma once

#include "engine_state.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace pv {

// miniaudio duplex + EngineState DSP for capture TX / receive mix.
class AudioEngine {
 public:
  using CaptureHandler = std::function<void(const int16_t* pcm, size_t samples)>;

  AudioEngine();
  ~AudioEngine();

  bool Start(EngineState* state, int sample_rate = 48000);
  void Stop();

  void SetCaptureHandler(CaptureHandler h);
  // Push already-DSP'd or raw receive PCM for a peer into the play mix.
  void PushRemotePcm(uint64_t peer_id, const int16_t* pcm, size_t samples);

  bool Running() const { return running_.load(); }

 private:
  struct Impl;
  Impl* impl_ = nullptr;
  std::atomic<bool> running_{false};
};

}  // namespace pv

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "audio_engine.hpp"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <unordered_map>

namespace pv {
namespace {

struct AudioEngineImpl {
  ma_device device{};
  EngineState* state = nullptr;
  int sample_rate = 48000;
  AudioEngine::CaptureHandler on_capture;
  std::mutex mix_mu;
  std::unordered_map<uint64_t, std::vector<int16_t>> pending;
  std::vector<int16_t> capture_scratch;
};

void DataCallback(ma_device* device, void* output, const void* input, ma_uint32 frame_count) {
  auto* impl = static_cast<AudioEngineImpl*>(device->pUserData);
  if (!impl) {
    return;
  }
  auto* out = static_cast<int16_t*>(output);
  const auto* in = static_cast<const int16_t*>(input);
  const size_t samples = frame_count;

  if (out) {
    std::fill(out, out + samples, int16_t{0});
    std::lock_guard<std::mutex> lock(impl->mix_mu);
    for (auto& kv : impl->pending) {
      auto& q = kv.second;
      const size_t n = std::min(q.size(), samples);
      for (size_t i = 0; i < n; ++i) {
        const int32_t s = static_cast<int32_t>(out[i]) + q[i];
        out[i] = static_cast<int16_t>(std::max(-32768, std::min(32767, s)));
      }
      if (n > 0) {
        q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(n));
      }
    }
  }

  if (in && impl->state) {
    impl->capture_scratch.assign(in, in + samples);
    impl->state->ProcessCaptured(impl->capture_scratch.data(), samples, impl->sample_rate, 1);
    if (impl->on_capture) {
      impl->on_capture(impl->capture_scratch.data(), samples);
    }
  }
}

}  // namespace

struct AudioEngine::Impl : AudioEngineImpl {};

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine() { Stop(); }

void AudioEngine::SetCaptureHandler(CaptureHandler h) {
  if (impl_) {
    impl_->on_capture = std::move(h);
  }
}

bool AudioEngine::Start(EngineState* state, int sample_rate) {
  Stop();
  impl_ = new Impl();
  impl_->state = state;
  impl_->sample_rate = sample_rate;

  ma_device_config cfg = ma_device_config_init(ma_device_type_duplex);
  cfg.capture.format = ma_format_s16;
  cfg.capture.channels = 1;
  cfg.playback.format = ma_format_s16;
  cfg.playback.channels = 1;
  cfg.sampleRate = static_cast<ma_uint32>(sample_rate);
  cfg.dataCallback = DataCallback;
  cfg.pUserData = static_cast<AudioEngineImpl*>(impl_);
  cfg.periodSizeInFrames = 960;

  if (ma_device_init(nullptr, &cfg, &impl_->device) != MA_SUCCESS) {
    std::cerr << "pv_voice_host: failed to open audio device\n";
    delete impl_;
    impl_ = nullptr;
    return false;
  }
  if (ma_device_start(&impl_->device) != MA_SUCCESS) {
    std::cerr << "pv_voice_host: failed to start audio device\n";
    ma_device_uninit(&impl_->device);
    delete impl_;
    impl_ = nullptr;
    return false;
  }
  running_.store(true);
  std::cout << "pv_voice_host: audio duplex @" << sample_rate << " Hz mono\n";
  return true;
}

void AudioEngine::Stop() {
  running_.store(false);
  if (!impl_) {
    return;
  }
  ma_device_uninit(&impl_->device);
  delete impl_;
  impl_ = nullptr;
}

void AudioEngine::PushRemotePcm(uint64_t peer_id, const int16_t* pcm, size_t samples) {
  if (!impl_ || !pcm || samples == 0) {
    return;
  }
  std::vector<int16_t> processed(pcm, pcm + samples);
  if (impl_->state) {
    impl_->state->ProcessReceived(peer_id, processed.data(), samples, impl_->sample_rate, 1);
  }
  std::lock_guard<std::mutex> lock(impl_->mix_mu);
  auto& q = impl_->pending[peer_id];
  if (q.size() > 9600) {
    q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(q.size() - 4800));
  }
  q.insert(q.end(), processed.begin(), processed.end());
}

}  // namespace pv

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  undef near
#  undef far
#  pragma comment(lib, "winmm.lib")
extern "C" __declspec(dllimport) BOOL WINAPI PlaySoundA(LPCSTR pszSound, HMODULE hmod, DWORD fdwSound);
#endif

namespace pv {

// Smooth raised-cosine trapezoidal gate for clean radio beep tones (no harsh clicks).
inline float RadioToneGate(float t, float t_start, float t_end, float ramp = 0.0035f) {
  if (t <= t_start || t >= t_end) {
    return 0.0f;
  }
  if (t < t_start + ramp) {
    const float u = (t - t_start) / ramp;
    return 0.5f * (1.0f - std::cos(3.14159265f * u));
  }
  if (t > t_end - ramp) {
    const float u = (t_end - t) / ramp;
    return 0.5f * (1.0f - std::cos(3.14159265f * u));
  }
  return 1.0f;
}

// Synthesize a single sample of an authentic walkie-talkie / marine VHF radio PTT beep:
// - press=true: brief squelch carrier-open click + classic two-tone "Talk Permit" chirp-beep
//               (1568 Hz -> 2093 Hz, band-limited with subtle radio speaker harmonics).
// - press=false: short two-step "Roger Beep" (1950 Hz -> 1460 Hz) + band-limited FM squelch tail.
inline float SynthesizeRadioBeepSample(float t, bool press, uint32_t& rng, float& bp_lp, float& bp_hp) {
  constexpr float kTwoPi = 6.283185307f;
  rng = rng * 1664525u + 1013904223u;
  const float white = (static_cast<float>(rng & 0xFFFFu) / 32768.0f) - 1.0f;

  float raw = 0.0f;
  if (press) {
    // 1) 0..10 ms: subtle carrier-open squelch tick
    const float click_env = RadioToneGate(t, 0.000f, 0.010f, 0.002f);
    const float click_sig = white * 0.18f * click_env;

    // 2) 12..46 ms: first Talk-Permit beep tone (1568 Hz + faint 2nd harmonic)
    const float env1 = RadioToneGate(t, 0.012f, 0.046f, 0.0035f);
    const float tone1 = (std::sin(kTwoPi * 1568.0f * t) * 0.88f +
                         std::sin(kTwoPi * 3136.0f * t) * 0.12f) *
                        env1;

    // 3) 54..104 ms: second higher Talk-Permit beep tone (2093 Hz + faint 2nd harmonic)
    const float env2 = RadioToneGate(t, 0.054f, 0.104f, 0.0040f);
    const float tone2 = (std::sin(kTwoPi * 2093.0f * t) * 0.88f +
                         std::sin(kTwoPi * 4186.0f * t) * 0.10f) *
                        env2;

    raw = click_sig + (tone1 + tone2) * 0.72f;
  } else {
    // 1) 0..34 ms: high roger beep Pip (1950 Hz)
    const float env1 = RadioToneGate(t, 0.002f, 0.034f, 0.0035f);
    const float tone1 = (std::sin(kTwoPi * 1950.0f * t) * 0.88f +
                         std::sin(kTwoPi * 3900.0f * t) * 0.10f) *
                        env1;

    // 2) 38..74 ms: lower roger confirmation tone (1460 Hz)
    const float env2 = RadioToneGate(t, 0.038f, 0.074f, 0.0035f);
    const float tone2 = (std::sin(kTwoPi * 1460.0f * t) * 0.88f +
                         std::sin(kTwoPi * 2920.0f * t) * 0.12f) *
                        env2;

    // 3) 76..122 ms: short band-limited FM squelch tail ("kshh") + gate close
    const float tail_env = RadioToneGate(t, 0.076f, 0.122f, 0.006f);
    const float tail = white * 0.24f * tail_env;

    raw = (tone1 + tone2) * 0.65f + tail;
  }

  // Pass through a 500 Hz - 3000 Hz 1-pole radio speaker bandpass + mild warm saturation
  // so both tones and squelch tail sound like they come from a real handheld transceiver speaker.
  bp_hp += 0.063f * (raw - bp_hp);
  const float hp = raw - bp_hp;
  bp_lp += 0.325f * (hp - bp_lp);
  return std::tanh(bp_lp * 1.45f) * 0.36f;
}

// Mix a short radio key-click / release chirp into an int16 PCM buffer (TX/RX beep).
inline void MixRadioClick(int16_t* data, size_t samples_per_channel, int sample_rate,
                          size_t channels, bool press, int& samples_remaining) {
  if (!data || samples_per_channel == 0 || channels == 0 || sample_rate <= 0) {
    return;
  }
  if (samples_remaining <= 0) {
    return;
  }

  const int total = samples_remaining;
  const size_t n = samples_per_channel;
  uint32_t rng = press ? 0xA53C9E21u : 0x7F4A7C15u;
  float bp_lp = 0.0f;
  float bp_hp = 0.0f;

  for (size_t i = 0; i < n && samples_remaining > 0; ++i, --samples_remaining) {
    const int idx = total - samples_remaining;
    const float t = static_cast<float>(idx) / static_cast<float>(sample_rate);
    const float s = SynthesizeRadioBeepSample(t, press, rng, bp_lp, bp_hp);
    for (size_t ch = 0; ch < channels; ++ch) {
      const size_t o = i * channels + ch;
      const int mixed = static_cast<int>(data[o]) + static_cast<int>(s * 32767.f);
      data[o] = static_cast<int16_t>(mixed < -32768 ? -32768 : (mixed > 32767 ? 32767 : mixed));
    }
  }
}

// Soft radio hiss mixed under speech (RX static bed).
inline void MixRadioStatic(int16_t* data, size_t samples_per_channel, size_t channels, float level,
                           uint32_t& rng) {
  if (!data || samples_per_channel == 0 || channels == 0 || level <= 0.f) {
    return;
  }
  for (size_t i = 0; i < samples_per_channel; ++i) {
    rng = rng * 1664525u + 1013904223u;
    const float u = static_cast<float>(rng & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu);
    const float n = (u * 2.f - 1.f) * level;
    for (size_t ch = 0; ch < channels; ++ch) {
      const size_t o = i * channels + ch;
      const int mixed = static_cast<int>(data[o]) + static_cast<int>(n * 32767.f);
      data[o] = static_cast<int16_t>(mixed < -32768 ? -32768 : (mixed > 32767 ? 32767 : mixed));
    }
  }
}

#ifdef _WIN32
inline std::vector<uint8_t> BuildRadioClickWav(bool press) {
  constexpr uint32_t kSampleRate = 48000;
  constexpr uint16_t kChannels = 1;
  constexpr uint16_t kBitsPerSample = 16;
  const uint32_t duration_ms = press ? 115u : 130u;
  const uint32_t num_samples = (kSampleRate * duration_ms) / 1000u;
  const uint32_t data_bytes = num_samples * sizeof(int16_t);
  const uint32_t riff_size = 36 + data_bytes;

  std::vector<uint8_t> wav(44 + data_bytes, 0);
  auto write_u32 = [&](size_t off, uint32_t v) { std::memcpy(&wav[off], &v, 4); };
  auto write_u16 = [&](size_t off, uint16_t v) { std::memcpy(&wav[off], &v, 2); };

  std::memcpy(&wav[0], "RIFF", 4);
  write_u32(4, riff_size);
  std::memcpy(&wav[8], "WAVEfmt ", 8);
  write_u32(16, 16);
  write_u16(20, 1);  // PCM
  write_u16(22, kChannels);
  write_u32(24, kSampleRate);
  write_u32(28, kSampleRate * kChannels * (kBitsPerSample / 8));
  write_u16(32, kChannels * (kBitsPerSample / 8));
  write_u16(34, kBitsPerSample);
  std::memcpy(&wav[36], "data", 4);
  write_u32(40, data_bytes);

  auto* pcm = reinterpret_cast<int16_t*>(&wav[44]);
  uint32_t rng = press ? 0xA53C9E21u : 0x7F4A7C15u;
  float bp_lp = 0.0f;
  float bp_hp = 0.0f;
  for (uint32_t i = 0; i < num_samples; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(kSampleRate);
    float s = SynthesizeRadioBeepSample(t, press, rng, bp_lp, bp_hp);
    if (s > 1.0f) s = 1.0f;
    if (s < -1.0f) s = -1.0f;
    pcm[i] = static_cast<int16_t>(s * 32767.0f);
  }
  return wav;
}
#endif

// Asynchronous in-process WAV radio sidetone beep (plays through default Windows audio output).
inline void PlayLocalRadioClick(bool press) {
#ifdef _WIN32
  static const std::vector<uint8_t> kPressWav = BuildRadioClickWav(true);
  static const std::vector<uint8_t> kReleaseWav = BuildRadioClickWav(false);
  const auto& wav = press ? kPressWav : kReleaseWav;
  ::PlaySoundA(reinterpret_cast<LPCSTR>(wav.data()), nullptr,
               0x0004u | 0x0001u | 0x0002u);  // SND_MEMORY | SND_ASYNC | SND_NODEFAULT
#else
  (void)press;
#endif
}

}  // namespace pv

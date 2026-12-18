#include "config.hpp"
#include "dsp.hpp"
#include "engine_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

static int fails = 0;

static void Expect(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++fails;
  } else {
    std::printf("ok: %s\n", msg);
  }
}

int main() {
  pv::Config cfg;
  pv::EngineState eng;
  eng.SetConfig(cfg);

  // Close surface speaker → audible
  {
    const auto m = pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_SURFACE, {200, 0, 0}, PV_ENV_SURFACE, false);
    Expect(m.mode == pv::MixMode::Surface && m.gain > 0.9f, "close surface full gain");
  }
  // Far surface → muted
  {
    const auto m =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_SURFACE, {20000, 0, 0}, PV_ENV_SURFACE, false);
    Expect(m.mode == pv::MixMode::Mute && m.gain == 0.f, "far surface muted");
  }
  // Underwater shorter range
  {
    const auto m =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_UNDERWATER, {2500, 0, 0}, PV_ENV_UNDERWATER, false);
    Expect(m.mode == pv::MixMode::Mute, "underwater beyond underwater_max muted");
  }
  // Cross medium
  {
    const auto m =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_SURFACE, {500, 0, 0}, PV_ENV_UNDERWATER, false);
    Expect(m.mode == pv::MixMode::CrossMedium && m.lpf_hz > 0.f, "cross-medium LPF");
  }
  // Interior both
  {
    const auto m =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_INTERIOR, {400, 0, 0}, PV_ENV_INTERIOR, false);
    Expect(m.mode == pv::MixMode::Interior && m.hpf_hz > 0.f, "interior HPF");
  }
  // Wall
  {
    const auto m =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_INTERIOR, {400, 0, 0}, PV_ENV_SURFACE, false);
    Expect(m.mode == pv::MixMode::Wall && m.gain < 0.5f, "wall attenuation");
  }
  // Radio overrides distance
  {
    const auto m =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_SURFACE, {50000, 0, 0}, PV_ENV_SURFACE, true);
    Expect(m.mode == pv::MixMode::Radio && m.gain == 1.f, "radio ignores distance");
  }

  // Interior mid-range should be quieter than near (mild floor, not 0.7 flat).
  {
    const auto near =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_INTERIOR, {100, 0, 0}, PV_ENV_INTERIOR, false);
    const auto mid =
        pv::ComputeMix(cfg, {0, 0, 0}, PV_ENV_INTERIOR, {2000, 0, 0}, PV_ENV_INTERIOR, false);
    Expect(near.gain > mid.gain + 0.05f, "interior distance attenuates");
    Expect(mid.gain >= 0.3f && mid.gain < 0.7f, "interior mild floor not flat 0.7");
  }

  // Surface muffling LPF coeffs must update within Surface mode (sticky-filter regression).
  {
    pv::PerUserDspState st;
    std::vector<int16_t> pcm(96, 8000);
    pv::MixParams close;
    close.mode = pv::MixMode::Surface;
    close.gain = 1.f;
    close.lpf_hz = 0.f;
    pv::ApplyReceiveDsp(cfg, st, close, pcm.data(), 48, 48000, 2);
    const float a_close = st.lpf.a;
    pv::MixParams far;
    far.mode = pv::MixMode::Surface;
    far.gain = 0.4f;
    far.lpf_hz = cfg.surface_muffle_lpf_hz;
    pv::ApplyReceiveDsp(cfg, st, far, pcm.data(), 48, 48000, 2);
    Expect(st.lpf.a != a_close && st.last_lpf_hz == far.lpf_hz,
           "surface muffling LPF updates without mode change");
  }

  // In-place DSP smoke
  std::vector<int16_t> pcm(480, 8000);
  pv::PerUserDspState st;
  pv::MixParams radio;
  radio.mode = pv::MixMode::Radio;
  radio.gain = 1.f;
  radio.use_band = true;
  radio.band_low = 300.f;
  radio.band_high = 3000.f;
  pv::ApplyReceiveDsp(cfg, st, radio, pcm.data(), 240, 48000, 2);
  Expect(true, "radio DSP ran");

  eng.SetLocal(0, 0, 0, PV_ENV_SURFACE, 1);
  eng.ProcessCaptured(pcm.data(), 240, 48000, 2);
  Expect(eng.LocalRadio(), "local radio set");

  eng.SetSelfMute(true);
  std::fill(pcm.begin(), pcm.end(), static_cast<int16_t>(8000));
  eng.ProcessCaptured(pcm.data(), 240, 48000, 2);
  Expect(pcm[0] == 0, "self-mute zeros capture");

  // Vehicle cabin acoustics (both players in PV_ENV_VEHICLE within cabin radius)
  {
    const auto vc =
        pv::ComputeMixEx(cfg, {0, 0, 0}, PV_ENV_VEHICLE, 0, {250, 0, 0}, PV_ENV_VEHICLE, 0);
    Expect(vc.mode == pv::MixMode::VehicleCabin && vc.gain > 0.7f && vc.reverb_mix > 0.f,
           "vehicle cabin acoustics inside same vehicle");
  }
  // Vehicle hull occlusion (one player in vehicle, one swimming outside)
  {
    const auto hull =
        pv::ComputeMixEx(cfg, {0, 0, 0}, PV_ENV_VEHICLE, 0, {400, 0, 0}, PV_ENV_UNDERWATER, 0);
    Expect(hull.mode == pv::MixMode::Wall && hull.lpf_hz == cfg.wall_lpf_hz,
           "vehicle-to-underwater hull occlusion");
  }
  // Vehicle radio mode (transmitting while in vehicle or with PV_RADIO_VEHICLE flag)
  {
    const auto vr = pv::ComputeMixEx(cfg, {0, 0, 0}, PV_ENV_VEHICLE, PV_RADIO_VEHICLE,
                                     {80000, 0, 0}, PV_ENV_UNDERWATER, PV_RADIO_TX | PV_RADIO_VEHICLE);
    Expect(vr.mode == pv::MixMode::VehicleRadio && vr.gain == 1.f &&
               vr.band_high == cfg.vehicle_radio_band_high_hz,
           "vehicle radio long-range mode");
  }
  // In-band 2475 Hz CTCSS radio pilot tone injection -> remote detection at 1000m distance
  {
    eng.SetSelfMute(false);
    eng.SetLocal(0, 0, 0, PV_ENV_SURFACE, PV_RADIO_TX);
    // Remote peer is 1000m (100,000 cm) away — far beyond proximity_max (4000 cm), with lua_radio=0.
    eng.SetRemote(999, 100000, 0, 0, PV_ENV_SURFACE, 0);
    std::vector<int16_t> tx_pcm(960, 2000);
    eng.ProcessCaptured(tx_pcm.data(), 960, 48000, 1);
    // Feed captured radio frame into remote receive processor; pilot detector should wake Radio mode!
    eng.ProcessReceived(999, tx_pcm.data(), 960, 48000, 1);
    bool non_zero = false;
    for (int16_t s : tx_pcm) {
      if (s != 0) {
        non_zero = true;
        break;
      }
    }
    Expect(non_zero, "in-band 2475 Hz radio pilot wakes long-range RX at 1000m");
  }

  std::printf("dsp_selftest %s\n", fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}

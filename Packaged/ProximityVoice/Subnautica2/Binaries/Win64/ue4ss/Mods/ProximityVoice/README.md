# Proximity Voice (Subnautica 2 — Native UWEVoiceChat)

UE4SS C++ and Lua mod that hooks directly into Subnautica 2's native `/Script/UWEVoiceChat` (`EOSVoiceChat` + FMOD `prox_voice.bank`) subsystem for realistic proximity voice chat with surface, underwater, habitat interior, vehicle cabin, wall occlusion, and handheld/vehicle/base radio DSP.

No Discord Social SDK, external host process, or manual lobby setup is required.

## Keybinds

| Action | Default | Config / Mod Settings |
|--------|---------|------------------------|
| Radio push-to-talk | Hold **B** | `radio_key` / **RadioKey** keybind |
| Mute microphone | Toggle **M** | **MuteKey** + **Muted** toggle |

## Features
- **Native UWEVoiceChat Integration**: Hooks `UUWEVoiceChatWorldSubsystem::TickClients`, `FUWEVoiceChatFMODInputClient::WriteSamples`, `FUWEVoiceChatFMODInputClient::Update3DAttributes`, and `UUWEVoiceChatWorldSubsystem::OnLocalCaptureAudioRead`.
- **Acoustics**:
  - **Surface**: Distance attenuation (`proximity_min` / `proximity_max`).
  - **Underwater**: 2-stage low-pass filter (`lpf_underwater_hz`) + depth-based muffling (`depth_lpf_factor`).
  - **Habitat Interior (`PV_ENV_INTERIOR`)**: Metallic bulkhead high-pass filter (`hpf_interior_hz`) + Schroeder room reverb (`interior_reverb_mix`).
  - **Vehicle Cabin (`PV_ENV_VEHICLE`)**: Shared cockpit clarity for co-passengers (`vehicle_cabin_radius`, `vehicle_cabin_hpf_hz`, `vehicle_cabin_reverb_mix`) and hull occlusion when speaking across a vehicle boundary.
  - **Cross-Medium & Wall Occlusion**: Air-water boundary damping (`lpf_cross_medium_hz`) and structural wall occlusion (`lpf_wall_hz`).
- **Radio System**:
  - **Handheld PTT (`B`)**, **Vehicle Transceiver** (automatic when piloting `ABaseVehiclePawn` / `BP_Tadpole`, extended `vehicle_radio_max` range and wider `250–3600 Hz` passband), and **Base Radio** (`BP_Radio` proximity).
  - **In-Band `2475 Hz` CTCSS Pilot Carrier**: Automatically wakes remote receivers at long range over native EOS voice chat and strips the carrier via a 2-pole biquad notch filter before playback.

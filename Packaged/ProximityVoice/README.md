# ProximityVoice (Native Subnautica 2 UWEVoiceChat Edition)

Native C++ & Lua UE4SS proximity voice and radio acoustics mod for **Subnautica 2**.
Hooks directly into Subnautica 2's built-in `/Script/UWEVoiceChat` (`EOSVoiceChat` + FMOD `prox_voice.bank`) subsystem — no external Discord Social SDK or host process required.

## Features
- **Native UWEVoiceChat Integration**: Hooks `UUWEVoiceChatWorldSubsystem::TickClients`, `FUWEVoiceChatFMODInputClient::WriteSamples`, `FUWEVoiceChatFMODInputClient::Update3DAttributes`, and `UUWEVoiceChatWorldSubsystem::OnLocalCaptureAudioRead`.
- **Environment Acoustics**:
  - **Underwater**: 2-stage low-pass filtering + depth-scaled muffled acoustics.
  - **In-Base / Habitat Interior**: Metallic bulkhead high-pass filter + Schroeder room reverb.
  - **Vehicle Cabin (Tadpole / Submersible)**: Compact cockpit acoustics (`PV_ENV_VEHICLE`), shared cabin boost for co-passengers, and hull occlusion when speaking to someone outside the vehicle.
  - **Cross-Medium & Wall Occlusion**: Air-water boundary damping and structural bulkhead occlusion.
- **Handheld, Vehicle & Base Radio**:
  - **Push-to-Talk (`B` key)** or **Proximity to `BP_Radio` Base Transceiver**.
  - **In-Band 2475 Hz CTCSS Pilot Carrier**: Automatically wakes remote receivers at long range over native EOS voice chat and strips the carrier via a 2-pole biquad notch filter before playback.
  - **Vehicle Radio Transceiver**: Extended range (`2500 m`) and cleaner FM passband (`250–3600 Hz`) when piloting a vehicle (`ABaseVehiclePawn` / `BP_Tadpole`).
  - **Authentic Radio FX**: Double-click kerchunk on key-down, squelch tail on key-up, soft-clip saturation, and distance-based static floor.

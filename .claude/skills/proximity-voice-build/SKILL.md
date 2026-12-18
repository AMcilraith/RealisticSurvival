---
name: proximity-voice-build
description: Cross-build the ProximityVoice native main.dll and the pv_voice_host.exe Discord voice host with MinGW, and run the host under Proton/Wine. Use when the user asks to build, rebuild, or run ProximityVoice, the voice host, or the DSP/mixer code.
---

# Build ProximityVoice

ProximityVoice has two Windows artifacts, both cross-built on Linux with MinGW:

- `main.dll` — the Lua-loaded native library in `ProximityVoice/native/`.
- `pv_voice_host.exe` — the out-of-process Discord voice host in `ProximityVoice/host/`.

Never run the Linux `pv_voice_host` binary for Discord. It is the wrong ELF and p2p-only.

## Steps: native `main.dll`

1. From the repo root:
   ```
   cmake -S ProximityVoice/native -B ProximityVoice/native/build-mingw -DCMAKE_TOOLCHAIN_FILE=ProximityVoice/native/cmake/mingw-w64-x86_64.cmake
   cmake --build ProximityVoice/native/build-mingw
   ```
2. Copy the resulting `main.dll` to `Packaged/ProximityVoice/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/dlls/`.
3. For DSP changes, also run the self-test source `ProximityVoice/native/src/dsp_selftest.cpp` (build dir `ProximityVoice/native/build-selftest/`).

## Steps: `pv_voice_host.exe`

1. Configure and build in `ProximityVoice/host/build-mingw` (its CMake cache was made with the same MinGW toolchain file as the native build).
2. Copy `pv_voice_host.exe` plus `discord_partner_sdk.dll` and `libwinpthread-1.dll` into `Packaged/ProximityVoice/host/`. Keep the SDK DLL beside the host, never under `Mods/ProximityVoice/dlls/`.
3. Rebuild and resync the host after any DSP or mixing change. Updating only the in-game stub does not change receive mixing when `voice_ipc = true`.

## Steps: run the host under Proton/Wine

1. `cd` to the folder containing `run-voice-host.sh` (the `ProximityVoiceHost/` install dir, or `Packaged/ProximityVoice/host/`).
2. Run `./run-voice-host.sh` (auto-finds the game `config.toml`), or pass the config path: `./run-voice-host.sh /path/to/config.toml`.
3. The script requires a 64-bit Wine/Proton. Override with `PV_WINE=/path/to/wine64`. To force re-auth, set `PV_FORCE_AUTH=1`.
4. Config must have `enable_discord = false`, `voice_ipc = true`, and `voice_ipc_addr = "127.0.0.1:27800"` for the game side.

## Notes

- Discord auth tokens are stored per user at `%LOCALAPPDATA%\ProximityVoice\discord_token_<appid>.cache`.
- The host exits about 20 seconds after the game disconnects.
- Do not sync ProximityVoice into the Sub2Pack deploy unless the user asks for it.

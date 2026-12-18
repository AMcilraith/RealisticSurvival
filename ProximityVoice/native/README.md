# ProximityVoice native (Discord Social SDK + DSP)

Windows x64 `main.dll` that powers Discord lobby voice with proximity / environment / radio PCM effects.
Lua (UE4SS) drives poses via the C API in `include/proximity_voice_api.h`.

## Layout

```
ProximityVoice/native/
  include/proximity_voice_api.h   # shared C API (must match Lua FFI)
  src/                            # config, mixer/DSP, Discord bridge, exports
  CMakeLists.txt
  README.md
```

Built artifact is copied to:

`Packaged/ProximityVoice/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/dlls/main.dll`

(On Linux stub builds the filename may be `libProximityVoice.so` — structure checks only. Ship Windows `dlls/main.dll` for the game.)


### UE4SS naming

UE4SS C++ mods expect `Mods/<Name>/dlls/main.dll` with `start_mod` / `uninstall_mod`.
ProximityVoice’s native library is **Lua-loaded** (`PV_*` via `bridge.lua`), not a CppUserMod.
You may see a UE4SS warning about missing lifecycle exports; Lua still loads `main.dll` explicitly.


## How to enable Discord voice end-to-end

For players who develop on Linux but run the game on Windows:

1. **Discord application** — https://discord.com/developers/applications → New Application → copy **Application ID**.
2. **OAuth2** — Redirects: `http://127.0.0.1/callback`. Enable **Public Client** for desktop SDK authorize/token flows used by this bridge (do not ship Public Client casually in a commercial product without a security review).
3. **Enable Social SDK** — App sidebar → Discord Social SDK → Getting Started → submit the form → **Downloads** → C++ Windows package.
4. **Scopes** — This bridge calls `Client::GetDefaultCommunicationScopes()` (`openid` + `sdk.social_layer`) so lobbies/voice work. Communication features are limited-access per Discord’s Social SDK docs; complete Social SDK enablement for your app.
5. **Build** — `export DISCORD_SOCIAL_SDK_ROOT=/path/to/discord_social_sdk`, then MinGW cross-compile or MSVC Release. Confirm CMake prints that the SDK was found. Copy `main.dll` + `discord_partner_sdk.dll` into the mod `dlls/` folder.
6. **config.toml** — Set `discord_application_id` and a shared `lobby_secret`. Install under UE4SS `Mods/ProximityVoice/`.
7. **In-game** — Launch; complete Discord authorize (overlay on Windows if available, otherwise browser). Everyone who shares the same `lobby_secret` joins the same lobby voice. Proximity DSP is automatic; radio = Left Alt (`LALT`).
8. **Identity** — Prefer matching Steam persona ↔ Discord display/username, or `[user_map]` in config. Native publishes `steam_name` in lobby member metadata for auto-map.

**Stub vs SDK:** Default package uses the stub DLL + `pv_voice_host` (no Discord Social SDK). See [Packaged/ProximityVoice/host/README.md](../../Packaged/ProximityVoice/host/README.md).

## Discord Social SDK (optional / Windows-native only)

In-process Discord Social SDK hard-crashes Subnautica 2 under Proton. Prefer the standalone host.

```bash
export DISCORD_SOCIAL_SDK_ROOT=/path/to/discord_social_sdk
```

Expected contents (names vary slightly by SDK revision):

- `$DISCORD_SOCIAL_SDK_ROOT/include/discordpp.h` (or `discord_partner_sdk.h`)
- Import/shared libraries under `lib/`, `lib/release`, `lib/x64`, etc. (`discord_partner_sdk`)

Also copy any required runtime DLLs (e.g. `discord_partner_sdk.dll`) next to `main.dll` in the mod `dlls/` folder.

### Enable real SDK vs stub

| Build | Define | Behavior |
|-------|--------|----------|
| Stub (default if SDK missing) | no `PV_HAS_DISCORD_SDK` | Init/Tick no-op voice; API + proximity/DSP code still compile |
| Full | `PV_HAS_DISCORD_SDK=1` (set automatically when SDK found) | Authorize → Connect → CreateOrJoinLobby → `StartCallWithAudioCallbacks` |

## Configure

Mod `config.toml` keys (simple `key = value` / TOML-ish; `#` comments OK):

```toml
discord_application_id = 0
lobby_secret = "change-me"

proximity_min = 500
proximity_max = 4000
underwater_max = 1800
interior_radius = 2500
cross_medium_attenuation = 0.25

radio_key = "R"
radio_noise_level = 0.08
underwater_lowpass_hz = 1000
interior_highpass_hz = 120
radio_bandpass_low_hz = 300
radio_bandpass_high_hz = 3000
surface_long_range_highshelf_hz = 6000
```

Aliases also accepted: `underwater_lpf_hz`, `interior_hpf_hz`, `radio_band_low_hz`, `radio_band_high_hz`, `surface_muffle_lpf_hz`, `wall_attenuation`, etc.

Pass the path to `PV_Init(config_path)` from Lua (typically the mod’s `config.toml`).

## Build (Windows MSVC, production)

```bat
set DISCORD_SOCIAL_SDK_ROOT=C:\path\to\discord_social_sdk
cmake -S ProximityVoice\native -B ProximityVoice\native\build -A x64
cmake --build ProximityVoice\native\build --config Release
```

Output: `ProximityVoice\native\build\bin\Release\main.dll` (copied into Packaged `dlls/main.dll`).

OAuth uses `Client::GetDefaultCommunicationScopes` (lobbies + voice). Complete the browser/device authorize prompt on first run.


## Build (Linux → Windows x64 DLL, MinGW-w64)

Cross-compile a shippable `main.dll` on Linux (no Windows host required).

### Toolchain

```bash
# Homebrew (Bazzite / Linux):
brew install cmake mingw-w64
# Ensure compilers are on PATH:
export PATH="$(brew --prefix)/bin:$PATH"
# Verify: x86_64-w64-mingw32-g++ --version
```

Reproducible CMake toolchain file (checked in):

`ProximityVoice/native/cmake/mingw-w64-x86_64.cmake`

### Stub build (no Discord Social SDK — default)

Still exports the full C API so UE4SS/Lua can `LoadLibrary` the DLL. Discord Init/Tick are no-ops (`PV_HAS_DISCORD_SDK` off). Proximity/DSP code is compiled in.

```bash
cd /path/to/RealisticSurvival
export PATH="$(brew --prefix)/bin:$PATH"

cmake -S ProximityVoice/native -B ProximityVoice/native/build-mingw \
  -DCMAKE_TOOLCHAIN_FILE=ProximityVoice/native/cmake/mingw-w64-x86_64.cmake \
  -DCMAKE_BUILD_TYPE=Release

cmake --build ProximityVoice/native/build-mingw -j"$(nproc)"
```

Outputs:

- `ProximityVoice/native/build-mingw/bin/main.dll`
- Copied automatically to  
  `Packaged/ProximityVoice/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/dlls/main.dll`

Verify PE32+ x86-64:

```bash
file ProximityVoice/native/build-mingw/bin/main.dll
# expect: PE32+ executable for MS Windows ... (DLL), x86-64
```

### Full Discord Social SDK build (when you have the Windows SDK zip)

1. Download the **Discord Social SDK for C++** (Windows) from the Discord developer portal (requires a Discord app + accepting Discord’s SDK terms — not redistributed in this repo).
2. Point CMake at the extracted root and rebuild:

```bash
export DISCORD_SOCIAL_SDK_ROOT=/path/to/discord_social_sdk
export PATH="$(brew --prefix)/bin:$PATH"

cmake -S ProximityVoice/native -B ProximityVoice/native/build-mingw \
  -DCMAKE_TOOLCHAIN_FILE=ProximityVoice/native/cmake/mingw-w64-x86_64.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DDISCORD_SOCIAL_SDK_ROOT="$DISCORD_SOCIAL_SDK_ROOT"

cmake --build ProximityVoice/native/build-mingw -j"$(nproc)"
```

MinGW needs an import library compatible with GNU ld (`.dll.a` or a MinGW-friendly `.a`). If the SDK only ships MSVC `.lib`:

- Prefer an SDK package that includes MinGW import libs, **or**
- Generate one from the runtime DLL, e.g.  
  `gendef discord_partner_sdk.dll && x86_64-w64-mingw32-dlltool -d discord_partner_sdk.def -l libdiscord_partner_sdk.dll.a -D discord_partner_sdk.dll`
- Place `discord_partner_sdk.dll` (exact name from your SDK zip) next to `main.dll` in the mod `dlls/` folder.

If headers are found but the link library is not, CMake warns and the link step may fail until you add the import lib under one of the searched `lib/` paths.

### Limitations (stub vs full)

| | Stub (this default cross-build) | Full SDK |
|--|--------------------------------|----------|
| `main.dll` loads in game | Yes | Yes |
| C API / Lua FFI | Full exports | Full exports |
| Discord lobby voice | No (no-op) | Yes |
| Runtime Discord DLLs required | No | Yes (copy beside mod DLL) |

## Build (Linux stub, structure validation)

No Discord SDK required:

```bash
cmake -S ProximityVoice/native -B ProximityVoice/native/build
cmake --build ProximityVoice/native/build
./ProximityVoice/native/build/pv_smoke_test
```

Or without CMake:

```bash
cd ProximityVoice/native
g++ -std=c++17 -fPIC -shared -DPV_BUILDING_DLL \
  -Iinclude -Isrc \
  src/api.cpp src/config.cpp src/discord_bridge.cpp src/dllmain.cpp \
  -o build/libProximityVoice.so
g++ -std=c++17 -Iinclude src/smoke_test.cpp -Lbuild -lProximityVoice -Wl,-rpath,'$ORIGIN' \
  -o build/pv_smoke_test
```

## C API (Lua)

| Export | Role |
|--------|------|
| `PV_Init(path)` | Load config, start Discord (or stub). **Returns 0 on success** |
| `PV_Tick()` | `RunCallbacks` + radio/identity metadata sync |
| `PV_SetLocalState(x,y,z,env,radio)` | Local pose / env / PTT |
| `PV_SetRemotePose(userId,...)` | Remote pose (env + radio from Lua) |
| `PV_ClearRemotePose(userId)` | Drop remote |
| `PV_SetRadio(ptt)` | Local radio PTT only |
| `PV_GetStatus(buf,len)` | Debug string |
| `PV_SetLocalSteamName(name)` | Publish Steam persona into lobby member metadata |
| `PV_GetLocalDiscordName(buf,len)` | Local Discord display/username after Ready |
| `PV_GetLobbyMembers(buf,len)` | Lines: `discord_user_id\\tdiscord_name\\tsteam_name\\n` |
| `PV_Shutdown()` | Tear down |

Env constants: `PV_ENV_SURFACE=0`, `PV_ENV_UNDERWATER=1`, `PV_ENV_INTERIOR=2`.

### DSP / mix behavior

Receive callback (in-place int16, `outShouldMuteData=false`):

1. If remote radio PTT (Lua pose **or** lobby member metadata `radio_ptt=1`): band-pass ~300–3000 Hz, light distortion, static bed, squelch; ignore distance.
2. Else proximity gain from distance + env rules (surface / underwater / interior / wall / cross-medium) with LPF/HPF as documented in the plan.
3. Beyond max range → gain 0 (silence).

Capture callback: if local radio PTT, apply radio TX coloration before Discord encodes.

Radio state is also published via `CreateOrJoinLobbyWithMetadata` member metadata key `radio_ptt`.

## Notes

- First production use needs a real `discord_application_id` and a shared `lobby_secret`.
- Identity mapping (game pawn → Discord user id) is Lua’s job; native keys remotes by `discord_user_id`.
- If SDK header/API names differ slightly from this tree, adjust `src/discord_bridge.cpp` to match your SDK revision (login + lobby + `StartCallWithAudioCallbacks` flow is stable per Discord docs).

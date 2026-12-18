# Why the Discord Unreal Plugin is not loaded into Subnautica 2

Discord ships `DiscordPartnerSDK` as a real **Unreal Engine plugin** (`.uplugin` + `ULocalPlayerSubsystem` + Blueprint wrappers in `DiscordUnreal.h`).

That cannot be dropped into a shipped UE game as a UE4SS/SDF mod:

- The game must compile the plugin module against **its exact** engine binaries.
- Plugin loading requires `IPluginManager`, module registration, and matching UE version (SN2 is closed-source UE5.6).
- UE4SS/BPModLoader load Lua / Blueprint assets — not native Unreal plugin modules.

## What we took from the Unreal plugin instead

| Unreal plugin | ProximityVoice mod |
|---------------|--------------------|
| `UDiscordLocalPlayerSubsystem::Connect(Token)` | Cached token / refresh → `UpdateToken` → `Connect` (no browser every launch) |
| Project Settings Application ID | `config.toml` `discord_application_id` |
| Ticker `Discord_RunCallbacks` | Lua `PV_Tick` → `RunCallbacks` |
| Blueprint proximity (game-owned audio) | Native PCM DSP in `StartCallWithAudioCallbacks` |

Source of inspiration: Discord Social SDK Unreal Plugin 1.9 (`DiscordLocalPlayerSubsystem.cpp`).

Do **not** commit the Unreal plugin zip or its multi-platform binaries into this repo (license + size). Keep using the standalone C++ SDK under `ProximityVoice/native/third_party/` (gitignored).

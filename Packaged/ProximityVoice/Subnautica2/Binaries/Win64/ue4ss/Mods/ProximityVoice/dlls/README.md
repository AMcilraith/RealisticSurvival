# Native DLL (`dlls/main.dll`)

| File | Description |
|------|-------------|
| `main.dll` | Native x64 UE4SS C++ mod + Lua `package.loadlib` bridge (`start_mod`, `uninstall_mod`, `PV_*`). Hooks `/Script/UWEVoiceChat` (`UUWEVoiceChatWorldSubsystem` & `FUWEVoiceChatFMODInputClient`) directly in-process. |

No external DLLs (`discord_partner_sdk.dll`) or external host processes (`pv_voice_host.exe`) are used.

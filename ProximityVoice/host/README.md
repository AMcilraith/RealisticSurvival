# ProximityVoice host

Default backend is **Discord Social SDK** (voice through Discord — **no open ports**).

Voice stays **out-of-process**: the game stub talks IPC only. Keep `discord_partner_sdk.dll`
next to this host — **not** under `Mods/ProximityVoice/dlls/`.

## Windows

```bat
pv_voice_host.exe --config C:\path\to\Mods\ProximityVoice\config.toml --backend discord
```

1. On first run the host opens your **default browser** (ShellExecute) for Discord login.
2. Approve the app; tokens are stored **per Windows/Wine user** under
   `%LOCALAPPDATA%\ProximityVoice\discord_token_<appid>.cache` (not in the shared mod folder).
3. Start Subnautica 2. Keep the host running — it exits ~20s after the game disconnects.
4. Later launches reuse the cached token (refresh) without a browser prompt.

If the browser does not open, copy the URL printed in the console (also written to
`discord_authorize.url` next to the exe / config) into any browser.

Force a fresh login: delete the LocalAppData cache, or on Linux `PV_FORCE_AUTH=1 ./run-voice-host.sh`.

## Proton / Linux

```bash
chmod +x run-voice-host.sh
./run-voice-host.sh
# or explicit:
./run-voice-host.sh /path/to/Mods/ProximityVoice/config.toml
```

Uses **64-bit Wine/Proton only** (avoids `wrong ELF class: ELFCLASS64`). Auto-detects
`ue4ss/Mods/ProximityVoice/config.toml` next to Steam/Modpack Subnautica 2 installs.
Override with `PV_CONFIG=...` or `PV_WINE=/path/to/wine64`.

Runs the Windows `pv_voice_host.exe` under Wine — **not** the Linux `pv_voice_host` stub.

## Config

```toml
enable_discord = false          # never inside the game under Proton
voice_ipc = true
voice_ipc_addr = "127.0.0.1:27800"
voice_backend = "discord"
discord_application_id = "…"
lobby_secret = "shared-with-friends"
discord_auth_mode = "browser"
discord_auto_authorize = true
```

## Files

| File | Purpose |
|------|---------|
| `pv_voice_host.exe` | Discord voice host (Windows native **or** Wine) |
| `discord_partner_sdk.dll` | Discord Social SDK runtime (host folder only) |
| `pv_capture_url.sh` | Linux: Wine → xdg-open URL capture |
| `pv_url_relay.exe` | Linux: optional Wine https handler helper |
| `run-voice-host.sh` | Proton/Linux launcher |
| `pv_voice_host` | Linux **p2p-only** binary (no Discord `.so`) |

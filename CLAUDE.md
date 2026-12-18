# RealisticSurvival

Subnautica 2 mod pack (Nexus mod 216). Repo contents:

- `Source/` — RealisticCraft content sources (`RealisticCraft_Items`, `RealisticCraft_Main`, `RealisticCraft_StringData`, `RealisticCraft_Test`). `Source/RealisticCraft_Main` holds the intended recipes.
- `SDF/` — Subnautica Data Framework, a UE4SS C++ mod (`main.dll`) that loads custom items, recipes, categories and scans from TOML at runtime. Builds with `SDF/build.sh`.
- `ProximityVoice/` — proximity voice chat. `native/` is the Lua-loaded `main.dll` (DSP and Discord bridge). `host/` is `pv_voice_host.exe`, an out-of-process Discord voice host run under Wine/Proton.
- `Packaged/` — built output that ships: `RealisticCraft/`, `ProximityVoice/`, and the `Subnautica2/Binaries/Win64/ue4ss/Mods/...` tree.
- `ManualEdit/`, `RSBackup/`, `RealisticCreatures/` — manual edits, backups, and the separate creatures mod (excluded from the deploy pack).
- `third_party/` — RE-UE4SS, UE4SSCPPTemplate, xwin (Windows SDK for cross-compiling).
- `Tools/` — intended home for the sync/pack scripts. It is empty in this checkout.
- `AGENTS.md` — learned user preferences and workspace facts. Read it before changing SDF, ProximityVoice, or deploy behavior.

## Build

- SDF, incremental (daily): `SDF/build.sh`. Uses `NINJA_JOBS` (default 4) and `XWIN_DIR` (default `third_party/xwin`).
- SDF, full bootstrap including UE4SS: `SDF/build.sh --bootstrap`. Only when UE4SS needs rebuilding. Do not rebuild UE4SS for SDF-only changes.
- ProximityVoice native `main.dll`, MinGW cross-build: `cmake -S ProximityVoice/native -B ProximityVoice/native/build-mingw -DCMAKE_TOOLCHAIN_FILE=ProximityVoice/native/cmake/mingw-w64-x86_64.cmake`, then `cmake --build ProximityVoice/native/build-mingw`. The output goes to `Packaged/.../Mods/ProximityVoice/dlls/main.dll`.
- ProximityVoice host, `pv_voice_host.exe`: built in `ProximityVoice/host/build-mingw` and copied to `Packaged/ProximityVoice/host/` together with `discord_partner_sdk.dll`.

## Test

- DSP self-test: `ProximityVoice/native/src/dsp_selftest.cpp` (`ProximityVoice/native/build-selftest/` exists).
- No test runner is configured for SDF or the Source packs.

## Package and deploy

- Deploy/sync scripts (`Tools/sync-modpack.sh`, `Tools/pack-source.sh`) are referenced in `AGENTS.md` but are not present in this checkout. Do not assume they exist.
- Deploy target for testing: `/var/mnt/games/Sub2Pack/` (isolated pack: `/var/mnt/games/Sub2Pack-RealisticSurvival/`). Do not sync ProximityVoice unless asked.
- Full deploy means copying SDF `main.dll` to Steam, Sub2Pack, and Sub2Pack-RealisticSurvival.

## Conventions

- Keep custom content working in multiplayer for host and clients. SDF applies on every peer.
- Do not ship packages that replace vanilla assets (`/Game/Data/CraftingRecipes`, string tables, deprecated ItemTypes). Use SDF `item_type_modify` for display names.
- Plus consumables must be new `[[item_type]]` entries cloned from templates, not `item_modify` of deprecated vanilla assets.
- TOML keys in SDF recipes and items must match cooked ItemType IDs.
- Keep Sulfur as an ingredient wherever a recipe already uses it.
- ProximityVoice Discord voice stays out-of-process. Never enable the Discord SDK inside the game prefix.
- The git working tree has many uncommitted changes (mostly under `Packaged/RealisticCraft/`). Do not revert or discard them unless asked.

# Realistic Survival for Subnautica 2

Source and release tooling for the **Realistic Survival** mod pack:
[nexusmods.com/subnautica2/mods/216](https://www.nexusmods.com/subnautica2/mods/216).
It was developed by TerryTie and addi-4th, and addi-4th maintains it now.

These mods target **Subnautica 2 on Unreal Engine 5.7**, the December 2026 update. The game
must be running **UE4SS v4** (RE-UE4SS experimental, `v4.0.0-29` or later). UE4SS 3.0.x cannot attach
to the 5.7 game.

## The mods

| Mod | What it does | Needs |
|---|---|---|
| **SDF Repack** | Subnautica Data Framework, a UE4SS C++ mod that loads custom items, recipes, categories and scans from TOML at runtime | UE4SS v4 |
| **RealisticCraft** | Full realistic recipe overhaul, with more varied ingredients, longer craft times and realistic item text | SDF |
| **RealisticCraft Lite** | RealisticCraft's categories and text with vanilla ingredients. Install it *instead of* RealisticCraft | SDF |
| **RealisticCraft Plus** | Extra consumables (Oxy-Candle and Mk II, Biogenic PFC Emulsion, Cherimoya Smoothie, Saline Rehydration Pack, Expedition Ration, Thermal Gel, Night-Dive Drops) and Processor recipes | SDF + RealisticCraft or Lite |
| **RealisticScans** | Longer scan times and more fragments per blueprint, covering all UE 5.7 content | SDF |
| **RealisticStorage** | Realistic inventory, hotbar and container sizes, plus container panels that scroll | UE4SS v4 |
| **ProximityVoice** | Proximity voice with underwater, base, vehicle-cabin and radio acoustics, built on the game's own voice chat | UE4SS v4 |

All the content is applied at runtime by SDF or UE4SS Lua, so the mods replace no vanilla game
files and work in multiplayer for the host and every client. Every player needs the same mods installed.

## Installing

1. Install [RE-UE4SS v4](https://github.com/UE4SS-RE/RE-UE4SS/releases) into
   `Subnautica2/Binaries/Win64/`.
2. Download the zips you want from the [Nexus page](https://www.nexusmods.com/subnautica2/mods/216?tab=files)
   or from [GitHub Releases](https://github.com/AMcilraith/RealisticSurvival/releases).
3. Extract each zip into the **game install folder**, the one that contains `Subnautica2/`. Each zip
   already has the `Subnautica2/Binaries/Win64/ue4ss/Mods/...` layout.

### Upgrading from 1.2 or earlier

The RealisticCraft 1.2 files came with `.pak` files that replaced vanilla data. They break on UE 5.7,
so delete them before you install the new version:

- `Subnautica2/Content/Paks/~mods/RealisticCraft/`
- `Subnautica2/Content/Paks/~mods/RealisticCraft_Plus/`

See [CHANGELOG.md](CHANGELOG.md) for everything that changed.

## Repository layout

```
Packaged/            Shipped mod trees, one folder per release zip (Subnautica2/... layout)
  SN2-DF/            SDF Repack (pinned main.dll is tracked here)
  RealisticCraft*/   RealisticCraft, Lite and Plus TOML content
  RealisticScans/    Scan TOML
  RealisticStorage/  UE4SS Lua mod
  ProximityVoice/    UE4SS C++/Lua mod (pinned main.dll is tracked here)
SDF/                 SDF Repack source (C++, CMake); libs/ are pinned submodules
ProximityVoice/      ProximityVoice source: ue4ss_mod/ (game DLL), native/ (DSP), host/ (legacy Discord host)
Source/              RealisticCraft design sources (recipe/item JSON, string data)
ManualEdit/Mappings/ .usmap mappings dumped from the game (5.6.1 and 5.7.4)
Tools/               package.py (release zips), rebuild-pak.ps1, deploy-sub2pack.ps1, Subnautica2.usmap
third_party/         RE-UE4SS-v4 submodule (pinned to 235d248e, v4.0.0-29)
release.json         Versions, zip names and Nexus file ids for every mod
CHANGELOG.md         Release notes; one "## <Mod> <version>" section per mod
```

## SDF Repack

`SDF/` is our repack of [LimoDerEchte/SDF](https://github.com/LimoDerEchte/SDF), the Subnautica Data
Framework. Our changes:

- UE 5.7 support, built against RE-UE4SS v4
- Lookup by path for assets that 5.7 cooks outside `/Game/Data`, and path registration for recipes
  and categories
- Fixes for crashes during map load and under Proton, for categories being moved off their vanilla packages, and for custom icons showing white
- The examples and TOML reference are in `SDF/examples/` and `SDF/docs/SDF-TOML-Reference.md`

It is licensed under the terms in `SDF/LICENSE` (bundled in the zip under `Mods/SDF/license/`).

## Building

Requirements: Windows, Visual Studio 2022 Build Tools (MSVC v143), CMake 3.22 or newer, Ninja, Rust 1.99.1, and
access to RE-UE4SS's `UEPseudo` submodule. That submodule needs a GitHub account
[linked to Epic Games](https://www.unrealengine.com/en-US/ue-on-github).

```powershell
git clone --recurse-submodules https://github.com/AMcilraith/RealisticSurvival.git
cd RealisticSurvival
# from a "x64 Native Tools" prompt:
cmake -S SDF -B build -G Ninja -DCMAKE_BUILD_TYPE=Game__Shipping__Win64 -DUE4SS_ROOT="$PWD/third_party/RE-UE4SS-v4"
cmake --build build --target SDF            # -> build/bin/main.dll, also copied into Packaged/SN2-DF
cmake -S ProximityVoice -B build-pv -G Ninja -DCMAKE_BUILD_TYPE=Game__Shipping__Win64 -DUE4SS_ROOT="$PWD/third_party/RE-UE4SS-v4"
cmake --build build-pv --target ProximityVoice   # -> Packaged/ProximityVoice/.../dlls/main.dll
```

Pass `CMAKE_BUILD_TYPE` explicitly, because MSVC with Ninja builds Debug otherwise. On Linux, `SDF/build.sh`
cross-compiles with clang-cl and xwin.

To package the release zips locally:

```powershell
python Tools/package.py --out dist
```

## CI and releases

[`.github/workflows/build-release.yml`](.github/workflows/build-release.yml) runs on every push and pull request:

1. **Build**: compiles SDF and ProximityVoice on `windows-2022` with pinned Rust, Ninja and UE4SS. This step
   runs only when the `UE4SS_DEPS_TOKEN` secret is set. Without it, CI ships the pinned DLLs in `Packaged/`.
   UE4SS and both DLLs are cached, encrypted with a key derived from that secret. Release tags can only
   read caches saved on `master`, so push there first to get a fast release.
2. **Validate and package**: parses every shipped TOML file, checks `release.json` against Nexus's rules, and builds all
   seven zips. They are uploaded as the `release-zips` artifact.
3. **On a `v*` tag**: creates a GitHub release with the zips and `CHANGELOG.md`, then uploads each zip
   whose version in `release.json` changed since the last published release to Nexus, as a new version of
   its existing file (the old version is archived). The changelog of those mods is posted as plain text,
   one line per entry, because Nexus renders no Markdown. Uploads run in the `nexus` environment, so you can require
   approval first.

Every third-party action is pinned to a commit SHA.

To cut a release:

1. Bump the versions in `release.json` and add matching `## <Mod> <version>` sections to `CHANGELOG.md`.
2. Commit, then `git tag v2.0 && git push origin v2.0`.

Repository secrets:

| Secret | Purpose |
|---|---|
| `NEXUSMODS_API_KEY` | Your [Nexus API key](https://www.nexusmods.com/settings/api-keys), used for uploads (preferably as a secret on the `nexus` environment) |
| `UE4SS_DEPS_TOKEN` | Optional. A GitHub token for an Epic-linked account, so CI can clone UEPseudo and compile the DLLs |

## License

See [LICENSE](LICENSE). SDF keeps its upstream license, and third-party libraries keep their own.

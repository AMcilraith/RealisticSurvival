# SDF (UE4SS-only)

The Subnautica Data Framework (SDF) adds Subnautica 2 content from TOML (and planned Lua/C++ APIs) at runtime.

This tree is reworked to use **UE4SS reflection stubs** under `src/sdk/` only. A Dumper-7 `CppSDK` is **not** required.

## Persistence & multiplayer

Custom data assets use the engine Transient package with **stable object names** so host and clients share identical soft paths:

`/Engine/Transient.DA_<Id>_ItemType` (recipes, categories, scans, databank, builder construct data follow the same naming)

SDF recreates those objects on **every peer** during `LoadMap` (no host-only gate) with `RF_MarkAsRootSet`. Recipe / builder / databank / scan registry hooks inject the same TOML content into game lists on all peers.

`SoftPathRemapper` rewrites inventory/world `ItemType` soft refs by **object name** after apply (and on follow-up ticks) so a client joining a host with older `/Game/...` or Transient soft paths still resolves the local asset and can interact with shared items/buildables.

Icons may live under a deterministically chosen `/Game` package for UI streaming; gameplay ItemTypes stay Transient for MP path parity.

**Requirement:** every peer must ship the same SDF TOML + cooked ExtraItems. Different mod lists ⇒ different worlds.

**Note:** SoftPathRemapper heals mismatched soft packages when the matching `DA_<Id>_ItemType` exists locally.

## Copyright notice

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with this program. If not, see https://www.gnu.org/licenses/.

## Project setup

1. Ensure workspace `third_party/RE-UE4SS` is present (same as ProximityVoice).
2. Ensure header deps exist under `libs/tomlplusplus` and `libs/UTF-N` (clone if missing).
3. Optional: copy `config.cmake.example` → `config.cmake` and set `SN2_LOCATION` to your game install. If omitted, the built `main.dll` is copied to `Packaged/SN2-DF/.../Mods/SDF/dlls/`.

### Build (Linux cross-compile)

UE4SS is compiled **once**. After that, SDF links the existing `UE4SS.lib` (do not `add_subdirectory` RE-UE4SS on every SDF change).

```bash
# One-time: compile UE4SS + SDF (slow, heavy)
SDF/build.sh --bootstrap

# Daily: SDF only, capped ninja jobs (default 4; override NINJA_JOBS)
SDF/build.sh
```

`XWIN_DIR` defaults to `third_party/xwin`. Set `SDF_BUILD_DIR` if you use a different CMake binary dir. Force a UE4SS rebuild with `--bootstrap`.

Raw CMake equivalent for incremental SDF:

```bash
export XWIN_DIR="$PWD/third_party/xwin"
cmake -S SDF -B SDF/build-ue4ss-new -G Ninja -DSDF_USE_PREBUILT_UE4SS=ON
cmake --build SDF/build-ue4ss-new --target SDF --parallel 4
```

On Windows (MSVC), configure from `SDF/` without the xwin toolchain; CMake still expects `../third_party/RE-UE4SS`.

## Architecture notes

- Game types live in `src/sdk/` (`CommonSDK.hpp` macros + `Fixed.hpp` / `Types.hpp` stubs).
- Property/function access goes through UE4SS `UObject::GetPropertyByName` / `ProcessEvent`, not a generated SDK.
- Output DLL name is `main.dll` for UE4SS `Mods/SDF/dlls/`.

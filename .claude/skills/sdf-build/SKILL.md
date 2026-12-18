---
name: sdf-build
description: Build the SDF (Subnautica Data Framework) UE4SS mod main.dll incrementally or with a full UE4SS bootstrap. Use when the user asks to build, compile, or rebuild SDF, or after changing SDF C++ sources or CMake files.
---

# Build SDF

SDF is the UE4SS mod at `SDF/` that produces `main.dll`. Build from the repo root on Linux with the MinGW/xwin cross toolchain.

## Steps

1. Confirm `third_party/xwin` is populated (it must contain `sdk/` or `crt/`). If not, the build script exits with an error.
2. Choose the build:
   - **Incremental (default, use this for SDF-only changes):** `SDF/build.sh`
   - **Bootstrap (only when UE4SS itself must be built, or the first time):** `SDF/build.sh --bootstrap`. This is slow and heavy. Do not use it just because SDF changed.
3. Optional settings:
   - `NINJA_JOBS=<n>` to change parallel jobs (default 4).
   - `SDF_BUILD_DIR=<dir>` to use a different build dir (default `SDF/build-ue4ss-new`).
4. Output: `main.dll` under the build dir. The config file `SDF/config.cmake.example` can be copied to `SDF/config.cmake` to set `SN2_LOCATION`; without it, the DLL is copied to `Packaged/SN2-DF/.../Mods/SDF/dlls/`.
5. If linking fails with missing SSE2 / `_mm_*` symbols, rebuild with tomlplusplus SIMD disabled.

## Notes

- Do not run the bootstrap build for SDF-only changes.
- Deploying `main.dll` to the game folders is a separate step and is not covered here. A full deploy also goes to Steam, Sub2Pack, and Sub2Pack-RealisticSurvival.

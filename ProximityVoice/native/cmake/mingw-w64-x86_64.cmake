# MinGW-w64 toolchain: Linux host → Windows x86_64 DLL
# Usage:
#   cmake -S ProximityVoice/native -B ProximityVoice/native/build-mingw \
#     -DCMAKE_TOOLCHAIN_FILE=ProximityVoice/native/cmake/mingw-w64-x86_64.cmake \
#     -DCMAKE_BUILD_TYPE=Release
#
# Requires x86_64-w64-mingw32-g++ on PATH (e.g. brew install mingw-w64).

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(MINGW_PREFIX "x86_64-w64-mingw32")

set(CMAKE_C_COMPILER   "${MINGW_PREFIX}-gcc")
set(CMAKE_CXX_COMPILER "${MINGW_PREFIX}-g++")
set(CMAKE_RC_COMPILER  "${MINGW_PREFIX}-windres")
set(CMAKE_AR           "${MINGW_PREFIX}-ar")
set(CMAKE_RANLIB       "${MINGW_PREFIX}-ranlib")
set(CMAKE_STRIP        "${MINGW_PREFIX}-strip")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Prefer .dll.a / .a from a Discord SDK Windows package when present.
set(CMAKE_FIND_LIBRARY_SUFFIXES ".dll.a" ".a" ".lib")

#!/usr/bin/env bash
# Incremental SDF compile. Does not rebuild UE4SS unless --bootstrap.
# Caps ninja jobs so the machine stays usable (override with NINJA_JOBS).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDF="${ROOT}/SDF"
BUILD="${SDF_BUILD_DIR:-${SDF}/build-ue4ss-new}"
JOBS="${NINJA_JOBS:-4}"
export XWIN_DIR="${XWIN_DIR:-${ROOT}/third_party/xwin}"
export CMAKE_BUILD_PARALLEL_LEVEL="${JOBS}"

BOOTSTRAP=0
if [[ "${1:-}" == "--bootstrap" ]]; then
    BOOTSTRAP=1
    shift
fi

if [[ ! -d "${XWIN_DIR}/sdk" && ! -d "${XWIN_DIR}/crt" ]]; then
    echo "XWIN_DIR does not look populated: ${XWIN_DIR}" >&2
    exit 1
fi

PREBUILT=ON
if [[ "${BOOTSTRAP}" -eq 1 ]]; then
    PREBUILT=OFF
fi

echo "SDF build dir: ${BUILD}"
echo "XWIN_DIR=${XWIN_DIR}  jobs=${JOBS}  prebuilt_ue4ss=${PREBUILT}"

cmake -S "${SDF}" -B "${BUILD}" -G Ninja \
    -DSDF_USE_PREBUILT_UE4SS="${PREBUILT}" \
    -DCMAKE_BUILD_TYPE=Game__Shipping__Win64

if [[ "${BOOTSTRAP}" -eq 1 ]]; then
    cmake --build "${BUILD}" --target UE4SS SDF --parallel "${JOBS}"
else
    cmake --build "${BUILD}" --target SDF --parallel "${JOBS}"
fi

echo "Built: ${BUILD}/bin/main.dll"

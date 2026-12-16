#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
BUILD_TYPE="${1:-Release}"
SYSROOT="${ARM_SYSROOT:-${PI_SYSROOT:-/opt/pi-sysroot}}"
BUILD_DIR="${BUILD_DIR:-build/aarch64}"
TOOLCHAIN_FILE="${TOOLCHAIN_FILE:-${SOURCE_DIR}/cmake/aarch64-toolchain.cmake}"
JACK_LIB_DEFAULT="${SYSROOT}/usr/lib/aarch64-linux-gnu/libjack.so.0"

if [[ ! -d "${SYSROOT}" ]]; then
    echo "Sysroot not found at ${SYSROOT}." >&2
    echo "Run scripts/sync-pi-sysroot.sh first, or set PI_SYSROOT." >&2
    exit 1
fi

CONFIGURE_ARGS=(
    -S "${SOURCE_DIR}"
    -B "${BUILD_DIR}"
    -G Ninja
    -DCMAKE_TOOLCHAIN_FILE="${TOOLCHAIN_FILE}"
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
    -DARM_SYSROOT="${SYSROOT}"
    -DPI_SYSROOT="${SYSROOT}"
    -DCMAKE_SYSROOT="${SYSROOT}"
    -DJUCE_ENABLE_MODULE_SOURCE_GROUPS=OFF
)

if [[ -e "${JACK_LIB_DEFAULT}" ]]; then
    CONFIGURE_ARGS+=("-DJACK_LIBRARY=${JACK_LIB_DEFAULT}")
fi

cmake "${CONFIGURE_ARGS[@]}"
cmake --build "${BUILD_DIR}" --parallel "${JOBS:-8}"

file "${BUILD_DIR}/bin/houston_meter_service"

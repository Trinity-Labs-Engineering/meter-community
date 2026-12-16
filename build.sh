#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="${SOURCE_DIR:-${SCRIPT_DIR}}"
BUILD_TYPE="${1:-Release}"
HOST_ARCH="$(uname -m)"
BUILD_ROOT="${BUILD_ROOT:-build}"
BUILD_DIR="${BUILD_DIR:-${BUILD_ROOT}/${HOST_ARCH}}"

CACHE_FILE="${BUILD_DIR}/CMakeCache.txt"
if [[ -f "${CACHE_FILE}" ]]; then
  CACHE_SOURCE="$(sed -n 's#^CMAKE_HOME_DIRECTORY:INTERNAL=##p' "${CACHE_FILE}" | head -n 1)"
  if [[ -n "${CACHE_SOURCE}" && "${CACHE_SOURCE}" != "${SOURCE_DIR}" ]]; then
    echo "Removing stale CMake cache from ${CACHE_SOURCE} in ${BUILD_DIR}." >&2
    rm -rf "${BUILD_DIR}"
  fi
fi

case "${HOST_ARCH}" in
  aarch64|arm64)
    ARCH_LABEL="aarch64"
    ;;
  x86_64|amd64)
    ARCH_LABEL="x86-64"
    ;;
  *)
    ARCH_LABEL="${HOST_ARCH}"
    ;;
esac

echo "Configuring native ${HOST_ARCH} build in ${BUILD_DIR}"

cmake -S "${SOURCE_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
cmake --build "${BUILD_DIR}" --parallel "${JOBS:-8}"

BIN_PATH="${BUILD_DIR}/bin/houston_meter_service"

if [[ ! -x "${BIN_PATH}" ]]; then
  echo "Build completed but ${BIN_PATH} was not produced." >&2
  exit 1
fi

BIN_FILE_INFO="$(file "${BIN_PATH}")"
echo "${BIN_FILE_INFO}"

if [[ "${BIN_FILE_INFO}" != *"${ARCH_LABEL}"* ]]; then
  echo "Architecture check failed: expected ${ARCH_LABEL} artifact for host ${HOST_ARCH}." >&2
  exit 1
fi

ln -sfn "${HOST_ARCH}" "${BUILD_ROOT}/current"
mkdir -p "${BUILD_ROOT}/bin"
ln -sfn "../${HOST_ARCH}/bin/houston_meter_service" "${BUILD_ROOT}/bin/houston_meter_service"
ln -sfn "../${HOST_ARCH}/bin/houston_meter_service" "${BUILD_ROOT}/bin/service"

echo "Built: ${SOURCE_DIR}/${BIN_PATH}"
echo "Stable symlink: ${SOURCE_DIR}/${BUILD_ROOT}/bin/houston_meter_service"

#!/usr/bin/env bash

set -euo pipefail

PI_HOST="${1:-artemis@raspberrypi.local}"
SYSROOT="${PI_SYSROOT:-/opt/pi-sysroot}"
CONTROL_PATH="/tmp/plugin-sysroot-sync-%r@%h:%p"
SSH_CMD=(
    ssh
    -o ControlMaster=auto
    -o ControlPersist=10m
    -o ControlPath="${CONTROL_PATH}"
)
RSYNC_RSH="${SSH_CMD[*]}"

echo "Syncing Raspberry Pi sysroot from ${PI_HOST} into ${SYSROOT}"

sudo mkdir -p "${SYSROOT}/etc"
trap 'ssh -O exit -o ControlPath="${CONTROL_PATH}" "${PI_HOST}" >/dev/null 2>&1 || true' EXIT

sudo rsync -e "${RSYNC_RSH}" -avz --rsync-path="sudo rsync" \
    "${PI_HOST}:/usr" "${SYSROOT}/"
sudo rsync -e "${RSYNC_RSH}" -avz --rsync-path="sudo rsync" \
    "${PI_HOST}:/lib" "${SYSROOT}/"
sudo rsync -e "${RSYNC_RSH}" -avz --rsync-path="sudo rsync" \
    "${PI_HOST}:/etc/ld.so.conf" "${SYSROOT}/etc/"
sudo rsync -e "${RSYNC_RSH}" -avz --rsync-path="sudo rsync" \
    "${PI_HOST}:/etc/ld.so.conf.d" "${SYSROOT}/etc/"

echo "Rewriting absolute symlinks inside ${SYSROOT}"
find "${SYSROOT}" -type l | while read -r link; do
    target="$(readlink "${link}")"
    if [[ "${target}" == /* ]]; then
        sudo ln -sfn "${SYSROOT}${target}" "${link}"
    fi
done

echo "Repairing absolute library paths in linker scripts for cross-linking"
sudo SYSROOT="${SYSROOT}" python3 - <<'PY'
import os
import re
from pathlib import Path

sysroot = Path(os.environ["SYSROOT"])

# Debian's libc linker scripts contain absolute paths into the target filesystem.
# Those paths make an otherwise correct --sysroot link pick up host libraries.
# Strip only the library-directory prefix, retaining the package-specific file
# name (for example libm-2.41.a) so this works across Debian glibc releases.
library_path = re.compile(r"/(?:usr/)?lib/(?:aarch64-linux-gnu/)?([^\s()]+)")
for path in (
    sysroot / 'usr/lib/aarch64-linux-gnu/libc.so',
    sysroot / 'usr/lib/aarch64-linux-gnu/libm.so',
    sysroot / 'usr/lib/aarch64-linux-gnu/libm.a',
):
    if not path.exists():
        continue
    data = path.read_bytes()
    if b'\0' in data:
        continue
    content = data.decode('utf-8')
    rewritten = library_path.sub(r'\1', content)
    if rewritten != content:
        path.write_text(rewritten)
        print(f"patched {path}")
PY

libc="${SYSROOT}/lib/aarch64-linux-gnu/libc.so.6"
if [[ ! -e "${libc}" ]]; then
    libc="${SYSROOT}/usr/lib/aarch64-linux-gnu/libc.so.6"
fi
if [[ ! -e "${libc}" ]]; then
    echo "Synced sysroot has no ARM64 libc.so.6; check ${PI_HOST} and the sync." >&2
    exit 1
fi

if ! readelf -h "${libc}" | grep -q 'Machine:.*AArch64'; then
    echo "Synced libc is not an AArch64 binary: ${libc}" >&2
    exit 1
fi

glibc_version="$(readelf --version-info "${libc}" | grep -oE 'GLIBC_[0-9]+(\.[0-9]+)+' | sed 's/GLIBC_//' | sort -V | tail -n1)"
echo "Sysroot is ready; target glibc version is ${glibc_version:-unknown}."

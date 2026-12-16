#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd -- "${SCRIPT_DIR}/../../.." && pwd)"
JUCE_DIR="${JUCE_DIR:-${PROJECT_ROOT}/juce}"
HTTPLIB_DIR="${HTTPLIB_DIR:-${PROJECT_ROOT}/cpp-httplib}"

die() { echo "init.sh: $*" >&2; exit 1; }
has() { command -v "$1" >/dev/null 2>&1; }

install_git_checkout() {
    local url="$1"
    local destination="$2"

    if [[ -f "${destination}/CMakeLists.txt" || -f "${destination}/httplib.h" ]]; then
        echo "Already present: ${destination}"
        return
    fi
    if [[ -e "${destination}" ]]; then
        die "Refusing to replace non-empty path: ${destination}"
    fi

    echo "Cloning ${url} -> ${destination}"
    git clone --depth 1 "${url}" "${destination}"
}

OS="$(uname -s)"
case "${OS}" in
    Darwin)
        has brew || die "Homebrew is required on macOS: https://brew.sh"
        xcode-select -p >/dev/null 2>&1 || die "Install Xcode Command Line Tools with: xcode-select --install"
        brew install cmake ninja pkg-config jack2
        ;;
    Linux)
        if [[ -r /etc/arch-release ]]; then
            command -v pacman >/dev/null 2>&1 || die "pacman was not found"
            sudo pacman -S --needed base-devel cmake ninja git pkgconf jack2
            if pacman -Si guitarix >/dev/null 2>&1; then
                sudo pacman -S --needed guitarix
            else
                echo "Guitarix is not available in the configured Arch repositories; install it separately if needed."
            fi
        elif [[ -r /etc/debian_version ]]; then
            command -v apt-get >/dev/null 2>&1 || die "apt-get was not found"
            sudo apt-get update
            sudo apt-get install -y build-essential cmake ninja-build git pkg-config libjack-jackd2-dev
            if apt-cache show guitarix >/dev/null 2>&1; then
                sudo apt-get install -y guitarix
            else
                echo "Guitarix is not available in the enabled Debian repositories; install it separately if needed."
            fi
        else
            die "Unsupported Linux distribution. Supported distributions: Arch and Debian/Ubuntu."
        fi
        ;;
    *)
        die "Unsupported operating system: ${OS}"
        ;;
esac

has git || die "git is still unavailable after dependency installation"
mkdir -p "${PROJECT_ROOT}"
install_git_checkout https://github.com/juce-framework/JUCE.git "${JUCE_DIR}"
install_git_checkout https://github.com/yhirose/cpp-httplib.git "${HTTPLIB_DIR}"

echo
echo "Dependencies are ready. Build with:"
echo "  cd ${SCRIPT_DIR}"
echo "  ./build.sh"

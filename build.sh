#!/usr/bin/env bash
# build.sh — configure + build picomix from the command line.
#
# Captures the toolchain/SDK layout that is known to build cleanly:
#   - Pico SDK 2.2.0           (RP2350)        -> $HOME/pico/pico-sdk
#   - pico-extras (master)     (pico_audio_i2s)-> $HOME/pico/pico-extras
#   - Arm GNU Toolchain 14.2   (arm-none-eabi) -> $HOME/pico/arm-gnu-toolchain-*
#   - cmake + ninja            via Homebrew    -> /opt/homebrew/bin
#
# Override any of the paths via the environment before invoking. Pass "clean"
# to wipe the build dir first (needed after changing the toolchain).
set -euo pipefail

PICO_SDK_PATH="${PICO_SDK_PATH:-$HOME/pico/pico-sdk}"
PICO_EXTRAS_PATH="${PICO_EXTRAS_PATH:-$HOME/pico/pico-extras}"
TOOLCHAIN_BIN="$(ls -d "$HOME"/pico/arm-gnu-toolchain-*/bin 2>/dev/null | head -1 || true)"

export PICO_SDK_PATH PICO_EXTRAS_PATH
export PATH="${TOOLCHAIN_BIN:+$TOOLCHAIN_BIN:}/opt/homebrew/bin:$PATH"
[ -n "$TOOLCHAIN_BIN" ] && export PICO_TOOLCHAIN_PATH="$(dirname "$TOOLCHAIN_BIN")"

cd "$(dirname "$0")"
[ "${1:-}" = "clean" ] && rm -rf build

cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release .
cmake --build build
echo "==> build/picomix.uf2"
ls -la build/picomix.uf2

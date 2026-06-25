#!/usr/bin/env bash
# flash.sh — program picomix to the Pico 2 W over SWD (Raspberry Pi Debug Probe).
#
# Usage: scripts/flash.sh [path/to/firmware.elf]   (default: build/picomix.elf)
#
# Programs flash, verifies, resets, and exits. For flashing + live RTT logs in
# one step, use scripts/rtt.sh flash instead.
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck source=scripts/openocd-common.sh
source scripts/openocd-common.sh

ELF="${1:-build/picomix.elf}"
[ -f "$ELF" ] || { echo "error: $ELF not found — build first (./build.sh)" >&2; exit 1; }

echo "Flashing $ELF via $OPENOCD ..."
ocd -c "program \"$ELF\" verify reset exit"
echo "Done."

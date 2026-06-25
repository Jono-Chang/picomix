#!/usr/bin/env bash
# rtt.sh — stream picomix's RTT log over SWD (Raspberry Pi Debug Probe).
#
# Usage:
#   scripts/rtt.sh           attach to already-running firmware and stream RTT
#   scripts/rtt.sh flash     program build/picomix.elf first, then stream RTT
#
# Logging is RTT-only (USB serial/UART are disabled in CMakeLists.txt), so this
# is how you watch the 1 Hz health line:
#   usb_fifo=<frames> bt_ring=<frames> (target=512)
#
# Starts an OpenOCD RTT server on $RTT_PORT (default 9090) and pipes it to your
# terminal. Ctrl-C stops both the stream and OpenOCD.
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck source=scripts/openocd-common.sh
source scripts/openocd-common.sh

ELF="${ELF:-build/picomix.elf}"
RTT_PORT="${RTT_PORT:-9090}"
# RP2350: RAM at 0x20000000, 512 KB. OpenOCD scans this range for the SEGGER RTT
# control block the SDK's pico_stdio_rtt creates.
RTT_RAM_ADDR="${RTT_RAM_ADDR:-0x20000000}"
RTT_RAM_SIZE="${RTT_RAM_SIZE:-0x80000}"
RTT_ID="SEGGER RTT"

MODE="${1:-attach}"
ocd_args=(-c "init")
if [ "$MODE" = "flash" ]; then
    [ -f "$ELF" ] || { echo "error: $ELF not found — build first (./build.sh)" >&2; exit 1; }
    echo "Flashing $ELF, then streaming RTT ..."
    ocd_args+=(-c "program \"$ELF\" verify")
    ocd_args+=(-c "rtt setup $RTT_RAM_ADDR $RTT_RAM_SIZE \"$RTT_ID\"")
    ocd_args+=(-c "reset run")
    ocd_args+=(-c "sleep 300")   # let the firmware boot + init RTT before the search
else
    echo "Attaching to running firmware, streaming RTT ..."
    ocd_args+=(-c "rtt setup $RTT_RAM_ADDR $RTT_RAM_SIZE \"$RTT_ID\"")
fi
ocd_args+=(-c "rtt start")
ocd_args+=(-c "rtt server start $RTT_PORT 0")

OCD_LOG="$(mktemp -t picomix-openocd.XXXXXX)"
cleanup() {
    [ -n "${OCD_PID:-}" ] && kill "$OCD_PID" 2>/dev/null || true
    rm -f "$OCD_LOG"
}
trap cleanup EXIT INT TERM

# Launch OpenOCD (holds the probe + serves RTT) in the background.
ocd "${ocd_args[@]}" >"$OCD_LOG" 2>&1 &
OCD_PID=$!

# Wait for the RTT TCP server to come up (or OpenOCD to die). We grep the
# OpenOCD log rather than probe the port — a throwaway connection to the RTT
# port disturbs the channel and can swallow the first read.
ready=0
for _ in $(seq 1 60); do
    if ! kill -0 "$OCD_PID" 2>/dev/null; then
        echo "error: OpenOCD exited early:" >&2; cat "$OCD_LOG" >&2; exit 1
    fi
    if grep -q "Listening on port $RTT_PORT for rtt" "$OCD_LOG" 2>/dev/null; then
        ready=1; break
    fi
    sleep 0.2
done
if [ "$ready" != 1 ]; then
    echo "error: RTT server did not start. OpenOCD log:" >&2; cat "$OCD_LOG" >&2; exit 1
fi
if ! grep -q "Control block found" "$OCD_LOG" 2>/dev/null; then
    echo "warn: RTT control block not found yet — if nothing streams, the firmware" >&2
    echo "      may not have booted into RTT. Try: scripts/rtt.sh flash" >&2
fi

echo "---- RTT (channel 0) on localhost:$RTT_PORT — Ctrl-C to quit ----"
# Stream the log. Draining continuously keeps the firmware's RTT up-buffer from
# filling (it's SKIP-mode: once full with no reader, new lines are dropped).
# `nc -d` (detach from stdin) is REQUIRED: otherwise macOS nc closes the
# connection the instant stdin hits EOF (e.g. when piped or backgrounded),
# yielding an empty stream. nc exits when the server closes; we then clean up.
NC_OPT="-d"
nc $NC_OPT localhost "$RTT_PORT" 2>/dev/null || nc localhost "$RTT_PORT"

# openocd-common.sh — shared OpenOCD locator for the flash/RTT helper scripts.
#
# Sourced, not executed. Resolves an RP2350-capable OpenOCD and its scripts dir,
# then exposes:
#   OPENOCD       - path to the openocd binary
#   OCD_SCRIPTS   - the scripts/ dir (interface/*.cfg, target/*.cfg)
#   ocd ...       - run openocd with -s $OCD_SCRIPTS and the probe+target cfgs
#
# Override OPENOCD / OCD_SCRIPTS in the environment to use a different build.
# Distro/Homebrew OpenOCD is usually too old for RP2350 — the Raspberry Pi
# VS Code extension installs a good one under ~/.pico-sdk/openocd/<ver>/.

# Pick the newest ~/.pico-sdk/openocd/* unless already set.
if [ -z "${OPENOCD:-}" ]; then
    _ocd_dir="$(ls -d "$HOME"/.pico-sdk/openocd/*/ 2>/dev/null | sort -V | tail -1)"
    if [ -n "$_ocd_dir" ]; then
        OPENOCD="${_ocd_dir}openocd"
        OCD_SCRIPTS="${_ocd_dir}scripts"
    elif command -v openocd >/dev/null 2>&1; then
        OPENOCD="$(command -v openocd)"
        OCD_SCRIPTS="${OCD_SCRIPTS:-}"  # rely on openocd's built-in search path
    fi
fi

if [ -z "${OPENOCD:-}" ] || [ ! -x "${OPENOCD}" ]; then
    echo "error: no OpenOCD found. Install the Raspberry Pi Pico VS Code" >&2
    echo "       extension (downloads one to ~/.pico-sdk/openocd/), or set" >&2
    echo "       OPENOCD=/path/to/openocd (must support RP2350)." >&2
    return 1 2>/dev/null || exit 1
fi

# Probe + target. Raspberry Pi Debug Probe enumerates as CMSIS-DAP (SWD).
ADAPTER_SPEED="${ADAPTER_SPEED:-5000}"
PROBE_CFG="${PROBE_CFG:-interface/cmsis-dap.cfg}"
TARGET_CFG="${TARGET_CFG:-target/rp2350.cfg}"

ocd() {
    "$OPENOCD" ${OCD_SCRIPTS:+-s "$OCD_SCRIPTS"} \
        -f "$PROBE_CFG" \
        -c "adapter speed $ADAPTER_SPEED" \
        -f "$TARGET_CFG" \
        "$@"
}

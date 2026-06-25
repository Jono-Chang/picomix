# picomix

A Raspberry Pi **Pico 2 W (RP2350)** that is a USB sound card **and** a Bluetooth
speaker **at the same time**, and mixes the two together live.

Plug it into a computer over USB and it enumerates as a stereo USB Audio Class
2.0 speaker. Pair a phone to it over Classic Bluetooth and it shows up as an
A2DP sink. Whatever the computer plays and whatever the phone plays are **summed
in real time** (not source-switched) and sent out the 3.5 mm jack on a Pimoroni
Pico Audio Pack. Two unrelated sources, one set of speakers, no extra hardware.

That's the trick: most "USB DAC" or "Bluetooth receiver" projects do one or the
other. picomix runs **both sink stacks concurrently on the two RP2350 cores** and
mixes their output.

## Hardware

- **Pico 2 W with headers** (RP2350 + CYW43439 radio for Bluetooth Classic).
  Uses the keyed 3-pin JST-SH debug connector for SWD + RTT.
- **Pimoroni Pico Audio Pack (PIM544)** — PCM5100A I2S DAC, line-out + headphone.
  I2S pins: **GP9 = DATA, GP10 = BCLK, GP11 = LRCLK** (clock base 10). The DAC is
  an I2S *slave*; the Pico generates the clocks.
- **Raspberry Pi Debug Probe** for flashing over SWD and reading RTT logs.

## Architecture — dual core

```
Core 0 (output clock domain; DAC = master clock):
    USB host ──UAC2 speaker──► [USB in] ──stream A──►┐
                                                     ├─► [mixer] ─► [I2S DAC] ─► jack
    g_bt_ring ─────────────────────resampled B──────►┘
Core 1 (Bluetooth + resampling):
    phone ──A2DP──► [BTstack sink] ─► [SBC decode] ─► [resampler] ─► g_bt_ring
```

Core 0 owns the output/clock domain. Core 1 owns the radio. The only thing that
crosses cores is `g_bt_ring` (a lock-free SPSC ring of stereo frames).

## Clocking model (the crux)

Three clocks have to coexist: the DAC, the USB host, and the phone's Bluetooth
clock. picomix makes the **DAC the master timebase** and reconciles the other two
to it:

- **DAC** — the RP2350 generates BCLK/LRCLK. This is the truth; everything else
  bends to it.
- **USB** — reconciled via the **UAC asynchronous feedback endpoint**. The device
  publishes a feedback value telling the host the DAC's true rate, so the host
  paces its isochronous sends. Sample rates match (48 kHz ↔ 48 kHz), so this loop
  only trims ppm drift. *(TinyUSB feedback is finicky on RP2040/RP2350 — it lives
  in one clearly-marked function, `usb_audio_update_feedback`, for hand-tuning.)*
- **Bluetooth** — arrives at 44.1 kHz and is **resampled to 48 kHz on Core 1**.
  There is **no explicit cross-core clock message**. Instead, the **fill level of
  `g_bt_ring` IS the feedback signal**: if Core 0 drains faster than Core 1 fills,
  the ring empties → the resampler speeds up; if it fills, the resampler slows
  down. See `resampler_track_fill()`.

Sample rates: **DAC = 48000 (master)**, **USB host = 48000**, **BT/SBC = 44100**.

### Latency priority

The **USB path is kept tight**; **Bluetooth is allowed to lag**. That's
deliberate and fine: A2DP end-to-end latency (~100–250 ms) is dominated by the
*phone's* transmit buffering and can't be reduced from the sink side. Since we
mix *unrelated* sources rather than sample-synced ones, the BT lag doesn't matter
— we just keep its ring near half-full and let it drift.

## Repository layout

```
CMakeLists.txt          build (PICO_BOARD=pico2_w, SDK 2.x+, RTT logging)
pico_sdk_import.cmake    copied verbatim from the SDK (see note below)
src/audio_config.h       rates, sizes, pins, frame_t, sample_t            [complete]
src/ring_buffer.h        lock-free SPSC stereo ring                       [complete]
src/mixer.h              saturating two-stream stereo mix                 [complete]
src/resampler.{h,c}      linear-interp async SRC + fill control loop      [complete]
src/i2s_dac.{h,c}        I2S master via pico_audio_i2s (pico-extras)      [done*]
src/usb_audio.{h,c}      UAC2 speaker + async feedback                    [done†]
src/usb_descriptors.c    UAC2 descriptors                                 [done†]
src/tusb_config.h        TinyUSB device-mode UAC2 config                  [config]
src/bt_audio.{h,c}       A2DP sink + SBC decode on Core 1                 [done†]
src/btstack_config.h     BTstack features + HCI buffers                   [config]
src/main.c               Core 0 loop, mixer callback, Core 1 launch       [complete]
```

> **`pico_sdk_import.cmake` is copied from the SDK, not invented.** This repo
> ships the real one (`cp "$PICO_SDK_PATH/external/pico_sdk_import.cmake" .`).

## Building

**This builds clean** against the toolchain below — it has been compiled
end-to-end to a `picomix.uf2` (not yet flashed/verified on hardware):

| Component | Version used |
|---|---|
| Pico SDK | 2.2.0 (RP2350) |
| pico-extras | master (`pico_audio_i2s`) |
| TinyUSB (vendored in SDK) | 0.18.0 |
| BTstack + cyw43-driver (vendored) | as shipped with SDK 2.2.0 |
| Arm GNU Toolchain | 14.2.rel1 (`arm-none-eabi`, darwin-arm64) |
| CMake / Ninja | via Homebrew |

> ⚠️ Homebrew's `arm-none-eabi-gcc` formula ships **without newlib/specs** and
> fails with `cannot read spec file 'nosys.specs'`. Use the official **Arm GNU
> Toolchain** bundle instead (it includes newlib). The Raspberry Pi VS Code
> extension's bundled toolchain works too.

```sh
# one-time: SDK + extras + submodules
git clone https://github.com/raspberrypi/pico-sdk ~/pico/pico-sdk
git -C ~/pico/pico-sdk submodule update --init     # TinyUSB, BTstack, cyw43, ...
git clone https://github.com/raspberrypi/pico-extras ~/pico/pico-extras
# + install the Arm GNU Toolchain, cmake, ninja

./build.sh            # configure + build -> build/picomix.uf2
./build.sh clean      # wipe build dir first (needed after a toolchain change)
# flash build/picomix.uf2 via the Debug Probe / OpenOCD (BOOTSEL also works)
```

`build.sh` pins the paths above; override via env vars. Equivalent manual steps:

```sh
export PICO_SDK_PATH=~/pico/pico-sdk PICO_EXTRAS_PATH=~/pico/pico-extras
export PICO_TOOLCHAIN_PATH=~/pico/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release . && cmake --build build
```

Logging is **RTT only** (USB serial and UART stdio are disabled in CMake so they
can't clash with the UAC interface). Helper scripts in `scripts/` wrap OpenOCD
(auto-detected from the Pi extension's `~/.pico-sdk/openocd/`, which is recent
enough for RP2350 — distro/Homebrew OpenOCD usually isn't):

```sh
scripts/flash.sh             # program + verify + reset, then exit
scripts/rtt.sh flash         # flash, then live-stream the RTT log from boot
scripts/rtt.sh               # attach to already-running firmware and stream RTT
```

`rtt.sh` runs an OpenOCD RTT server on port 9090 and pipes it to your terminal
(Ctrl-C stops both). Two gotchas it handles for you, learned on real hardware:

- **`nc -d` is required.** macOS `nc` closes the connection the moment stdin
  hits EOF, so a plain `nc localhost 9090` in a pipe/script streams nothing.
- **Stream from boot** (`rtt.sh flash`). The firmware's RTT up-buffer is
  SKIP-mode: attach late and it may already be full with no reader, so new lines
  get dropped until something drains it.

If live streaming stays empty, your **Debug Probe firmware may be old** (OpenOCD
warns `Old Raspberry Pi Debugprobe firmware detected`); update it from
<https://github.com/raspberrypi/debugprobe/releases>. (It worked here on 1.0.1,
but newer firmware is faster.)

Once running you'll see a 1 Hz health line:

```
usb_fifo=<frames> bt_ring=<frames> (target=512)
```

`bt_ring` should hover near `target` (512); `usb_fifo` should hold roughly
steady. Watching these confirms each clock-recovery loop is stable.

## What's done vs. what's stubbed

**Complete & correct:** `audio_config.h`, `ring_buffer.h`, `mixer.h`,
`resampler.{h,c}`, `main.c` (mixer callback + dual-core launch + health log),
the CMake/TinyUSB/BTstack config scaffolding.

**`i2s_dac.c` — implemented (`*` requires pico-extras):** built on
`pico_audio_i2s`, which ships the tested standard-I2S PIO program + clock math
(the PCM5100A needs true I2S timing, not left-justified). Set `PICO_EXTRAS_PATH`
so the build finds it. The mixer is filled by `i2s_dac_task()`, pumped from the
Core 0 loop and paced by the I2S clock (buffers free up only as the DAC drains
them). Without pico-extras the build still links, but `i2s_dac_init()` fails
loudly — the raw PIO+DMA alternative is outlined in the file but intentionally
left unimplemented rather than shipping an unverified PIO program.

**`usb_audio.c` / `usb_descriptors.c` — implemented (`†` verify against your
TinyUSB):** modeled on the TinyUSB `uac2_speaker` example — full device + config
descriptors (clock source, input/feature/output terminals, async OUT EP +
feedback IN EP), the RX→FIFO copy, `tud_audio_feedback_params_cb` (fixed at the
DAC rate; fine ppm trim is the TODO in `usb_audio_update_feedback`), alt-setting
FIFO reset, and the clock + feature-unit control handlers. Single audio function
— no CDC/HID (that composite is the flaky combo, which is why logs go over RTT).
`CFG_TUSB_MCU = OPT_MCU_RP2040` is correct for RP2350. **Before trusting it, diff
the descriptors and verify every audio callback signature against the
`uac2_speaker` example in your vendored TinyUSB** — the macro arg lists,
`audio_control_request_t`, and the callback signatures drift between versions.

**`bt_audio.c` — implemented (`†` verify against your BTstack):** Core 1 brings
up `cyw43_arch_init` → `l2cap_init` → `sdp_init` → `a2dp_sink_init` + an SBC
stream endpoint (44.1 kHz stereo) → SDP records (A2DP sink, AVRCP controller,
device ID) → `hci_power_control(ON)` → `btstack_run_loop_execute()`. Incoming
media packets are header-stripped and SBC-decoded; the decoder's PCM callback
runs `resampler_track_fill(ring_count)` then resamples into `g_bt_ring`. The
resampler auto-reconfigures if the stream rate isn't 44.1 kHz. All cyw43/BTstack
calls stay on Core 1; only `g_bt_ring` crosses cores. **Verify the SBC-decoder
API** — recent BTstack uses the bluedroid *instance* form (used here); older
trees use `btstack_sbc_decoder_init()` + `_process_data()` (noted inline). AVRCP
SDP is registered but the transport-control event handler is left as a TODO.

All four stubs are now implemented **and the project compiles clean** against
Pico SDK 2.2.0 (TinyUSB 0.18.0, BTstack + cyw43 as vendored) with pico-extras —
the `*`/`†` version reconciliation has been done for that toolchain. The
descriptor convenience macro for this TinyUSB version lives in
`src/usb_descriptors.h` (copied from the `uac2_speaker_fb` example); the BTstack
SBC decoder uses the bluedroid-instance API. If you bump the SDK, re-check those.
**Bring-up step 1 is verified on real hardware** (Pico 2 W + Debug Probe): the
firmware flashes, boots, brings up the I2S master at 48 kHz, and streams the RTT
health log — core 1 also reports the A2DP sink up and discoverable. Remaining
work is the audio bring-up steps 2–4 (USB stream, BT stream, mix) with the
Audio Pack + sources connected.

## Bring-up order

1. **Silence end to end.** ✅ *Verified on hardware.* `scripts/rtt.sh flash`,
   then watch for `i2s_dac_init: I2S master up @ 48000 Hz` and the 1 Hz health
   line. With both inputs idle the DAC clocks and the jack should be silent (not
   noise).
2. **USB only.** Bring up `usb_audio.c` + descriptors; play from the computer.
3. **Bluetooth only.** Bring up `bt_audio.c`; play from the phone. Watch
   `bt_ring` settle near `target`.
4. **Mix both.** Play from both at once; confirm `usb_fifo`/`bt_ring` stay stable
   in the RTT log before trusting the mix.

## Notes

- Prefer the official Raspberry Pi VS Code extension / `raspberrypi/openocd` for
  RP2350; distro OpenOCD may be too old.
- The interpolation kernel in `resampler.c` is linear for now and can be upgraded
  to a polyphase FIR **without touching the control loop**.

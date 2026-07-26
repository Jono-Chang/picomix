# picomix

**A Raspberry Pi Pico 2 W that is a USB sound card and a Bluetooth speaker at the
same time — and mixes both live to a 3.5 mm jack.**

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Build](https://github.com/Jono-Chang/picomix/actions/workflows/build.yml/badge.svg)](https://github.com/Jono-Chang/picomix/actions/workflows/build.yml)
[![Board: Pico 2 W](https://img.shields.io/badge/board-Pico%202%20W%20(RP2350)-c51a4a.svg)](https://www.raspberrypi.com/products/raspberry-pi-pico-2/)

Plug picomix into a computer or console over USB and it enumerates as a stereo **USB Audio
Class 2.0** speaker. Pair a phone over **Classic Bluetooth** and it shows up as
an **A2DP** sink. Whatever the computer plays *and* whatever the phone plays are
**summed in real time** (not source-switched) and sent out the jack on a Pimoroni
Pico Audio Pack.

```mermaid
flowchart LR
    PC["💻 Computer / console<br/><i>selects “picomix” as its speaker</i>"]
    PHONE["📱 Phone<br/><i>pairs with “picomix”</i>"]

    BOX["<b>picomix</b><br/>Pico 2 W + Pico Audio Pack<br/><i>sums both sources live</i>"]
    HP["🎧 Wired headphones<br/>or powered speakers"]

    PC -->|"USB cable<br/>(audio + power)"| BOX
    PHONE -.->|"Bluetooth (A2DP)"| BOX
    BOX -->|"3.5 mm jack"| HP
```

That's the genuinely novel part: most "USB DAC" or "Bluetooth receiver" projects
do one or the other. picomix runs **both sink stacks concurrently on the two
RP2350 cores** and mixes their output on a single $7 chip, no extra hardware.

<img width="3400" height="1912" alt="image" src="https://github.com/user-attachments/assets/1982a687-2dd4-4d39-b411-b385c089744c" />

## Features

- 🎚️ **Live mix of two independent sources** — USB host + A2DP phone, summed with
  saturation (not a source switch).
- 🔊 **USB Audio Class 2.0 speaker** — stereo, 16-bit, 48 kHz, asynchronous, with
  a UAC feedback endpoint. **Respects the host's volume slider** (the device
  applies the host's UAC volume/mute to the USB stream).
- 📱 **Classic Bluetooth A2DP sink** — SBC decode, 44.1 kHz, resampled to 48 kHz.
- 🔁 **Bluetooth pairing that survives power cycles** — link keys persist to
  flash, so a bonded phone auto-reconnects; otherwise the board stays
  discoverable for a new phone, and hides while connected.
- ⏱️ **DAC-mastered clocking** — the I2S DAC is the master timebase; USB is
  steered by its feedback endpoint and Bluetooth is resampled, with the
  inter-core ring-buffer fill level acting as the cross-core feedback signal.
- 🪵 **RTT logging over SWD** — no USB-serial/CDC to clash with the audio class.
- The Bluetooth sample-rate converter is currently **linear interpolation**
  (good enough; a polyphase-FIR upgrade is on the roadmap and is a drop-in that
  doesn't touch the control loop).

## Hardware / BOM

| Part | Notes |
|---|---|
| **Raspberry Pi Pico 2 W** (with headers) | RP2350 + CYW43439 radio (Bluetooth Classic). Headers make the Audio Pack solderless. |
| **Pimoroni Pico Audio Pack — PIM544** | PCM5100A I2S DAC, line-out + 3.5 mm headphone jack. The DAC is an I2S *slave*; the Pico generates the clocks. |
| **Raspberry Pi Debug Probe** | SWD flashing + RTT logging via the Pico 2 W's keyed 3-pin JST-SH debug connector. *(Optional — you can also flash over USB BOOTSEL.)* |
| **USB cable** to the Pico's own port | Carries USB-audio from the computer **and** powers the board. Use a known **data** cable. |

### Wiring / pin map

The Audio Pack plugs onto the Pico's headers; these are the pins it uses (fixed
by the Audio Pack, clock base 10):

| Signal | RP2350 GPIO |
|---|---|
| I2S DATA (DIN) | **GP9** |
| I2S BCLK | **GP10** |
| I2S LRCLK / word clock | **GP11** |

No other GPIOs are used by the firmware (the radio is on the CYW43, not RP2350
pins). See [`docs/HARDWARE.md`](docs/HARDWARE.md) for assembly notes.

## Build & flash

You need the **C/C++ Pico SDK 2.x** (RP2350 support), **pico-extras** (for the
I2S output path), an `arm-none-eabi` toolchain, CMake and Ninja. Verified against
**Pico SDK 2.2.0 / TinyUSB 0.18.0 / BTstack as vendored / Arm GNU Toolchain
14.2.Rel1**.

### Option A — Raspberry Pi VS Code extension (easiest)

Install the official **Raspberry Pi Pico** VS Code extension, "Import Project" on
this folder, set the board to **pico2_w**, and use its Compile/Run buttons. The
extension provides a matched SDK, toolchain, CMake/Ninja and OpenOCD. You'll
still need pico-extras on `PICO_EXTRAS_PATH` (the extension doesn't manage it).

### Option B — command line

```sh
# one-time: SDK (+ submodules) and pico-extras
git clone https://github.com/raspberrypi/pico-sdk ~/pico/pico-sdk
git -C ~/pico/pico-sdk submodule update --init   # TinyUSB, BTstack, cyw43-driver, ...
git clone https://github.com/raspberrypi/pico-extras ~/pico/pico-extras
# install the Arm GNU Toolchain, cmake, ninja

export PICO_SDK_PATH=~/pico/pico-sdk
export PICO_EXTRAS_PATH=~/pico/pico-extras
./build.sh            # configure + build  ->  build/picomix.uf2
./build.sh clean      # wipe the build dir (needed after changing toolchain)
```

> ⚠️ macOS: Homebrew's `arm-none-eabi-gcc` ships **without newlib/specs** and
> fails with `cannot read spec file 'nosys.specs'`. Use the official **Arm GNU
> Toolchain** bundle (or the VS Code extension's toolchain) instead.

### Flashing

- **BOOTSEL (no probe):** hold BOOTSEL while plugging the Pico in, then drag
  `build/picomix.uf2` onto the `RP2350` USB drive.
- **SWD + RTT (Debug Probe):** `scripts/flash.sh` programs it; `scripts/rtt.sh`
  streams the log. Logging is **RTT-only** (USB-serial is disabled so it can't
  clash with the audio interface).

```sh
scripts/flash.sh         # program + verify + reset
scripts/rtt.sh flash     # flash, then live-stream the RTT log from boot
scripts/rtt.sh           # attach to running firmware and stream RTT
```

Once running, a 1 Hz health line reports both clock-recovery loops:

```
usb[conn=1 mnt=1 alt=1] usb_fifo=96 bt[recon ring=2048 prime=0] (target=2048)
```

`bt[... ring=]` should hover near `target` (2048 frames, ~42 ms) while a phone
streams; `usb_fifo` should hold roughly steady. See
[`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for what each field means and the
RTT/OpenOCD gotchas.

## Architecture

The DAC is the master clock. USB is reconciled to it via the UAC feedback
endpoint; Bluetooth is resampled to it on Core 1. The **only** thing crossing
cores is `g_bt_ring`, a lock-free SPSC ring whose fill level *is* the feedback
signal that steers the Bluetooth resampler.

```mermaid
flowchart LR
    subgraph C0["Core 0 — output / clock domain"]
        USB["USB host<br/>(UAC2 speaker)"] -->|stream A| MIX["mixer<br/>(saturating sum)"]
        RING[("g_bt_ring<br/>lock-free SPSC")] -->|stream B| MIX
        MIX --> I2S["I2S DAC<br/>(PCM5100A, master clock)"] --> JACK(["3.5 mm jack"])
    end
    subgraph C1["Core 1 — radio"]
        PHONE["phone"] -->|A2DP| BT["BTstack sink"] --> SBC["SBC decode"] --> RS["resampler<br/>44.1k → 48k"] --> RING
    end
    I2S -. "ring fill steers resampler" .-> RS
    I2S -. "UAC feedback steers host" .-> USB
```

Deep dive — dual-core split, the clocking model, the jitter buffer, and the
control loops — is in [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

## Limitations & known issues

- **Bluetooth end-to-end latency is ~100–250 ms** and is dominated by the
  *phone's* transmit buffering — it can't be reduced from the sink side. This is
  fine for mixing *unrelated* sources (the whole point of picomix) but picomix is
  **not** suitable for lip-sync or sample-synchronised playback. picomix adds a
  ~42 ms jitter buffer on top so Bluetooth audio is glitch-free, not low-latency.
- **The Bluetooth resampler is linear interpolation.** Pitch is correct and it
  sounds clean for casual listening; audiophile-grade anti-aliasing would want a
  polyphase FIR (roadmap).
- **No onboard-LED status indicator.** The Pico 2 W's LED hangs off the CYW43
  radio, and driving it from this dual-core + real-time-audio configuration
  deadlocks the radio's async/alarm machinery. A status LED on a spare RP2350
  GPIO (plain `gpio_put`, no radio) is the clean alternative — see the roadmap.
- **USB clock recovery** uses TinyUSB's `FIFO_COUNT` asynchronous-feedback method
  (`tud_audio_feedback_params_cb`), which holds the OUT FIFO half full and tracks
  the DAC rate with no measurable over/underrun. `usb_audio_update_feedback()` is
  a no-op hook kept only for an optional future ppm trim.
- **Tested on:** Pico 2 W + Pimoroni Pico Audio Pack (PIM544) + Raspberry Pi
  Debug Probe, USB host = macOS, A2DP source = a phone. Other hosts/phones are
  expected to work but are unverified.

## Roadmap

Contributions welcome — see [`CONTRIBUTING.md`](CONTRIBUTING.md). Good first/big
items:

- Polyphase-FIR resampler for the Bluetooth path (drop-in for the linear kernel;
  the control loop is untouched).
- AVRCP transport controls (play/pause/track metadata) — SDP record is already
  registered; the event handler is a TODO.
- The USB feedback ppm drift-trim.
- A status LED on a spare GPIO (external LED), and/or a pairing/forget button.
- Support for other Audio Packs / I2S DACs and USB-C RP2350 boards.
- Per-source gain / a simple config block.

## Licensing of dependencies (read before reusing commercially)

picomix's own code is **MIT** (`LICENSE`). But a built firmware links libraries
with **stricter** terms, so the compiled `.uf2` is **not** simply MIT:

- **BTstack** (Bluetooth stack) is free for **non-commercial** use; commercial
  use needs a license from BlueKitchen. It's bundled in the Pico SDK because
  Raspberry Pi licenses it for use on their MCUs.
- **cyw43-driver** (Wi-Fi/BT radio) is **non-commercial** except under
  Raspberry Pi's exception, which permits use **only on Raspberry Pi silicon**.

So: build/run/hack/share-source on a Pico 2 W freely; but selling a product or
porting the BT/Wi-Fi parts off RP silicon requires satisfying those licenses.
Full, verified details in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## Acknowledgements

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk) and
  [pico-extras](https://github.com/raspberrypi/pico-extras) (`pico_audio_i2s`).
- [TinyUSB](https://github.com/hathach/tinyusb) — the UAC2 device; descriptors
  modeled on its `uac2_speaker_fb` example.
- [BTstack](https://github.com/bluekitchen/btstack) — A2DP sink + SBC decoder;
  bring-up modeled on its `a2dp_sink_demo`.
- [Pimoroni](https://shop.pimoroni.com/) Pico Audio Pack (PIM544).

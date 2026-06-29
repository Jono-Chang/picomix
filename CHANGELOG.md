# Changelog

All notable changes to this project are documented here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Fixed
- **USB audio no longer hangs the host or crackles.** Three bugs on the UAC2
  asynchronous-feedback path were fixed:
  - **Host audio/video freeze when an app restarted the stream** (e.g. switching
    a YouTube video). On RP2350 TinyUSB closes isochronous endpoints via the ISO
    alloc path, where `usbd_edpt_close()` is a no-op and nothing clears the USB
    DPRAM buffer-control AVAILABLE bit; an `alt 0 → alt 1` cycle then re-armed an
    already-armed OUT buffer and hit `panic("ep 01 was already available")`,
    locking up Core 0 and killing USB. The streaming-close callback now clears the
    stale buffer-control bits for the data + feedback endpoints.
  - **Periodic "talking through a fan" dropouts.** Received audio was drained from
    TinyUSB's OUT FIFO inside the RX callback into a private FIFO, so the
    `FIFO_COUNT` feedback loop always saw an empty FIFO, drove the host to its
    maximum send rate, and overflowed (~500 frames/s dropped). The mixer now reads
    directly from TinyUSB's FIFO at the DAC rate so feedback measures the true
    fill level; the EP-OUT FIFO depth was increased for an ~8 ms steady-state
    target. Verified zero over/underruns.
  - **Wrong feedback wire format on macOS.** Enabled `FORMAT_CORRECTION` so the
    full-speed feedback value is sent in the 10.14 format macOS requires, and
    switched the feedback method from the misused `FREQUENCY_FIXED` (which left the
    value pinned at 0) to `FIFO_COUNT`.

_See the README roadmap for planned work (polyphase-FIR resampler, AVRCP transport
controls, external status LED/button)._

## [0.1.0] — 2026-06-26

First public release. Verified on a Raspberry Pi Pico 2 W with a Pimoroni Pico
Audio Pack (PIM544) and a Raspberry Pi Debug Probe; USB host macOS, A2DP source a
phone.

### Added
- Simultaneous **USB Audio Class 2.0 speaker** and **Classic Bluetooth A2DP
  sink**, mixed live (saturating sum) to the Pico Audio Pack's 3.5 mm jack.
  Stereo, 16-bit, 48 kHz throughout.
- **DAC-mastered clocking:** I2S DAC is the master timebase; USB uses a UAC
  asynchronous feedback endpoint; Bluetooth is resampled 44.1 k → 48 k on Core 1,
  steered by the inter-core ring-buffer fill level (no explicit cross-core clock
  messaging).
- **Dual-core split:** output/clock domain on Core 0, radio on Core 1; the only
  shared state is a lock-free SPSC ring (`g_bt_ring`).
- **Bluetooth jitter buffer** (~42 ms) with a prime gate, so A2DP burst delivery
  plays back glitch-free.
- **USB host volume support:** the device applies the host's UAC volume/mute to
  the USB stream (the computer's volume slider now works).
- **Persistent Bluetooth bonding:** link keys are stored in flash, so a paired
  phone auto-reconnects across power cycles; otherwise the board is discoverable
  for new pairing and hides while connected. Multicore-safe flash writes via
  `flash_safe_execute`.
- **RTT-only logging** over SWD (USB-serial/UART disabled to avoid clashing with
  the audio class), with a 1 Hz health line reporting both clock-recovery loops.
- Build (`build.sh`, `CMakeLists.txt`) for Pico SDK 2.x + pico-extras; SWD flash
  + RTT helper scripts (`scripts/`).
- Open-source project files: MIT `LICENSE`, `THIRD_PARTY_NOTICES.md`, docs
  (`docs/ARCHITECTURE.md`, `docs/HARDWARE.md`), CI, and contribution templates.

### Known limitations
- Bluetooth end-to-end latency ~100–250 ms (phone-dominated); fine for mixing
  unrelated sources, not for sample-sync.
- The Bluetooth resampler is linear interpolation (polyphase FIR is roadmap).
- No onboard-LED status indicator — the CYW43-hosted LED deadlocks in this
  dual-core + real-time-audio configuration; an external-GPIO LED is the path.
- USB feedback reports a fixed nominal rate; the fine ppm drift-trim is future
  work.

[Unreleased]: https://github.com/Jono-Chang/picomix/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/Jono-Chang/picomix/releases/tag/v0.1.0

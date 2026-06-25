# picomix architecture

How picomix runs a USB Audio sink and a Bluetooth A2DP sink at once on one
RP2350 and mixes them, and how the three independent clocks are reconciled.

## Dual-core split

```
Core 0 (output / clock domain; DAC = master clock):
    USB host ──UAC2 speaker──► [USB FIFO] ──stream A──►┐
                                                       ├─► [mixer] ─► [I2S DAC] ─► jack
    g_bt_ring ───────────────────resampled B──────────►┘
Core 1 (Bluetooth + resampling):
    phone ──A2DP──► [BTstack sink] ─► [SBC decode] ─► [resampler] ─► g_bt_ring
```

- **Core 0** owns the output/clock domain: the USB device stack (`usb_audio.c`),
  the mixer (`mixer.h`), and the I2S DAC (`i2s_dac.c`). Its service loop
  (`main.c`) pumps USB and the I2S buffer pool; `audio_block_callback()` is where
  a block of USB + Bluetooth audio is read and summed.
- **Core 1** owns the radio (`bt_audio.c`): cyw43 + BTstack, A2DP sink, SBC
  decode, and the 44.1 k → 48 k resampler.
- The **only** shared state is `g_bt_ring` (`ring_buffer.h`) — a lock-free
  single-producer / single-consumer ring of stereo frames, Core 1 → Core 0. A
  `__dmb()` orders the data write before the index publish. No locks, no other
  cross-core messaging.

## The clocking model (the crux)

Three clocks must coexist: the **DAC**, the **USB host**, and the **phone's
Bluetooth clock**. picomix makes the **DAC the master timebase** and reconciles
the other two to it.

| Domain | Rate | How it's reconciled to the DAC |
|---|---|---|
| **DAC** (I2S, PCM5100A) | 48 000 Hz | It *is* the master. RP2350 generates BCLK/LRCLK. |
| **USB host** | 48 000 Hz | UAC **asynchronous feedback endpoint** — the device publishes a rate so the host paces its isochronous sends. Rates match, so this only trims ppm drift. |
| **Bluetooth / SBC** | 44 100 Hz | **Resampled** to 48 kHz on Core 1, steered by the ring-buffer fill level. |

### USB: asynchronous feedback

`usb_audio.c` exposes `usb_audio_update_feedback()` as the isolated, hand-tunable
feedback hook. Today `tud_audio_feedback_params_cb()` reports a fixed nominal
rate (`AUDIO_FEEDBACK_METHOD_FREQUENCY_FIXED` at the DAC rate), which is enough
to enumerate and stream; the fine ppm drift-trim is left as future work and is
deliberately kept in one place because TinyUSB feedback is finicky on RP2040/
RP2350.

### Bluetooth: the ring fill level *is* the feedback signal

There is **no explicit cross-core clock message**. The fill level of `g_bt_ring`
is the feedback:

- Core 0 drains the ring at the DAC's true rate (one block per I2S block).
- Core 1 fills it with resampled Bluetooth audio.
- If the ring trends empty, the consumer is faster than the producer → the
  resampler should emit *more* output per input → **slow** its input step.
- If the ring trends full → **speed** the input step.

`resampler_track_fill(ring_count)` (in `resampler.c`) is a gentle, hard-clamped
(±200 ppm) proportional controller toward `RING_TARGET_FILL`. It only trims
drift; it does **not** establish the buffer depth (see jitter buffer below).

The resampler kernel is **linear interpolation** with a Q16.16 phase accumulator.
It can be replaced with a polyphase FIR without touching the control loop — the
loop only adjusts the phase increment; the kernel only consumes it.

## The Bluetooth jitter buffer

A2DP delivers SBC frames in bursts with tens of ms of jitter. The ±200 ppm
resampler trim is far too gentle to *acquire* a buffer; it can only hold one once
established. So `audio_block_callback()` runs a **prime gate**:

- Stay silent on the Bluetooth stream until the ring fills to `RING_TARGET_FILL`.
- Then play; on any underrun, re-prime (rebuild the cushion).

This converts sporadic burst gaps (which sound robotic / "talking through a fan")
into at most one brief silence while re-priming. The ring is sized at
`RING_CAPACITY_FRAMES = 4096` (~85 ms) with `RING_TARGET_FILL = 2048` (~42 ms),
trading ~42 ms of added Bluetooth latency for glitch-free audio — fine, because
Bluetooth is allowed to lag (see below).

## Latency priority

The **USB path is kept tight**; **Bluetooth is allowed to lag**. A2DP end-to-end
latency (~100–250 ms) is dominated by the *phone's* transmit buffering and can't
be reduced from the sink side. Because picomix mixes *unrelated* sources rather
than sample-synced ones, the Bluetooth lag (and the ~42 ms jitter buffer on top)
doesn't matter.

## Buffer sizes (from `audio_config.h`)

| Constant | Value | Meaning |
|---|---|---|
| `FRAMES_PER_BLOCK` | 96 | ~2 ms @ 48 kHz; the I2S callback block size |
| `RING_CAPACITY_FRAMES` | 4096 | ~85 ms; BT inter-core ring (power of two) |
| `RING_TARGET_FILL` | 2048 | ~42 ms; jitter-buffer prime level + resampler setpoint |
| USB FIFO | 512 frames | ~10 ms host-audio FIFO in `usb_audio.c` |

## Bluetooth pairing flow (`bt_audio.c`)

Fully event-driven (BTstack runs in the background under cyw43
`threadsafe_background`; periodic Core 1 timers/loops are unreliable/deadlock-
prone here, so the flow is driven by BTstack events, not timers):

- **Link keys persist to flash** via the SDK's TLV flash bank, so a bonded phone
  reconnects after a power cycle with no re-pairing. Core 0 registers as a
  `flash_safe_execute` lockout victim so the pairing-time flash write is safe.
- Controller ready → reconnect to a bonded phone (or, if none, pairing mode).
- Not connected = **connectable + discoverable** (bonded phone reconnects on its
  own; a new phone can pair). Connected = **hidden**.

## Logging & the health line

Logging is **RTT only** — `pico_enable_stdio_rtt(1)`, USB-serial and UART
disabled, so nothing competes with the UAC interface. The 1 Hz health line:

```
usb[conn=1 mnt=1 alt=1] usb_fifo=96 bt[recon ring=2048 prime=0] (target=2048)
```

| Field | Meaning |
|---|---|
| `conn` | USB device sees the host (bus reset / VBUS) |
| `mnt` | USB enumerated + configured by the host |
| `alt` | streaming-interface alt setting (1 = host opened the audio stream) |
| `usb_fifo` | frames buffered in the USB host-audio FIFO |
| `bt[recon\|pair\|conn …]` | Bluetooth state |
| `ring` | frames in `g_bt_ring` (should hover near `target` while streaming) |
| `prime` | 1 = jitter buffer is priming (BT silent until it fills) |

### RTT / OpenOCD gotchas (learned on hardware)

- Use a recent OpenOCD (`raspberrypi/openocd`, e.g. the one the VS Code extension
  installs under `~/.pico-sdk/openocd/`); distro/Homebrew OpenOCD is often too
  old for RP2350. `scripts/openocd-common.sh` auto-detects it.
- **`nc -d` is required** to stream RTT on macOS — plain `nc` closes the socket
  on stdin EOF (in a pipe/script) and you get nothing. `scripts/rtt.sh` handles it.
- **Stream from boot** (`scripts/rtt.sh flash`): the firmware's RTT up-buffer is
  SKIP-mode, so if you attach late and it's already full with no reader, new
  lines are dropped until something drains it.
- If the stream stays empty, your **Debug Probe firmware may be old** (OpenOCD
  warns about it); update from <https://github.com/raspberrypi/debugprobe/releases>.

## Source layout

| File | Role |
|---|---|
| `src/audio_config.h` | rates, block/ring sizes, pins, `frame_t`/`sample_t` |
| `src/ring_buffer.h` | lock-free SPSC stereo ring (the cross-core channel) |
| `src/mixer.h` | saturating two-stream stereo sum |
| `src/resampler.{h,c}` | linear-interp async SRC + fill-tracking control loop |
| `src/i2s_dac.{h,c}` | I2S master output via `pico_audio_i2s` (pico-extras) |
| `src/usb_audio.{h,c}` | UAC2 speaker: FIFO, RX copy, feedback, volume, controls |
| `src/usb_descriptors.{c,h}` | UAC2 descriptors (macro from TinyUSB `uac2_speaker_fb`) |
| `src/tusb_config.h` | TinyUSB device-mode UAC2 config |
| `src/bt_audio.{h,c}` | A2DP sink + SBC decode + pairing flow on Core 1 |
| `src/btstack_config.h` | BTstack features + HCI buffers |
| `src/main.c` | Core 0 service loop, `audio_block_callback`, Core 1 launch |

## Bring-up order (for testing on hardware)

1. **Silence end to end** — flash, watch RTT for `i2s_dac_init: I2S master up @
   48000 Hz`; the jack should be silent (not noise) with both inputs idle.
2. **USB only** — select "picomix" as the computer's output; `alt` → 1,
   `usb_fifo` climbs, audio plays.
3. **Bluetooth only** — pair a phone; `ring` settles near `target`, audio plays.
4. **Mix both** — play from both; confirm `usb_fifo` and `ring` stay stable.

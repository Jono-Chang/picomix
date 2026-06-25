# Contributing to picomix

Thanks for your interest! picomix is a small, hardware-bound firmware project, so
a few things are worth knowing before you dive in.

## Ground rules

- Be excellent to each other — see [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md).
- picomix's own code is MIT. By contributing you agree your contribution is
  released under the MIT license. Don't paste in code under incompatible terms.
- **Be honest in docs and comments.** This project tries hard to describe only
  what's actually there and verified. Don't add features to the README that the
  code doesn't do, and don't claim hardware verification you haven't done.

## Building

See the README "Build & flash" section. In short:

```sh
export PICO_SDK_PATH=~/pico/pico-sdk        # SDK 2.x, submodules initialised
export PICO_EXTRAS_PATH=~/pico/pico-extras  # for pico_audio_i2s
./build.sh            # -> build/picomix.uf2
```

CI (`.github/workflows/build.yml`) builds the firmware on every push/PR against
Pico SDK 2.2.0 — please keep it green.

## Testing on hardware

Most changes here can only really be validated on the board. Use the **bring-up
order** so you can localise a regression (full detail in
[`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)):

1. **Silence end to end** — flash; RTT shows `i2s_dac_init: I2S master up`; the
   jack is silent (not noise).
2. **USB only** — select picomix as the computer's output; `alt`→1, `usb_fifo`
   climbs, audio plays.
3. **Bluetooth only** — pair a phone; the BT `ring` settles near `target`.
4. **Mix both** — play both; `usb_fifo` and `ring` stay stable.

Watch the 1 Hz RTT health line (`scripts/rtt.sh flash`) — it's the fastest way
to see which clock-recovery loop is misbehaving. If something hangs, halting both
cores over SWD and resolving the PC with `addr2line` is the go-to (several real
bugs in this repo were found that way).

When you send a PR, please say **what hardware/OS/phone you tested on** and which
bring-up steps you exercised.

## A note on SDK / library version coupling

picomix builds against vendored **TinyUSB** and **BTstack**, whose APIs drift
between versions:

- TinyUSB UAC2 descriptor macros and audio callback signatures change. The
  `TUD_AUDIO_SPEAKER_STEREO_FB_DESCRIPTOR` macro in `src/usb_descriptors.h` is
  copied from TinyUSB's `uac2_speaker_fb` example for the pinned version.
- BTstack's SBC decoder API differs (the bluedroid *instance* form is used;
  older trees use `btstack_sbc_decoder_init()`).

If you bump the SDK, expect to reconcile these and re-verify on hardware. Call
out version assumptions in your PR.

## Code style

- C, matching the surrounding code: 4-space indent, ~88–100 col soft wrap,
  `snake_case`, braces on the same line.
- A [`.clang-format`](.clang-format) is included (LLVM-based, 4-space, 90-col).
  Format touched files: `clang-format -i <files>`. Don't reformat unrelated code
  in the same PR.
- Keep the real-time paths (`audio_block_callback`, `usb_audio_read`, the
  resampler, ring buffer) allocation-free and non-blocking.
- New source files: add the SPDX header `// SPDX-License-Identifier: MIT` and a
  brief one-line description.
- Keep `TODO`s only for genuine future work; don't leave stale `STUB`/`TODO` on
  code that's actually implemented.

## Submitting a PR

1. Fork, branch from `main` (e.g. `feature/polyphase-resampler`).
2. Make focused commits with clear messages (imperative subject; explain the
   *why*).
3. Ensure `./build.sh` succeeds and CI is green.
4. Open a PR using the template; describe the change, the hardware you tested on,
   and any version assumptions.

Good starting points are in the README **Roadmap** (polyphase-FIR resampler,
AVRCP transport controls, USB feedback trim, an external status LED/button).

# picomix hardware

## Bill of materials

| # | Part | Notes |
|---|---|---|
| 1 | **Raspberry Pi Pico 2 W** *with headers* | RP2350 + CYW43439 radio (Bluetooth Classic + Wi-Fi). Headers let the Audio Pack push on without soldering. |
| 1 | **Pimoroni Pico Audio Pack (PIM544)** | PCM5100A I2S DAC, line-out header + 3.5 mm headphone jack. |
| 1 | **Raspberry Pi Debug Probe** *(optional)* | SWD flashing + RTT logging. Not required if you flash via USB BOOTSEL. |
| 1 | USB cable (data-capable) to the Pico's own port | Carries USB audio from the computer and powers the board. |
| — | 3.5 mm headphones / powered speakers / amp | Into the Audio Pack's jack. |

## Assembly

1. **Audio Pack onto the Pico.** The PIM544 mounts on the Pico's 40-pin
   headers. Match pin 1 / the USB end so the orientation is correct (the Audio
   Pack silkscreen and the Pico's USB connector should agree). With headers it's
   a solderless push-fit.
2. **Output.** Plug headphones or a line-in into the Audio Pack's 3.5 mm jack
   (or use its line-out header).
3. **Power + USB audio.** Connect the **Pico's own USB port** to the computer
   with a known **data** cable — this both powers the board and provides the
   USB-audio link. (A charge-only cable will power it but it won't enumerate.)
4. **Debug Probe (optional).** Connect the Debug Probe to the Pico 2 W's keyed
   3-pin JST-SH **debug** connector (SWD). The Audio Pack does not block it.
   Note the 3-pin debug connector is **SWD only** — it does **not** power the
   board, so the Pico still needs power via its USB port or VSYS.

## Pin map

The Audio Pack uses these GPIOs (fixed by the Pack; I2S clock base = GP10).
The firmware uses **no other** GPIOs — the radio lives on the CYW43, not on
RP2350 pins.

| Signal | GPIO | Direction |
|---|---|---|
| I2S DATA (DIN) | GP9 | RP2350 → DAC |
| I2S BCLK (bit clock) | GP10 | RP2350 → DAC |
| I2S LRCLK (word/LR clock) | GP11 | RP2350 → DAC |

The PCM5100A is an I2S **slave**: the RP2350 generates BCLK and LRCLK (it is the
master clock for the whole system — see [ARCHITECTURE.md](ARCHITECTURE.md)).

## Spare GPIOs (for contributors)

Because only GP9/GP10/GP11 are used, most pins are free for additions such as a
status LED or a pairing/forget button — e.g. an LED on a spare GPIO driven with
plain `gpio_put` (the onboard CYW43 LED is intentionally **not** used; see the
README "Limitations"). Check the Audio Pack's pinout for which header pins it
passes through versus occupies before choosing one.

## Tested configuration

- Pico 2 W + Pimoroni Pico Audio Pack (PIM544) + Raspberry Pi Debug Probe.
- USB host: macOS. A2DP source: a phone.
- Other USB hosts and phones are expected to work but are unverified — reports
  welcome via an issue.

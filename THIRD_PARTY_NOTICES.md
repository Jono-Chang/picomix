# Third-party notices

picomix's own source is MIT-licensed (see `LICENSE`). A built firmware image
links the libraries below. Their licenses are summarised here **from the actual
LICENSE files vendored in the Raspberry Pi Pico SDK 2.2.0** that this project
builds against — read those files in your own SDK tree for the authoritative
text. Two of them (BTstack and cyw43-driver) are **not permissive** and gate how
you may redistribute or commercialise the resulting binary; they are called out
explicitly.

| Library | Upstream | License | Reuse |
|---|---|---|---|
| Raspberry Pi Pico SDK | raspberrypi/pico-sdk | BSD-3-Clause | permissive |
| pico-extras (`pico_audio_i2s`) | raspberrypi/pico-extras | BSD-3-Clause | permissive |
| TinyUSB | hathach/tinyusb | MIT | permissive |
| **BTstack** | bluekitchen/btstack | BSD-3-Clause **+ non-commercial clause** | **restricted** (see below) |
| **cyw43-driver** | georgerobotics/cyw43-driver | non-commercial **+ Raspberry Pi exception** | **restricted** (see below) |

> picomix does not vendor any of these — they come from your Pico SDK / pico-extras
> checkout at build time. This file documents the terms; the full texts live at
> `$PICO_SDK_PATH/LICENSE.TXT`, `$PICO_SDK_PATH/lib/<dep>/LICENSE`, and
> `$PICO_EXTRAS_PATH/LICENSE.TXT`.

---

## Raspberry Pi Pico SDK — BSD-3-Clause

`Copyright 2020 (c) Raspberry Pi (Trading) Ltd.` Standard 3-clause BSD:
redistribution in source/binary permitted with the copyright notice and
disclaimer; the copyright holder's name may not be used to endorse derived
products. No use restrictions. (`$PICO_SDK_PATH/LICENSE.TXT`)

## pico-extras (`pico_audio_i2s`) — BSD-3-Clause

`Copyright 2020 (c) Raspberry Pi (Trading) Ltd.` Same 3-clause BSD as the SDK.
picomix's I2S output path uses `pico_audio_i2s` from this repository, which in
turn includes the tested standard-I2S PIO program. No use restrictions.
(`$PICO_EXTRAS_PATH/LICENSE.TXT`)

## TinyUSB — MIT

`Copyright (c) 2018, hathach (tinyusb.org)` Standard MIT. picomix's USB Audio
Class 2.0 device uses TinyUSB, and `src/usb_descriptors.h` contains the
`TUD_AUDIO_SPEAKER_STEREO_FB_DESCRIPTOR` macro copied from TinyUSB's
`examples/device/uac2_speaker_fb` (also MIT). No use restrictions.
(`$PICO_SDK_PATH/lib/tinyusb/LICENSE`)

## BTstack — BSD-3-Clause **plus a non-commercial clause** ⚠️

`Copyright (C) 2009 BlueKitchen GmbH.` BTstack's license is 3-clause BSD with an
**added fourth clause**:

> 4. Any redistribution, use, or modification is done solely for personal
>    benefit and not for any commercial purpose or for monetary gain.

BTstack's README states it plainly: *"BTstack is free for non-commercial use.
However, for commercial use, [contact BlueKitchen] to get a quote."* So the
upstream library is **not** free for commercial products in general.

**Why this project may use it:** Raspberry Pi licenses BTstack for free use on
their microcontrollers, which is why it ships inside the Pico SDK. Building and
running picomix on a **Pico 2 W (RP2350)** is within those terms. But you may
**not** lift BTstack out of this project for a commercial product, or run it on
non–Raspberry-Pi silicon, without a commercial license from BlueKitchen
(<contact@bluekitchen-gmbh.com>). (`$PICO_SDK_PATH/lib/btstack/LICENSE`)

## cyw43-driver — non-commercial **with a Raspberry Pi exception** ⚠️

`Copyright (C) 2019-2022 George Robotics Pty Ltd.` The base license permits
redistribution/use/modification **only "solely for personal benefit and not for
any commercial purpose or for monetary gain."** A separate `LICENSE.RP` grants,
from Raspberry Pi Ltd, a license to use the software **solely with RP2040 / other
Raspberry Pi semiconductor devices** (RP2350 qualifies):

> Raspberry Pi Ltd (Licensor) hereby grants to you a non-exclusive license to use
> this software solely with the Licensor's microcontroller chip (RP2040) or any
> other semiconductor device produced by the Licensor. No other use is permitted.

The Wi-Fi/Bluetooth radio (CYW43439) on the Pico 2 W is driven through this
library. So picomix's use on RP2350 is permitted under `LICENSE.RP`; commercial
use on non-RP hardware needs a commercial license from George Robotics
(<contact@georgerobotics.com.au>). (`$PICO_SDK_PATH/lib/cyw43-driver/LICENSE`
and `LICENSE.RP`)

---

## Net effect for picomix

- **Build it, run it, hack on it on a Pico 2 W / other RP2350 board, and share
  your source** — fully fine. picomix's own code is MIT; the dependencies permit
  use on Raspberry Pi silicon.
- **Selling a product built on this, or porting the BT/Wi-Fi parts to non-RP
  silicon** — you must satisfy BTstack's and cyw43-driver's terms (a commercial
  license, or staying on RP silicon for cyw43). The MIT license on picomix's own
  code does **not** override those.

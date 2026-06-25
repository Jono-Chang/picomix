---
name: Bug report
about: Something doesn't work as described
title: "[bug] "
labels: bug
---

## What happened

A clear description of the bug and what you expected instead.

## Hardware / setup

- Board: Pico 2 W (other?)
- Audio output: Pimoroni Pico Audio Pack PIM544 (other I2S DAC?)
- USB host OS: <!-- e.g. macOS 14, Windows 11, Linux -->
- Bluetooth source: <!-- phone make/model + OS version -->
- Flashed via: BOOTSEL `.uf2` / Debug Probe (SWD)

## Build / versions

- picomix commit or release: <!-- e.g. v0.1.0 or git SHA -->
- Pico SDK version: <!-- e.g. 2.2.0 -->
- pico-extras ref:
- Toolchain: <!-- e.g. Arm GNU 14.2.Rel1 -->

## Which bring-up step fails

<!-- 1 silence / 2 USB-only / 3 BT-only / 4 mix — see docs/ARCHITECTURE.md -->

## RTT health log

Paste the 1 Hz health line(s) around the failure if you have a Debug Probe
(`scripts/rtt.sh flash`):

```
usb[...] usb_fifo=... bt[... ring=... prime=...] (target=2048)
```

## Steps to reproduce

1.
2.

## Anything else

Audio symptom (silence / noise / robotic / dropouts), logs, photos, etc.

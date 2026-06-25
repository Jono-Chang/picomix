// SPDX-License-Identifier: MIT
// usb_audio.h — USB Audio Class 2.0 speaker (host -> device sink).
//
// The board enumerates as a UAC2 speaker. Audio from the host is buffered into
// an internal FIFO (stream A) that the Core 0 mixer drains. The device is
// reconciled to the DAC clock via an asynchronous feedback IN endpoint: we
// publish a feedback value so the host paces its sends to the DAC's true rate.
//
// IMPLEMENTED (modeled on TinyUSB's uac2_speaker example): FIFO plumbing,
// RX->FIFO copy, feedback params, alt-setting handling, and clock/feature-unit
// control requests. The descriptor set and the exact TinyUSB callback
// signatures still MUST be verified against the installed TinyUSB version's
// uac2_speaker example (they drift between versions). Single audio function
// only — no CDC/HID composite.

#ifndef PICOMIX_USB_AUDIO_H
#define PICOMIX_USB_AUDIO_H

#include <stdint.h>

#include "audio_config.h"

// Initialise TinyUSB in device mode (UAC2 speaker). Call once on Core 0.
void usb_audio_init(void);

// Run the TinyUSB device task. Call frequently from the Core 0 service loop.
void usb_audio_task(void);

// Drain up to `n` stereo frames of host audio (stream A) into `dst`. Returns the
// number of frames actually available (may be < n; caller pads with silence).
// Allocation-free, non-blocking — safe from the audio callback.
uint32_t usb_audio_read(frame_t *dst, uint32_t n);

// Current host-side FIFO fill in frames, for the 1 Hz RTT health log.
uint32_t usb_audio_fifo_level(void);

// USB link state, for the RTT health log / bring-up:
//   connected = device sees the host (bus + VBUS) and is past reset
//   mounted   = enumerated + configured by the host
//   alt       = current streaming-interface alt setting (1 = host opened audio)
int usb_audio_connected(void);
int usb_audio_mounted(void);
int usb_audio_streaming(void);

// Update the asynchronous feedback value from the DAC's measured rate. Called
// from the Core 0 service loop. See usb_audio.c for the (finicky) format.
void usb_audio_update_feedback(void);

#endif  // PICOMIX_USB_AUDIO_H
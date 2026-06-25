// SPDX-License-Identifier: MIT
// resampler.h — async sample-rate converter with fill-tracking control loop.
//
// Converts the Bluetooth/SBC stream (44100 Hz) up to the DAC rate (48000 Hz)
// on Core 1. The conversion ratio is steered at run time by the inter-core
// ring's fill level: the ring level IS the cross-core feedback signal (see
// README "Clocking model"). There is no explicit clock messaging between cores.
//
// The interpolation kernel here is linear (good enough for bring-up). It can be
// upgraded to a polyphase FIR later WITHOUT touching the control loop — the
// control loop only adjusts the phase increment; the kernel only consumes it.

#ifndef PICOMIX_RESAMPLER_H
#define PICOMIX_RESAMPLER_H

#include <stdint.h>

#include "audio_config.h"

typedef struct {
    // Q16.16 fixed-point phase accumulator. Integer part indexes the input
    // frame; fractional part is the interpolation position between input frames.
    uint32_t phase;

    // Nominal phase increment per output frame, Q16.16:
    //   step_nominal = (in_rate / out_rate) << 16.
    // For 44100->48000 this is < 1.0 (we consume input slower than we emit).
    uint32_t step_nominal;

    // Current phase increment actually in use, Q16.16. Equals step_nominal
    // trimmed by the control loop's ppm adjustment.
    uint32_t step;

    // Last input frame carried across calls so interpolation can span the
    // boundary between successive input chunks.
    frame_t prev;
    int have_prev;  // 0 until the very first input frame is seen

    // Most recent ppm trim applied by resampler_track_fill(), for logging.
    int32_t ppm_adjust;
} resampler_t;

// Initialise for in_rate -> out_rate. Resets phase and history.
void resampler_init(resampler_t *r, uint32_t in_rate, uint32_t out_rate);

// Convert `in_frames` input frames into up to `max_out` output frames.
// Returns the number of output frames produced. Updates *consumed with the
// number of input frames fully consumed (the resampler keeps internal history,
// so the caller can discard consumed frames).
//
// Allocation-free and non-blocking; safe for the Core 1 audio path.
uint32_t resampler_process(resampler_t *r, const frame_t *in,
                           uint32_t in_frames, frame_t *out, uint32_t max_out,
                           uint32_t *consumed);

// Control loop. Call once per produced chunk with the CURRENT ring fill (frame
// count). Nudges the phase increment so the ring drifts toward RING_TARGET_FILL:
//   ring too empty  -> consumer is draining faster than we fill -> emit faster
//                      (larger output count) -> SLOW the input step.
//   ring too full   -> SPEED the input step.
// Proportional, gently scaled, and hard-clamped to a few hundred ppm so a
// transient can never wreck pitch.
void resampler_track_fill(resampler_t *r, uint32_t ring_fill);

#endif  // PICOMIX_RESAMPLER_H
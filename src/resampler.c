// SPDX-License-Identifier: MIT
// resampler.c — linear-interpolation async SRC + fill-tracking control loop.
//
// See resampler.h for the contract. The interpolation kernel (lerp16) is the
// only place sample values are computed; the control loop (resampler_track_fill)
// only ever touches r->step. Swapping lerp16 for a polyphase FIR is therefore a
// localised change that leaves the clock-recovery behaviour untouched.

#include "resampler.h"

// Hard clamp on the steering authority. The 44100->48000 ratio is fixed; the
// control loop only trims residual drift between the SBC source clock and the
// DAC clock, so a few hundred ppm of authority is plenty. Clamping this keeps a
// transient ring excursion from ever producing audible pitch wander.
#define RESAMPLER_MAX_PPM 200

// Linear interpolation between two 16-bit samples. `frac` is Q0.16 in [0,65535].
static inline int16_t lerp16(int16_t a, int16_t b, uint32_t frac) {
    int32_t d = (int32_t)b - (int32_t)a;
    return (int16_t)((int32_t)a + ((d * (int32_t)frac) >> 16));
}

void resampler_init(resampler_t *r, uint32_t in_rate, uint32_t out_rate) {
    r->phase = 0u;
    // step_nominal = (in_rate / out_rate) in Q16.16, computed without overflow:
    //   (in_rate << 16) / out_rate.
    r->step_nominal = (uint32_t)(((uint64_t)in_rate << 16) / out_rate);
    r->step = r->step_nominal;
    r->prev.l = 0;
    r->prev.r = 0;
    r->have_prev = 0;
    r->ppm_adjust = 0;
}

uint32_t resampler_process(resampler_t *r, const frame_t *in,
                           uint32_t in_frames, frame_t *out, uint32_t max_out,
                           uint32_t *consumed) {
    if (in_frames == 0u) {
        *consumed = 0u;
        return 0u;
    }

    // Seed history on the very first chunk so the first output frame is well
    // defined (equal to in[0]).
    if (!r->have_prev) {
        r->prev = in[0];
        r->have_prev = 1;
    }

    uint32_t phase = r->phase;
    uint32_t out_n = 0u;

    // Conceptual input sequence is [prev, in[0], in[1], ...]. For phase integer
    // part `idx`: left = (idx==0 ? prev : in[idx-1]), right = in[idx].
    while (out_n < max_out) {
        uint32_t idx = phase >> 16;
        if (idx >= in_frames) break;  // right sample in[idx] not yet available

        const frame_t *left = (idx == 0u) ? &r->prev : &in[idx - 1u];
        const frame_t *right = &in[idx];
        uint32_t frac = phase & 0xFFFFu;

        out[out_n].l = lerp16(left->l, right->l, frac);
        out[out_n].r = lerp16(left->r, right->r, frac);
        out_n++;

        phase += r->step;
    }

    // Number of input frames fully passed by the integer phase.
    uint32_t used = phase >> 16;
    if (used > in_frames) used = in_frames;
    if (used > 0u) {
        r->prev = in[used - 1u];
    }
    // Retain the fractional remainder; integer part is rebased to the next chunk.
    r->phase = phase - (used << 16);
    *consumed = used;
    return out_n;
}

void resampler_track_fill(resampler_t *r, uint32_t ring_fill) {
    // Error: positive => ring fuller than target => consumer not keeping up =>
    // we are emitting too fast => speed the input step (bigger step) so we emit
    // fewer output frames per input and let the ring drain back toward target.
    int32_t error = (int32_t)ring_fill - (int32_t)RING_TARGET_FILL;

    // Proportional law: reach full authority (RESAMPLER_MAX_PPM) when the ring
    // is a whole target's worth away from setpoint (i.e. empty or full). Gentle
    // by construction, then hard-clamped for safety.
    int32_t ppm = (error * RESAMPLER_MAX_PPM) / (int32_t)RING_TARGET_FILL;
    if (ppm > RESAMPLER_MAX_PPM) ppm = RESAMPLER_MAX_PPM;
    if (ppm < -RESAMPLER_MAX_PPM) ppm = -RESAMPLER_MAX_PPM;
    r->ppm_adjust = ppm;

    // step = step_nominal * (1 + ppm/1e6). Fixed-point, overflow-safe.
    int32_t delta = (int32_t)(((int64_t)r->step_nominal * ppm) / 1000000);
    r->step = (uint32_t)((int32_t)r->step_nominal + delta);
}
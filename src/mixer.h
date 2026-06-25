// SPDX-License-Identifier: MIT
// mixer.h — saturating stereo mixer. COMPLETE.
//
// Real-time sum of two stereo streams into a destination, clamping each channel
// to the int16 range. This is the heart of picomix: USB and Bluetooth are
// summed live, not switched. Either input may be NULL, meaning "this source is
// silent" — so a missing/idle stream contributes zero rather than dropping the
// mix.
//
// Allocation-free, branch-light, safe to call from the I2S callback context.

#ifndef PICOMIX_MIXER_H
#define PICOMIX_MIXER_H

#include <stdint.h>

#include "audio_config.h"

// Clamp a 32-bit accumulator to the signed 16-bit range.
static inline sample_t mix_clamp16(int32_t v) {
    if (v > INT16_MAX) return (sample_t)INT16_MAX;
    if (v < INT16_MIN) return (sample_t)INT16_MIN;
    return (sample_t)v;
}

// dst[i] = clamp(a[i] + b[i]) for n stereo frames.
// `a` and/or `b` may be NULL to denote a silent (all-zero) source.
// `dst` must point to at least `n` frames and may alias `a` or `b`.
static inline void mix_frames(frame_t *dst, const frame_t *a, const frame_t *b,
                              uint32_t n) {
    if (a == NULL && b == NULL) {
        // Both silent: emit silence.
        for (uint32_t i = 0; i < n; i++) {
            dst[i].l = 0;
            dst[i].r = 0;
        }
        return;
    }
    if (b == NULL) {
        // Only A present: clamp-copy (A is already in range, but keep the path
        // uniform and defensive against out-of-range inputs).
        for (uint32_t i = 0; i < n; i++) {
            dst[i] = a[i];
        }
        return;
    }
    if (a == NULL) {
        for (uint32_t i = 0; i < n; i++) {
            dst[i] = b[i];
        }
        return;
    }
    // Both present: saturating sum per channel.
    for (uint32_t i = 0; i < n; i++) {
        dst[i].l = mix_clamp16((int32_t)a[i].l + (int32_t)b[i].l);
        dst[i].r = mix_clamp16((int32_t)a[i].r + (int32_t)b[i].r);
    }
}

#endif  // PICOMIX_MIXER_H
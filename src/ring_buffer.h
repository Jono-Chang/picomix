// SPDX-License-Identifier: MIT
// ring_buffer.h — lock-free SPSC ring of stereo frames. COMPLETE.
//
// Single-producer / single-consumer, one producer core and one consumer core.
// In picomix, Core 1 (Bluetooth) is the sole producer and Core 0 (audio
// output) is the sole consumer.
//
// Correctness rules (do not break these):
//   - `head` is written ONLY by the producer (ring_write).
//   - `tail` is written ONLY by the consumer (ring_read).
//   - Either side may *read* the other's index.
//   - A __dmb() sits between the data store and the index publish so a reader
//     on the other core never sees an advanced index before the frame data it
//     refers to has actually landed in memory.
// Because there is exactly one writer per index and indices are word-aligned
// 32-bit values, no locks or atomics-with-CAS are required — plain aligned
// loads/stores plus the barrier are sufficient on the RP2350 (Cortex-M33).

#ifndef PICOMIX_RING_BUFFER_H
#define PICOMIX_RING_BUFFER_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "audio_config.h"

#ifdef __arm__
#include "hardware/sync.h"  // __dmb()
#else
// Host-build / unit-test fallback: full compiler+memory barrier.
#ifndef __dmb
#define __dmb() __sync_synchronize()
#endif
#endif

// Capacity is fixed at the inter-core BT ring size and MUST be a power of two
// so that masking (idx & (CAP-1)) replaces modulo wraparound.
#define RING_CAPACITY RING_CAPACITY_FRAMES
_Static_assert((RING_CAPACITY & (RING_CAPACITY - 1u)) == 0u,
               "RING_CAPACITY must be a power of two");

#define RING_MASK (RING_CAPACITY - 1u)

typedef struct {
    frame_t buf[RING_CAPACITY];
    volatile uint32_t head;  // next write slot; owned by producer
    volatile uint32_t tail;  // next read slot;  owned by consumer
} ring_buffer_t;

// Reset to empty. Call from one side before the other side is running.
static inline void ring_init(ring_buffer_t *rb) {
    rb->head = 0u;
    rb->tail = 0u;
}

// Number of frames currently available to read. Safe to call from either core.
// head and tail are free-running 32-bit counters; their unsigned difference is
// the fill level (valid as long as fill never exceeds 2^32, which it never can
// since it is bounded by RING_CAPACITY).
static inline uint32_t ring_count(const ring_buffer_t *rb) {
    return rb->head - rb->tail;
}

// Number of frames that can be written before the ring is full.
static inline uint32_t ring_space(const ring_buffer_t *rb) {
    return RING_CAPACITY - ring_count(rb);
}

// Producer side. Writes up to `n` frames from `src`; returns the count actually
// written (may be short if the ring is near full). Non-blocking, allocation-free.
static inline uint32_t ring_write(ring_buffer_t *rb, const frame_t *src,
                                  uint32_t n) {
    uint32_t space = ring_space(rb);
    if (n > space) n = space;

    uint32_t head = rb->head;
    for (uint32_t i = 0; i < n; i++) {
        rb->buf[(head + i) & RING_MASK] = src[i];
    }

    // Ensure all frame writes are visible before the consumer can observe the
    // advanced head index.
    __dmb();
    rb->head = head + n;
    return n;
}

// Consumer side. Reads up to `n` frames into `dst`; returns the count actually
// read (may be short if the ring is near empty). Non-blocking, allocation-free.
static inline uint32_t ring_read(ring_buffer_t *rb, frame_t *dst, uint32_t n) {
    uint32_t avail = ring_count(rb);
    if (n > avail) n = avail;

    uint32_t tail = rb->tail;
    for (uint32_t i = 0; i < n; i++) {
        dst[i] = rb->buf[(tail + i) & RING_MASK];
    }

    // Ensure all frame reads complete before the producer can observe the
    // advanced tail (and potentially overwrite those slots).
    __dmb();
    rb->tail = tail + n;
    return n;
}

#endif  // PICOMIX_RING_BUFFER_H
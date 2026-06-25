// SPDX-License-Identifier: MIT
// i2s_dac.c — I2S master output to the Pimoroni Pico Audio Pack (PCM5100A).
//
// Implemented against `pico_audio_i2s` (pico-extras) — the proven "easy path".
// That library owns the PIO I2S program, the clock divider, and the DMA + IRQ.
// Critically it produces *standard I2S* timing (one-BCLK data delay), which the
// PCM5100A on the Audio Pack requires (its FMT pin is hard-wired to I2S), so we
// do NOT hand-roll a PIO program here.
//
// Integration model: pico_audio_i2s drives DMA from its own IRQ, pulling
// already-filled buffers from a producer pool. It has no user callback hook, so
// we fill buffers ourselves via i2s_dac_task(), pumped from the Core 0 service
// loop. The pull is naturally paced by the I2S clock: take_audio_buffer() only
// returns a buffer once the DMA has drained (freed) it. Net effect matches the
// contract — audio_block_callback() runs once per block, paced by the DAC.
//
// Build: enabled when pico-extras is present (PICOMIX_HAVE_AUDIO_I2S, set in
// CMakeLists.txt). Without it, i2s_dac_init() fails loudly and points you at
// PICO_EXTRAS_PATH; the raw PIO+DMA alternative is outlined at the bottom.

#include "i2s_dac.h"

#include <stdio.h>

#ifdef PICOMIX_HAVE_AUDIO_I2S

#include "pico/audio_i2s.h"

// Number of blocks in flight. 3 gives the DMA one to play, one queued, and one
// for us to fill — enough slack that a slightly late pump doesn't underrun,
// while keeping output latency low (~3 * 2 ms = ~6 ms).
#define I2S_NUM_BUFFERS 3

// Struct (not _t) type names match the canonical pico-extras sine_wave example,
// which is the most version-portable spelling.
static struct audio_buffer_pool *s_pool;

// Audio format. NOTE: pico-extras field names drift between versions (older
// trees use `.format = AUDIO_BUFFER_FORMAT_PCM_S16`; some use `.pcm_format`).
// If this fails to compile, reconcile against your pico-extras audio.h — same
// caveat as the TinyUSB descriptors.
static audio_format_t s_audio_format = {
    .format = AUDIO_BUFFER_FORMAT_PCM_S16,
    .sample_freq = DAC_SAMPLE_RATE_HZ,
    .channel_count = AUDIO_NUM_CHANNELS,  // stereo
};

static struct audio_buffer_format s_producer_format = {
    .format = &s_audio_format,
    .sample_stride = AUDIO_NUM_CHANNELS * (AUDIO_BITS_PER_SAMPLE / 8),  // 4 bytes/frame
};

// Fill one freed buffer from the mixer. `dst` is interleaved S16 stereo, i.e.
// exactly our frame_t layout, so we hand the buffer straight to the callback.
static void fill_buffer(struct audio_buffer *buf) {
    uint32_t n = buf->max_sample_count;  // per-channel samples == stereo frames
    if (n > FRAMES_PER_BLOCK) n = FRAMES_PER_BLOCK;  // honor scratch-size contract
    frame_t *dst = (frame_t *)buf->buffer->bytes;
    audio_block_callback(dst, n);
    buf->sample_count = n;
}

int i2s_dac_init(void) {
    // Pool of stereo blocks we produce into; the I2S engine consumes them.
    s_pool = audio_new_producer_pool(&s_producer_format, I2S_NUM_BUFFERS,
                                     FRAMES_PER_BLOCK);
    if (!s_pool) {
        printf("i2s_dac_init: audio_new_producer_pool failed\n");
        return -1;
    }

    struct audio_i2s_config config = {
        .data_pin = I2S_DATA_PIN,             // GP9  = DATA
        .clock_pin_base = I2S_BCLK_BASE_PIN,  // GP10 = BCLK, GP11 = LRCLK
        .dma_channel = 0,
        .pio_sm = 0,
    };

    const audio_format_t *out = audio_i2s_setup(&s_audio_format, &config);
    if (!out) {
        printf("i2s_dac_init: audio_i2s_setup failed\n");
        return -1;
    }
    if (!audio_i2s_connect(s_pool)) {
        printf("i2s_dac_init: audio_i2s_connect failed\n");
        return -1;
    }

    // Prime every buffer with silence before enabling so the very first DMA
    // transfers are clean (bring-up step 1: silence end to end).
    for (int i = 0; i < I2S_NUM_BUFFERS; i++) {
        struct audio_buffer *buf = take_audio_buffer(s_pool, false);
        if (!buf) break;
        fill_buffer(buf);
        give_audio_buffer(s_pool, buf);
    }

    audio_i2s_set_enabled(true);
    printf("i2s_dac_init: I2S master up @ %u Hz (DATA=%d BCLK=%d LRCLK=%d)\n",
           DAC_SAMPLE_RATE_HZ, I2S_DATA_PIN, I2S_BCLK_BASE_PIN,
           I2S_BCLK_BASE_PIN + 1);
    return 0;
}

void i2s_dac_task(void) {
    // Drain every buffer the DMA has freed, refilling from the mixer. Looping
    // (rather than one-per-call) keeps the pool primed and output latency tight
    // even if the service loop is briefly delayed. Non-blocking: returns once no
    // free buffer remains.
    for (;;) {
        struct audio_buffer *buf = take_audio_buffer(s_pool, false);
        if (!buf) return;
        fill_buffer(buf);
        give_audio_buffer(s_pool, buf);
    }
}

#else  // !PICOMIX_HAVE_AUDIO_I2S

// ---------------------------------------------------------------------------
// Raw PIO + ping-pong DMA fallback — NOT IMPLEMENTED.
// ---------------------------------------------------------------------------
// pico-extras was not found at configure time. The easiest fix is to point the
// build at it:
//
//   export PICO_EXTRAS_PATH=/path/to/pico-extras
//   cmake -B build && cmake --build build
//
// To go without pico-extras, implement standard-I2S master here with a raw PIO
// program + ping-pong DMA whose completion IRQ calls audio_block_callback():
//   - PIO: 32 BCLK/frame, 16 bits/channel, MSB first, LRCLK low = left, with a
//     one-BCLK data delay (true I2S, NOT left-justified — the PCM5100A needs
//     it). The pico-extras `audio_i2s.pio` is a correct, BSD-licensed reference
//     to vendor here.
//   - DMA: two channels chained to each other, each transferring one block of
//     packed uint32 {left<<16 | right} words to the PIO TX FIFO; on each
//     channel's completion IRQ, reset its read address and refill its block via
//     audio_block_callback() + pack.
// This path is intentionally left unimplemented rather than shipping an
// unverified PIO program.

int i2s_dac_init(void) {
    printf("i2s_dac_init: pico-extras (pico_audio_i2s) not found — set "
           "PICO_EXTRAS_PATH, or implement the raw PIO+DMA path. See "
           "src/i2s_dac.c.\n");
    return -1;
}

void i2s_dac_task(void) {
    // No-op until the raw path exists.
}

#endif  // PICOMIX_HAVE_AUDIO_I2S
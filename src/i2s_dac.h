// SPDX-License-Identifier: MIT
// i2s_dac.h — I2S master output to the Pimoroni Pico Audio Pack (PCM5100A).
//
// The DAC is an I2S *slave*; the RP2350 generates BCLK/LRCLK and is the master
// timebase for the whole system. Pins are fixed by the Audio Pack:
//   GP9  = DATA, GP10 = BCLK, GP11 = LRCLK (clock base 10).
//
// Contract: once started, audio_block_callback(dst, n) is invoked once per
// block, paced by the I2S clock, asking for n = FRAMES_PER_BLOCK stereo frames
// each time. The callback must be allocation-free and non-blocking.
//
// Pacing detail: the implementation (pico_audio_i2s) drives DMA from its own
// IRQ but has no user callback hook, so buffers are filled by i2s_dac_task(),
// which the Core 0 service loop must pump. take_audio_buffer() only frees a
// buffer once the DMA has drained it, so the fill rate is still governed by the
// I2S clock — the callback runs once per block, no faster.

#ifndef PICOMIX_I2S_DAC_H
#define PICOMIX_I2S_DAC_H

#include <stdint.h>

#include "audio_config.h"

// I2S pin map (Pimoroni Pico Audio Pack PIM544).
#define I2S_DATA_PIN 9
#define I2S_BCLK_BASE_PIN 10  // BCLK on 10, LRCLK on 11 (consecutive, base 10)

// Initialise PIO + DMA I2S master at DAC_SAMPLE_RATE_HZ and begin clocking out
// audio. After this returns, audio_block_callback() is invoked from DMA/IRQ
// context for every block. Returns 0 on success.
int i2s_dac_init(void);

// Pump: fill any I2S blocks the DAC has drained (runs audio_block_callback).
// Call frequently from the Core 0 service loop. Non-blocking.
void i2s_dac_task(void);

// Provided by main.c. Fills `dst` with `n` mixed stereo frames. Called from the
// I2S DMA completion context — keep it short, allocation-free, non-blocking.
void audio_block_callback(frame_t *dst, uint32_t n);

#endif  // PICOMIX_I2S_DAC_H
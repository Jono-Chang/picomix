// i2s_dac.h — I2S master output to the Pimoroni Pico Audio Pack (PCM5100A).
//
// The DAC is an I2S *slave*; the RP2350 generates BCLK/LRCLK and is the master
// timebase for the whole system. Pins are fixed by the Audio Pack:
//   GP9  = DATA, GP10 = BCLK, GP11 = LRCLK (clock base 10).
//
// Contract: once started, the I2S engine calls audio_block_callback(dst, n)
// forever, paced by the I2S clock, asking for n = FRAMES_PER_BLOCK stereo
// frames each time. The callback must be allocation-free and non-blocking.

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

// Provided by main.c. Fills `dst` with `n` mixed stereo frames. Called from the
// I2S DMA completion context — keep it short, allocation-free, non-blocking.
void audio_block_callback(frame_t *dst, uint32_t n);

#endif  // PICOMIX_I2S_DAC_H

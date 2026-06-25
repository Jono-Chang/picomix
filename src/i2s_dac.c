// i2s_dac.c — I2S master output. STUB.
//
// Two viable implementations; pick one during bring-up:
//
//  (A) EASY PATH — pico_audio_i2s (pico-extras). Configure a producer pool of
//      stereo 16-bit buffers, set the I2S config to DATA=GP9, BCLK base=GP10
//      (LRCLK=GP11), 48 kHz, and feed buffers from audio_block_callback(). This
//      handles PIO + DMA + clock divider for you. Wire this first.
//
//  (B) RAW PATH — hand-written PIO I2S program + ping-pong DMA. More work, more
//      control over latency. Use only if pico_audio_i2s gets in the way.
//
// Either way the CONTRACT is the same: after i2s_dac_init() returns 0, the
// engine must call audio_block_callback(dst, FRAMES_PER_BLOCK) forever, paced by
// the I2S clock, and ship the returned frames to the DAC.

#include "i2s_dac.h"

#include <stdio.h>

#include "hardware/clocks.h"
// TODO(easy path): #include "pico/audio_i2s.h"   // from pico-extras
// TODO(raw path):  #include "hardware/pio.h"
//                  #include "hardware/dma.h"
//                  #include "i2s.pio.h"           // generated from i2s.pio

// ---------------------------------------------------------------------------
// Easy-path sketch (pico_audio_i2s)
// ---------------------------------------------------------------------------
// static audio_buffer_pool_t *s_pool;
//
// static void on_dma_complete(void) {
//     audio_buffer_t *buf = take_audio_buffer(s_pool, false);
//     if (!buf) return;
//     frame_t *dst = (frame_t *)buf->buffer->bytes;
//     audio_block_callback(dst, FRAMES_PER_BLOCK);
//     buf->sample_count = FRAMES_PER_BLOCK;
//     give_audio_buffer(s_pool, buf);
// }

int i2s_dac_init(void) {
    // TODO: configure I2S master at DAC_SAMPLE_RATE_HZ on pins:
    //   DATA = I2S_DATA_PIN (GP9)
    //   BCLK = I2S_BCLK_BASE_PIN (GP10), LRCLK = GP11 (consecutive)
    //
    // Easy path outline:
    //   audio_format_t fmt = { .sample_freq = DAC_SAMPLE_RATE_HZ,
    //                          .format = AUDIO_BUFFER_FORMAT_PCM_S16,
    //                          .channel_count = AUDIO_NUM_CHANNELS };
    //   audio_i2s_config_t cfg = { .data_pin = I2S_DATA_PIN,
    //                              .clock_pin_base = I2S_BCLK_BASE_PIN,
    //                              .dma_channel = ..., .pio_sm = ... };
    //   s_pool = audio_new_producer_pool(&producer_fmt, 3, FRAMES_PER_BLOCK);
    //   const audio_format_t *out = audio_i2s_setup(&fmt, &cfg);
    //   audio_i2s_connect(s_pool);
    //   audio_i2s_set_enabled(true);
    //   // prime the pool by pulling the first blocks via audio_block_callback()
    //
    // Until implemented, fail loudly so bring-up step 1 (silence end-to-end)
    // surfaces immediately rather than producing a silent no-op.
    printf("i2s_dac_init: STUB — implement PIO+DMA I2S master (pins 9/10/11)\n");
    return -1;  // TODO: return 0 once the engine is actually clocking.
}

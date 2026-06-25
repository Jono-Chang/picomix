// audio_config.h — global audio constants, types, and pin map for picomix.
//
// Single source of truth for sample rates, block sizes, ring capacity, and the
// I2S pin assignment. Everything in the firmware reconciles to the DAC clock
// (see README "Clocking model"), so the numbers here define the master timebase.

#ifndef PICOMIX_AUDIO_CONFIG_H
#define PICOMIX_AUDIO_CONFIG_H

#include <stdint.h>

// ---------------------------------------------------------------------------
// Sample rates (Hz)
// ---------------------------------------------------------------------------
// The DAC is the master clock. USB is steered to the DAC rate via the UAC
// asynchronous feedback endpoint; Bluetooth/SBC arrives at 44100 and is
// resampled up to the DAC rate on Core 1.
#define DAC_SAMPLE_RATE_HZ 48000u  // master timebase
#define USB_SAMPLE_RATE_HZ 48000u  // host nominal; trimmed by feedback (ppm only)
#define BT_SAMPLE_RATE_HZ 44100u   // SBC native; real 44100->48000 resample

// ---------------------------------------------------------------------------
// Channel / sample format
// ---------------------------------------------------------------------------
// Stereo, 16-bit throughout the whole pipeline.
#define AUDIO_NUM_CHANNELS 2
#define AUDIO_BITS_PER_SAMPLE 16

typedef int16_t sample_t;  // one channel sample

// One stereo frame (interleaved L/R). This is the unit the ring buffer, mixer,
// resampler, and I2S callback all operate on.
typedef struct {
    sample_t l;
    sample_t r;
} frame_t;

// ---------------------------------------------------------------------------
// Block sizing
// ---------------------------------------------------------------------------
// The I2S DMA callback hands us one block at a time. ~2 ms @ 48 kHz keeps the
// USB path tight while staying large enough that per-block overhead is small.
//   48000 * 0.002 = 96 frames.
#define FRAMES_PER_BLOCK 96u  // ~2 ms @ 48 kHz

// ---------------------------------------------------------------------------
// Inter-core ring buffer (Core 1 BT producer -> Core 0 consumer)
// ---------------------------------------------------------------------------
// Capacity MUST be a power of two (ring_buffer.h masks indices). ~20 ms of
// slack absorbs SBC frame jitter and the resampler's bursty output.
//   48000 * 0.020 = 960 frames -> round up to 1024 (power of two).
#define RING_CAPACITY_FRAMES 1024u  // ~21 ms @ 48 kHz, power of two

// Target steady-state fill for the BT ring. The resampler control loop steers
// the ring toward this level: it IS the cross-core feedback signal. Half-full
// gives equal headroom against underrun and overrun.
#define RING_TARGET_FILL (RING_CAPACITY_FRAMES / 2u)  // 512 frames (~10 ms)

#endif  // PICOMIX_AUDIO_CONFIG_H

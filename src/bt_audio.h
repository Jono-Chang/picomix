// bt_audio.h — Classic Bluetooth A2DP sink (runs on Core 1).
//
// Core 1 owns the radio: it brings up cyw43_arch (BTstack-enabled), initialises
// L2CAP and the A2DP sink + SBC decoder, and runs the BTstack run loop. Decoded
// PCM (44100 Hz) is resampled to the DAC rate and pushed into the global
// inter-core ring g_bt_ring, which Core 0 drains.
//
// HARD RULE: every cyw43/BTstack call stays on Core 1. Only g_bt_ring crosses
// cores. Do not touch the radio or BTstack from Core 0.

#ifndef PICOMIX_BT_AUDIO_H
#define PICOMIX_BT_AUDIO_H

#include "ring_buffer.h"

// The one and only object shared between cores: BT (Core 1, producer) ->
// audio output (Core 0, consumer). Defined in bt_audio.c.
extern ring_buffer_t g_bt_ring;

// Core 1 entry point. Pass to multicore_launch_core1(). Never returns: it runs
// the BTstack run loop. All radio/BTstack setup happens inside, on this core.
void bt_audio_core1_main(void);

// Pairing/connection state (Core 0 reads it for the health log + LED).
//   0 = reconnecting/idle, 1 = pairing (discoverable), 2 = connected.
int bt_audio_state(void);

// Set the onboard CYW43 LED. Threadsafe to call from Core 0 (the periodic LED
// blink is driven from Core 0's loop, since Core 1 timers are unreliable here).
void bt_audio_set_led(int on);

#endif  // PICOMIX_BT_AUDIO_H

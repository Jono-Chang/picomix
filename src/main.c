// main.c — picomix Core 0: USB sink + live mixer + I2S output, plus Core 1 launch.
//
// Core 0 owns the output clock domain (the DAC is the master timebase):
//   - brings up USB (UAC2 speaker) and the I2S DAC,
//   - the I2S engine calls audio_block_callback() forever to pull mixed audio,
//   - the service loop runs the USB task, updates the USB feedback value, and
//     emits a 1 Hz RTT health log.
// Core 1 owns Bluetooth (see bt_audio.c) and only ever hands frames across via
// g_bt_ring.
//
// Logging is RTT-only (configured in CMakeLists.txt); USB serial is disabled so
// it can't conflict with the UAC interface.

#include <stdio.h>

#include "pico/flash.h"  // flash_safe_execute_core_init
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "audio_config.h"
#include "bt_audio.h"
#include "i2s_dac.h"
#include "mixer.h"
#include "ring_buffer.h"
#include "usb_audio.h"

// ---------------------------------------------------------------------------
// Audio output callback (I2S DMA context)
// ---------------------------------------------------------------------------
// BT jitter-buffer state: true = holding output silent while the ring fills to
// RING_TARGET_FILL. File-scope so the health log can report it. Written only by
// audio_block_callback (single I2S context); read for logging is advisory.
static volatile bool g_bt_priming = true;

// Pull USB stream A and the BT ring, pad short reads with silence, and mix.
// Allocation-free and non-blocking: scratch buffers are static (this callback is
// only ever entered from the single I2S DMA/IRQ context, never re-entrantly).
void audio_block_callback(frame_t *dst, uint32_t n) {
    static frame_t usb_buf[FRAMES_PER_BLOCK];
    static frame_t bt_buf[FRAMES_PER_BLOCK];

    if (n > FRAMES_PER_BLOCK) n = FRAMES_PER_BLOCK;  // contract guard

    // Stream A: USB host audio. Pad any shortfall with silence so a starved USB
    // path produces gaps, not stale data.
    uint32_t got_usb = usb_audio_read(usb_buf, n);
    for (uint32_t i = got_usb; i < n; i++) {
        usb_buf[i].l = 0;
        usb_buf[i].r = 0;
    }

    // Stream B: Bluetooth, already resampled to the DAC rate by Core 1.
    //
    // Jitter-buffer prime gate. A2DP arrives in bursts, and nothing else builds
    // the ring up to a cushion (the resampler control loop only trims rate, far
    // too weakly to acquire depth). So gate playback on fill: stay silent until
    // the ring reaches RING_TARGET_FILL, then play; on any underrun, re-prime to
    // rebuild the cushion. This turns sporadic burst gaps (which sound robotic)
    // into a single brief silence while re-priming. BT latency rises by ~the
    // target depth (~42 ms), which is fine — BT is allowed to lag.
    uint32_t got_bt = 0;
    if (g_bt_priming) {
        if (ring_count(&g_bt_ring) >= RING_TARGET_FILL) g_bt_priming = false;
    }
    if (!g_bt_priming) {
        got_bt = ring_read(&g_bt_ring, bt_buf, n);
        if (got_bt < n) g_bt_priming = true;  // underran the cushion; rebuild it
    }
    for (uint32_t i = got_bt; i < n; i++) {
        bt_buf[i].l = 0;
        bt_buf[i].r = 0;
    }

    // Live sum (saturating). Both buffers are always valid here, so pass both.
    mix_frames(dst, usb_buf, bt_buf, n);
}

// ---------------------------------------------------------------------------
// 1 Hz RTT health log
// ---------------------------------------------------------------------------
// Watching usb_fifo and bt_ring confirms each clock-recovery loop is stable
// before you trust the mix (see README bring-up order). bt_ring should hover
// near RING_TARGET_FILL; usb_fifo should hold roughly steady.
static void health_log(void) {
    uint32_t usb_fifo = usb_audio_fifo_level();
    uint32_t bt_ring = ring_count(&g_bt_ring);
    static const char *bt_state_str[] = {"recon", "pair", "conn"};
    int bt_state = bt_audio_state();
    printf("usb[conn=%d mnt=%d alt=%d] usb_fifo=%lu bt[%s ring=%lu prime=%d] "
           "(target=%u)\n",
           usb_audio_connected(), usb_audio_mounted(), usb_audio_streaming(),
           (unsigned long)usb_fifo, bt_state_str[bt_state], (unsigned long)bt_ring,
           (int)g_bt_priming, RING_TARGET_FILL);
}

int main(void) {
    // RTT stdio (UART and USB stdio are disabled in CMakeLists.txt).
    stdio_init_all();
    printf("picomix booting...\n");

    // Register Core 0 as a flash lockout victim so Core 1 can safely write the
    // Bluetooth link-key store (flash_safe_execute parks this core during the
    // erase/program). Must be called before Core 1 ever writes flash; it only
    // does so at pairing time. Without this, the bonding write would fail/assert.
    if (!flash_safe_execute_core_init()) {
        printf("WARN: flash_safe_execute_core_init failed — BT bonding may not "
               "persist\n");
    }

    // Bring up Core 1 (Bluetooth) first so the radio is initialising while we
    // set up USB + I2S. g_bt_ring is initialised in bt_audio.c before launch
    // logic touches it; init it here too for determinism before Core 1 runs.
    ring_init(&g_bt_ring);
    multicore_launch_core1(bt_audio_core1_main);

    // USB before I2S: enumerate the sound card, then start the master clock that
    // drives audio_block_callback().
    usb_audio_init();
    if (i2s_dac_init() != 0) {
        printf("FATAL: i2s_dac_init failed\n");
        while (true) {
            tight_loop_contents();
        }
    }

    printf("picomix running (DAC=%u USB=%u BT=%u)\n", DAC_SAMPLE_RATE_HZ,
           USB_SAMPLE_RATE_HZ, BT_SAMPLE_RATE_HZ);

    absolute_time_t next_log = make_timeout_time_ms(1000);
    absolute_time_t next_led = make_timeout_time_ms(0);
    bool led_on = false;
    while (true) {
        // Service USB as often as possible to keep the host->device path tight.
        usb_audio_task();

        // Refill any I2S blocks the DAC has drained (runs audio_block_callback;
        // paced by the I2S clock — see i2s_dac.h). Non-blocking.
        i2s_dac_task();

        // TODO: steer the host send rate to the DAC clock. Keep this isolated
        // (see usb_audio_update_feedback) — TinyUSB feedback is finicky on
        // RP2350 and usually needs hand-tuning.
        usb_audio_update_feedback();

        // BT status LED (driven here because Core 1 timers are unreliable under
        // cyw43 threadsafe_background): solid when a phone is connected for
        // audio, otherwise blink while idle/waiting/discoverable.
        if (absolute_time_diff_us(get_absolute_time(), next_led) <= 0) {
            bool connected = (bt_audio_state() == 2 /* BT_CONNECTED */);
            led_on = connected ? true : !led_on;
            bt_audio_set_led(led_on);
            next_led = make_timeout_time_ms(connected ? 500 : 250);  // ~2 Hz blink
        }

        if (absolute_time_diff_us(get_absolute_time(), next_log) <= 0) {
            health_log();
            next_log = make_timeout_time_ms(1000);
        }
    }
    return 0;
}

// bt_audio.c — Classic Bluetooth A2DP sink on Core 1. STUB.
//
// Model on the pico-examples / BTstack `a2dp_sink_demo`. Flow:
//   cyw43_arch_init (BTstack-enabled)
//     -> l2cap_init
//     -> a2dp_sink_init + register endpoint (SBC)
//     -> (optional) avrcp for transport controls
//     -> btstack_run_loop_execute()   [never returns]
//
// On each decoded PCM chunk (44100 Hz, stereo 16-bit):
//   1) resampler_track_fill(&s_rs, ring_count(&g_bt_ring))   // steer to target
//   2) resampler_process(...)  44100 -> DAC_SAMPLE_RATE_HZ
//   3) ring_write(&g_bt_ring, ...)                           // hand to Core 0
//
// HARD RULE: all cyw43/BTstack calls stay on THIS core. Only g_bt_ring crosses
// cores. Core 0 must never call into here or into the radio.

#include "bt_audio.h"

#include <stdio.h>

#include "pico/stdlib.h"  // tight_loop_contents

#include "audio_config.h"
#include "resampler.h"
#include "ring_buffer.h"

// TODO: BTstack / cyw43 includes (model on a2dp_sink_demo):
//   #include "pico/cyw43_arch.h"
//   #include "btstack.h"
//   #include "classic/a2dp_sink.h"
//   #include "classic/avrcp.h"
//   #include "btstack_sbc.h"

// The single cross-core object (Core 1 producer -> Core 0 consumer).
ring_buffer_t g_bt_ring;

// Resampler state lives on Core 1 only.
static resampler_t s_rs;

// Scratch for resampler output before it goes into the ring. Sized for a
// generous SBC frame's worth of upsampled output.
#define BT_RESAMPLE_OUT_MAX 1024u
static frame_t s_out[BT_RESAMPLE_OUT_MAX];

// ---------------------------------------------------------------------------
// PCM sink — call this from the A2DP/SBC decode handler with decoded frames.
// ---------------------------------------------------------------------------
// `in` is `in_frames` stereo 16-bit frames at BT_SAMPLE_RATE_HZ. This is the
// ONLY function that should touch the resampler and g_bt_ring.
static void bt_on_pcm(const frame_t *in, uint32_t in_frames) {
    // 1) Steer the resampler from the ring fill BEFORE producing more. The ring
    //    level is the cross-core feedback signal (no explicit clock messaging).
    resampler_track_fill(&s_rs, ring_count(&g_bt_ring));

    // 2) Resample 44100 -> DAC rate, draining the whole input chunk. The
    //    resampler keeps its own history, so consume in a loop until the input
    //    is exhausted (output may exceed one s_out batch for large chunks).
    uint32_t off = 0;
    while (off < in_frames) {
        uint32_t consumed = 0;
        uint32_t produced = resampler_process(&s_rs, in + off, in_frames - off,
                                              s_out, BT_RESAMPLE_OUT_MAX,
                                              &consumed);
        // 3) Push to the ring. On overflow we drop the tail of this batch:
        //    BT is allowed to lag, and we must never block the run loop.
        if (produced > 0) {
            ring_write(&g_bt_ring, s_out, produced);
        }
        if (consumed == 0) break;  // no forward progress possible; avoid spin
        off += consumed;
    }
}

// ---------------------------------------------------------------------------
// BTstack A2DP/SBC glue — STUB. Copy structure from a2dp_sink_demo.
// ---------------------------------------------------------------------------
// static btstack_packet_callback_registration_t hci_cb;
// static uint8_t sdp_buf[...];
// static btstack_sbc_decoder_state_t sbc_state;
//
// static void sbc_pcm_handler(int16_t *pcm, int num_samples, int num_ch,
//                             int sample_rate, void *ctx) {
//     // num_samples is per channel; pack into frame_t and call bt_on_pcm().
//     bt_on_pcm((const frame_t *)pcm, (uint32_t)num_samples);
// }
//
// static void a2dp_packet_handler(...) {
//     // handle MEDIA / stream start/stop; feed SBC payloads to the decoder.
// }

void bt_audio_core1_main(void) {
    // Ring must be empty before we start producing. (main.c also inits it
    // before launch; doing it here keeps Core 1 self-contained.)
    ring_init(&g_bt_ring);
    resampler_init(&s_rs, BT_SAMPLE_RATE_HZ, DAC_SAMPLE_RATE_HZ);

    // Reference the PCM sink so the stub compiles without -Wunused warnings;
    // remove once the SBC decode handler calls it for real.
    (void)bt_on_pcm;

    printf("bt_audio (core1): STUB — bring up cyw43+BTstack A2DP sink here\n");

    // TODO: real bring-up (a2dp_sink_demo):
    //   if (cyw43_arch_init()) { printf("cyw43 init failed\n"); return; }
    //   l2cap_init();
    //   sdp_init();
    //   a2dp_sink_init();
    //   a2dp_sink_register_packet_handler(a2dp_packet_handler);
    //   a2dp_sink_create_stream_endpoint(AVDTP_AUDIO, AVDTP_CODEC_SBC, ...);
    //   // optional: avrcp_init / avrcp_controller for play/pause metadata
    //   btstack_sbc_decoder_init(&sbc_state, SBC_MODE_STANDARD, sbc_pcm_handler, NULL);
    //   gap_set_local_name("picomix");
    //   gap_discoverable_control(1);
    //   hci_power_control(HCI_POWER_ON);
    //   btstack_run_loop_execute();   // never returns
    //
    // Until then, idle so Core 0 sees an empty-but-stable bt_ring (bring-up
    // step 1: silence end to end).
    while (true) {
        tight_loop_contents();
    }
}

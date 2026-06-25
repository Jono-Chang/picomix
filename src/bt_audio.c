// SPDX-License-Identifier: MIT
// bt_audio.c — Classic Bluetooth A2DP sink on Core 1.
//
// MODELED ON the pico-examples / BTstack `a2dp_sink_demo`. Flow:
//   cyw43_arch_init (BTstack-enabled)
//     -> l2cap_init -> sdp_init -> a2dp_sink_init + SBC endpoint
//     -> (optional) avrcp -> hci_power_control(ON) -> btstack_run_loop_execute()
//
// On each decoded PCM chunk (44100 Hz, stereo 16-bit):
//   1) resampler_track_fill(&s_rs, ring_count(&g_bt_ring))   // steer to target
//   2) resampler_process(...)  44100 -> DAC_SAMPLE_RATE_HZ
//   3) ring_write(&g_bt_ring, ...)                           // hand to Core 0
//
// HARD RULE: all cyw43/BTstack calls stay on THIS core. Only g_bt_ring crosses
// cores. Core 0 must never call into here or into the radio.
//
// VERIFY against your BTstack version. The A2DP-sink / AVDTP / SDP API is fairly
// stable, but the SBC DECODER API drifts: recent BTstack uses the bluedroid
// "instance" form (used below); older trees use btstack_sbc_decoder_init() +
// btstack_sbc_decoder_process_data(). The older alternative is noted inline.

#include "bt_audio.h"

#include <stdio.h>
#include <string.h>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"  // tight_loop_contents

#include "btstack.h"
#include "btstack_tlv.h"
#include "classic/btstack_link_key_db_tlv.h"
#include "btstack_tlv_flash_bank.h"
#include "pico/btstack_flash_bank.h"  // pico_flash_bank_instance

#include "audio_config.h"
#include "resampler.h"
#include "ring_buffer.h"

// The single cross-core object (Core 1 producer -> Core 0 consumer).
ring_buffer_t g_bt_ring;

// Resampler state lives on Core 1 only.
static resampler_t s_rs;
static uint32_t s_rs_in_rate = BT_SAMPLE_RATE_HZ;  // current input rate

// Persistent bonding store (link keys) — survives power cycles so a paired
// phone auto-reconnects without re-pairing. Backed by a reserved flash bank at
// the top of flash; writes happen only at pairing time (see flash note in main).
static btstack_tlv_flash_bank_t s_tlv_context;

// ---------------------------------------------------------------------------
// Pairing/connection state machine (Core 1), fully event-driven.
// ---------------------------------------------------------------------------
//   controller ready -> reconnect to a bonded phone (or pair if none)
//   stream established -> CONNECTED (hidden); disconnect -> back to idle
//   idle (RECONNECTING/PAIRING) = connectable + discoverable, so the bonded
//   phone reconnects on its own AND a new phone can pair.
// No Core 1 timers/loops: BTstack run-loop timers aren't serviced on schedule
// here, and sleep_ms / wait-for-work loops deadlock the alarm pool. Everything
// runs from BTstack event callbacks (the reliable worker context).
typedef enum { BT_RECONNECTING, BT_PAIRING, BT_CONNECTED } bt_state_t;
static volatile bt_state_t s_state = BT_RECONNECTING;

int bt_audio_state(void) { return (int)s_state; }

// NOTE: no onboard-LED status indicator. The Pico 2 W's LED hangs off the CYW43
// radio, and driving it (cyw43_arch_gpio_put) exercises the async-context/alarm
// machinery, which deadlocks in this configuration (cyw43 on Core 1, default
// alarm pool on Core 0, real-time audio on Core 0): Core 1 faults while holding
// the alarm-pool spinlock and Core 0 then hangs in alarm_pool_irq_handler. The
// data path is unaffected. For a status LED, use an external LED on a spare
// RP2350 GPIO driven with gpio_put (no radio involved) — see README.

// State transitions, all driven by BTstack events (worker context, lock held).
static void bt_enter_reconnecting(void);
static void bt_enter_pairing(void);
static void bt_enter_connected(void);
static void bt_on_disconnect(void);

// Scratch for resampler output before it goes into the ring. Sized for a
// generous SBC frame's worth of upsampled output.
#define BT_RESAMPLE_OUT_MAX 1024u
static frame_t s_out[BT_RESAMPLE_OUT_MAX];

// ---------------------------------------------------------------------------
// PCM sink — the ONLY function that touches the resampler and g_bt_ring.
// ---------------------------------------------------------------------------
// `in` is `in_frames` stereo 16-bit frames at the SBC stream rate.
static void bt_on_pcm(const frame_t *in, uint32_t in_frames) {
    // 1) Steer the resampler from the ring fill BEFORE producing more. The ring
    //    level is the cross-core feedback signal (no explicit clock messaging).
    resampler_track_fill(&s_rs, ring_count(&g_bt_ring));

    // 2) Resample to the DAC rate, draining the whole input chunk. The resampler
    //    keeps its own history, so loop until the input is exhausted (output may
    //    exceed one s_out batch for large chunks).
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

// ===========================================================================
// BTstack A2DP sink + SBC decode. VERIFY SIGNATURES against your BTstack.
// ===========================================================================

#define NUM_CHANNELS 2
#define BD_NAME "picomix 00:00:00:00:00:00"

static btstack_packet_callback_registration_t s_hci_event_callback_registration;

// SDP service record buffers.
static uint8_t s_sdp_avdtp_sink_service_buffer[150];
static uint8_t s_sdp_avrcp_controller_service_buffer[200];
static uint8_t s_device_id_sdp_service_buffer[100];

// A2DP / AVDTP stream endpoint + SBC capabilities (44.1 kHz, stereo).
static uint8_t s_sbc_codec_capabilities[] = {
    (AVDTP_SBC_44100 << 4) | AVDTP_SBC_STEREO,
    0xFF,  // all block lengths / subbands / allocation methods
    2,     // min bitpool
    53,    // max bitpool
};
static uint8_t s_sbc_codec_configuration[4];  // negotiated config written here
static avdtp_stream_endpoint_t *s_local_stream_endpoint;
static uint16_t s_a2dp_cid;
static uint8_t s_a2dp_local_seid;

// --- SBC decoder (recent bluedroid instance API) ---------------------------
// OLDER BTstack alternative:
//   static btstack_sbc_decoder_state_t s_sbc_state;
//   btstack_sbc_decoder_init(&s_sbc_state, SBC_MODE_STANDARD, handle_pcm_data, NULL);
//   btstack_sbc_decoder_process_data(&s_sbc_state, 0, payload, len);
static const btstack_sbc_decoder_t *s_sbc_decoder;
static btstack_sbc_decoder_bluedroid_t s_sbc_decoder_context;

// Decoder PCM callback. `data` is interleaved int16; num_audio_frames is the
// per-channel frame count. Adapt to bt_on_pcm (which wants stereo frame_t).
static void handle_pcm_data(int16_t *data, int num_audio_frames, int num_channels,
                            int sample_rate, void *context) {
    (void)context;

    // Reconfigure the resampler if the stream rate changed (e.g. a 48 kHz SBC
    // source). Keeps pitch correct without touching the control loop.
    if ((uint32_t)sample_rate != s_rs_in_rate) {
        s_rs_in_rate = (uint32_t)sample_rate;
        resampler_init(&s_rs, s_rs_in_rate, DAC_SAMPLE_RATE_HZ);
    }

    if (num_channels == NUM_CHANNELS) {
        // Interleaved L/R already matches frame_t layout — hand it straight over.
        bt_on_pcm((const frame_t *)data, (uint32_t)num_audio_frames);
    } else if (num_channels == 1) {
        // Mono SBC: duplicate to both channels in small batches.
        static frame_t mono_buf[256];
        int i = 0;
        while (i < num_audio_frames) {
            uint32_t n = 0;
            while (i < num_audio_frames && n < (uint32_t)(sizeof(mono_buf) /
                                                          sizeof(mono_buf[0]))) {
                mono_buf[n].l = data[i];
                mono_buf[n].r = data[i];
                n++;
                i++;
            }
            bt_on_pcm(mono_buf, n);
        }
    }
}

// Incoming A2DP media (SBC) payload. Strip the AVDTP/RTP media header, then feed
// the SBC frames to the decoder, which calls handle_pcm_data() per decoded block.
static void handle_l2cap_media_data_packet(uint8_t seid, uint8_t *packet,
                                           uint16_t size) {
    (void)seid;
    int pos = 0;
    if (size < 13) return;  // RTP (12) + SBC (1) header minimum

    // RTP header: skip 12 bytes (we don't need timestamps/SSRC here). BTstack's
    // demo parses CSRC count for variable length; fixed 12 covers the common
    // A2DP case. VERIFY if you see decode glitches.
    pos += 12;

    // SBC media payload header (1 byte): low 4 bits = number of SBC frames.
    // (fragmentation bits in the high nibble are not handled here.)
    // uint8_t num_frames = packet[pos] & 0x0f;
    pos += 1;

    if (pos >= size) return;
    // NEW API: decode the whole remaining payload; the decoder emits PCM via
    // handle_pcm_data. OLD API: btstack_sbc_decoder_process_data(&s_sbc_state, 0,
    //                                                    packet + pos, size - pos);
    s_sbc_decoder->decode_signed_16(&s_sbc_decoder_context, 0, packet + pos,
                                    size - pos);
}

// A2DP sink + HCI events.
static void a2dp_sink_packet_handler(uint8_t packet_type, uint16_t channel,
                                     uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
        case BTSTACK_EVENT_STATE:
            // Controller ready: reconnect to a bonded phone (or pair if none).
            // Event-driven (runs in the BTstack worker, the reliable context).
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
                bt_enter_reconnecting();
            }
            break;
        case HCI_EVENT_PIN_CODE_REQUEST: {
            bd_addr_t addr;
            hci_event_pin_code_request_get_bd_addr(packet, addr);
            gap_pin_code_response(addr, "0000");
            break;
        }
        case HCI_EVENT_DISCONNECTION_COMPLETE:
            bt_on_disconnect();  // back to discoverable/idle
            break;
        default:
            break;
    }

    if (hci_event_packet_get_type(packet) != HCI_EVENT_A2DP_META) return;

    switch (hci_event_a2dp_meta_get_subevent_code(packet)) {
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CONFIGURATION: {
            // Configure the SBC decoder from the negotiated media format.
            uint8_t status =
                a2dp_subevent_signaling_media_codec_sbc_configuration_get_reconfigure(
                    packet);
            (void)status;
            // NEW API: (re)configure the decoder instance. Mode standard for A2DP.
            s_sbc_decoder->configure(&s_sbc_decoder_context, SBC_MODE_STANDARD,
                                     handle_pcm_data, NULL);
            printf("bt: SBC configured (%u Hz)\n",
                   a2dp_subevent_signaling_media_codec_sbc_configuration_get_sampling_frequency(
                       packet));
            break;
        }
        case A2DP_SUBEVENT_STREAM_ESTABLISHED:
            s_a2dp_cid = a2dp_subevent_stream_established_get_a2dp_cid(packet);
            bt_enter_connected();  // LED solid, stop discoverable + reconnect timer
            printf("bt: stream established (cid 0x%04x)\n", s_a2dp_cid);
            break;
        case A2DP_SUBEVENT_STREAM_STARTED:
            printf("bt: stream started\n");
            break;
        case A2DP_SUBEVENT_STREAM_SUSPENDED:
            printf("bt: stream suspended\n");
            break;
        case A2DP_SUBEVENT_STREAM_RELEASED:
            printf("bt: stream released\n");
            ring_init(&g_bt_ring);  // drop buffered audio; next stream starts clean
            bt_on_disconnect();
            break;
        default:
            break;
    }
}

// --- pairing/connection state machine ---------------------------------------
// All transitions must run with the async-context lock held (service loop's
// locked region, or a BTstack callback context which already holds it).

// Find a bonded device to reconnect to. Returns true and fills `out` with the
// first stored link-key address (the common single-phone case). Multi-device
// "most recently connected" tracking is a future enhancement.
static bool bt_get_bonded_device(bd_addr_t out) {
    btstack_link_key_iterator_t it;
    if (!gap_link_key_iterator_init(&it)) return false;
    bd_addr_t addr;
    link_key_t key;
    link_key_type_t type;
    bool found = false;
    if (gap_link_key_iterator_get_next(&it, addr, key, &type)) {
        memcpy(out, addr, sizeof(bd_addr_t));
        found = true;
    }
    gap_link_key_iterator_done(&it);
    return found;
}

// Idle = not connected: discoverable (a new phone can pair) AND connectable (the
// bonded phone reconnects on its own). LED off.
static void bt_enter_pairing(void) {
    s_state = BT_PAIRING;
    gap_discoverable_control(1);
    printf("bt: idle — discoverable as \"picomix\"\n");
}

// Best-effort active reconnect to the bonded phone; stay discoverable either way
// (passive reconnect + new pairing both work). If nothing is bonded, just pair.
static void bt_enter_reconnecting(void) {
    bd_addr_t addr;
    if (!bt_get_bonded_device(addr)) {
        bt_enter_pairing();  // nothing bonded yet → first-run pairing
        return;
    }
    s_state = BT_RECONNECTING;
    gap_discoverable_control(1);
    printf("bt: reconnecting to %s ...\n", bd_addr_to_str(addr));
    uint16_t cid;
    a2dp_sink_establish_stream(addr, &cid);
}

static void bt_enter_connected(void) {
    s_state = BT_CONNECTED;
    gap_discoverable_control(0);  // hide while a phone is connected
}

// A connection dropped: back to idle (discoverable, trying to reconnect).
static void bt_on_disconnect(void) {
    bt_enter_reconnecting();
}

// Wire up the flash-backed link-key store so bonds survive power cycles. Call
// after cyw43_arch_init() (HCI exists) and before hci_power_control(ON).
static void bt_setup_persistent_bonding(void) {
    const hal_flash_bank_t *flash = pico_flash_bank_instance();
    const btstack_tlv_t *tlv =
        btstack_tlv_flash_bank_init_instance(&s_tlv_context, flash, NULL);
    btstack_tlv_set_instance(tlv, &s_tlv_context);
    hci_set_link_key_db(btstack_link_key_db_tlv_get_instance(tlv, &s_tlv_context));
}

void bt_audio_core1_main(void) {
    // Ring must be empty before we start producing. (main.c also inits it before
    // launch; doing it here keeps Core 1 self-contained.)
    ring_init(&g_bt_ring);
    resampler_init(&s_rs, BT_SAMPLE_RATE_HZ, DAC_SAMPLE_RATE_HZ);
    s_rs_in_rate = BT_SAMPLE_RATE_HZ;

    // cyw43 radio (BTstack-enabled). MUST run on this core; all subsequent
    // BTstack calls stay here too.
    if (cyw43_arch_init()) {
        printf("bt: cyw43_arch_init failed\n");
        return;
    }

    // Persist link keys to flash so a paired phone reconnects after a power
    // cycle without re-pairing. (HCI is up after cyw43_arch_init.)
    bt_setup_persistent_bonding();

    l2cap_init();
    sdp_init();

    // SBC decoder instance (recent API). OLD API: see note near s_sbc_decoder.
    s_sbc_decoder = btstack_sbc_decoder_bluedroid_init_instance(&s_sbc_decoder_context);

    // A2DP sink + SBC stream endpoint.
    a2dp_sink_init();
    a2dp_sink_register_packet_handler(&a2dp_sink_packet_handler);
    a2dp_sink_register_media_handler(&handle_l2cap_media_data_packet);
    s_local_stream_endpoint = a2dp_sink_create_stream_endpoint(
        AVDTP_AUDIO, AVDTP_CODEC_SBC, s_sbc_codec_capabilities,
        sizeof(s_sbc_codec_capabilities), s_sbc_codec_configuration,
        sizeof(s_sbc_codec_configuration));
    if (!s_local_stream_endpoint) {
        printf("bt: failed to create stream endpoint\n");
        return;
    }
    s_a2dp_local_seid = avdtp_local_seid(s_local_stream_endpoint);
    (void)s_a2dp_local_seid;

    // SDP records so the phone can discover us as an A2DP sink (+ AVRCP ctrl).
    memset(s_sdp_avdtp_sink_service_buffer, 0, sizeof(s_sdp_avdtp_sink_service_buffer));
    a2dp_sink_create_sdp_record(s_sdp_avdtp_sink_service_buffer,
                                sdp_create_service_record_handle(),
                                AVDTP_SINK_FEATURE_MASK_HEADPHONE, NULL, NULL);
    sdp_register_service(s_sdp_avdtp_sink_service_buffer);

    // Optional AVRCP controller for play/pause/track metadata from the phone.
    // (Enabled via ENABLE_AVRCP in btstack_config.h. The full handler is left as
    // a TODO; discovery records are registered so transport controls appear.)
    memset(s_sdp_avrcp_controller_service_buffer, 0,
           sizeof(s_sdp_avrcp_controller_service_buffer));
    uint16_t controller_features =
        1 << AVRCP_CONTROLLER_SUPPORTED_FEATURE_CATEGORY_PLAYER_OR_RECORDER;
    avrcp_controller_create_sdp_record(s_sdp_avrcp_controller_service_buffer,
                                       sdp_create_service_record_handle(),
                                       controller_features, NULL, NULL);
    sdp_register_service(s_sdp_avrcp_controller_service_buffer);

    // Device ID record (vendor/product), optional but tidy.
    memset(s_device_id_sdp_service_buffer, 0, sizeof(s_device_id_sdp_service_buffer));
    device_id_create_sdp_record(s_device_id_sdp_service_buffer,
                                sdp_create_service_record_handle(),
                                DEVICE_ID_VENDOR_ID_SOURCE_BLUETOOTH, 0, 1, 1);
    sdp_register_service(s_device_id_sdp_service_buffer);

    // HCI events (pairing, etc.).
    s_hci_event_callback_registration.callback = &a2dp_sink_packet_handler;
    hci_add_event_handler(&s_hci_event_callback_registration);

    // Loudspeaker. Connectable (bonded phone reconnects) + discoverable (a new
    // phone can pair) from boot; we hide (discoverable off) only while connected.
    // Connectable (bonded phone reconnects) + discoverable (a new phone can
    // pair) from boot; the event handlers hide us only while connected.
    gap_set_local_name(BD_NAME);
    gap_set_class_of_device(0x200414);  // Audio major, Loudspeaker minor
    gap_connectable_control(1);
    gap_discoverable_control(1);

    printf("bt_audio (core1): A2DP sink up\n");
    hci_power_control(HCI_POWER_ON);
    // Radio runs in the background (threadsafe_background); this drives it.
    // State + LED are event-driven (BTSTACK_EVENT_STATE / A2DP handlers).
    btstack_run_loop_execute();  // never returns
}
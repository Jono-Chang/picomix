// SPDX-License-Identifier: MIT
// usb_audio.c — UAC2 speaker + async feedback.
//
// MODELED ON the TinyUSB example examples/device/uac2_speaker. The FIFO, the
// RX->FIFO copy, and the feedback wiring here are real and self-contained. The
// audio class CALLBACK SIGNATURES and the control-request idioms
// (audio_control_request_t, tud_audio_buffer_and_schedule_control_xfer, the
// audio_control_cur_*/range_* helper types) DO drift between TinyUSB versions —
// VERIFY every callback below against the uac2_speaker example in your vendored
// TinyUSB before trusting it. A signature mismatch shows up as a silently
// non-streaming device.
//
// Single audio function: no CDC, no HID. (The UAC+CDC composite is the flaky
// combo on RP2040/RP2350 — exactly why logging is on RTT.)

#include "usb_audio.h"

#include <math.h>
#include <string.h>

#include "hardware/structs/usb_dpram.h"  // RP2350 USB DPRAM (ISO EP close workaround)
#include "tusb.h"

#include "audio_config.h"

// Hardware EP number of the audio data OUT endpoint (and its shared feedback IN
// endpoint). MUST match EPNUM_AUDIO_OUT/_FB in usb_descriptors.c.
#define USB_AUDIO_EP_NUM 1

// Entity IDs — MUST match usb_descriptors.c.
enum {
    UAC2_ENTITY_CLOCK = 0x04,
    UAC2_ENTITY_SPK_INPUT_TERMINAL = 0x01,
    UAC2_ENTITY_SPK_FEATURE_UNIT = 0x02,
    UAC2_ENTITY_SPK_OUTPUT_TERMINAL = 0x03,
};

// ---------------------------------------------------------------------------
// Host-audio buffering (stream A): TinyUSB's own EP-OUT FIFO is the buffer.
// ---------------------------------------------------------------------------
// We do NOT keep a second software FIFO. The RX callback leaves received audio
// in TinyUSB's ep_out_ff and the mixer pulls it via tud_audio_read() at the DAC
// consumption rate. This is essential for clock recovery: the asynchronous
// feedback method AUDIO_FEEDBACK_METHOD_FIFO_COUNT steers the host's send rate to
// hold ep_out_ff half full, so that FIFO's fill level MUST reflect the true
// producer-vs-consumer balance. An earlier design drained ep_out_ff inside the
// RX callback into a private FIFO; that left ep_out_ff perpetually empty at the
// point TinyUSB samples it (audio_device.c), so feedback pinned the host at its
// maximum send rate and the private FIFO overflowed ~500 frames/s — the periodic
// "talking through a fan" dropouts. Depth/target come from
// CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ in tusb_config.h.
//
// Both producer (USB RX via tud_task) and consumer (mixer via i2s_dac_task) run
// on Core 0's service loop, so accesses never overlap; tud_audio's FIFO is SPSC-
// safe regardless.

// Current streaming-interface alt setting (set in tud_audio_set_itf_cb below).
// 1 = host opened the audio stream. Declared early so the read path can tell a
// genuine underrun (streaming) from an idle stream (alt 0).
static volatile uint8_t s_streaming_alt;

// ---------------------------------------------------------------------------
// Audio control state (clock + feature unit)
// ---------------------------------------------------------------------------
static uint32_t s_sample_rate = USB_SAMPLE_RATE_HZ;  // host-side nominal (48k)
static int8_t s_mute[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1];   // [0]=master
static int16_t s_volume[CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX + 1];  // 1/256 dB

// Linear master gain (Q15: 0..32768 == 0..1.0) applied to the USB stream so the
// host's volume slider actually attenuates the audio. macOS hands volume to the
// device when we advertise a Feature Unit volume control, sending full-scale
// PCM + Set-Volume requests — so we must scale here ourselves. Recomputed only
// when the host changes volume/mute (rare), so float/powf is fine there; the
// audio path uses the precomputed integer gain.
static volatile int32_t s_gain_q15 = 1 << 15;  // default 0 dB = unity

static void usb_recompute_gain(void) {
    if (s_mute[0]) {  // master mute
        s_gain_q15 = 0;
        return;
    }
    float db = (float)s_volume[0] / 256.0f;        // UAC2 volume is 1/256 dB
    float g = powf(10.0f, db / 20.0f);             // dB -> linear
    int32_t q = (int32_t)(g * 32768.0f + 0.5f);
    if (q > (1 << 15)) q = 1 << 15;
    if (q < 0) q = 0;
    s_gain_q15 = q;
}

void usb_audio_init(void) {
    memset(s_mute, 0, sizeof(s_mute));
    for (size_t i = 0; i < sizeof(s_volume) / sizeof(s_volume[0]); i++) {
        s_volume[i] = 0;  // 0 dB
    }
    s_gain_q15 = 1 << 15;
    s_sample_rate = USB_SAMPLE_RATE_HZ;

    // Init the TinyUSB device stack. rhport 0 on RP2350. Descriptors come from
    // usb_descriptors.c.
    tusb_init();
}

void usb_audio_task(void) { tud_task(); }

uint32_t usb_audio_read(frame_t *dst, uint32_t n) {
    // Pull straight from TinyUSB's EP-OUT FIFO; this read IS what makes the
    // FIFO_COUNT feedback loop see a draining buffer. Read up to n frames.
    static frame_t tmp[FRAMES_PER_BLOCK];
    if (n > FRAMES_PER_BLOCK) n = FRAMES_PER_BLOCK;  // honor scratch-size contract
    uint16_t got_bytes = tud_audio_read(tmp, (uint16_t)(n * sizeof(frame_t)));
    uint32_t got = got_bytes / sizeof(frame_t);

    int32_t gain = s_gain_q15;  // snapshot (host may change it concurrently)
    for (uint32_t i = 0; i < got; i++) {
        // Apply the host volume. gain is 0..32768; unity (32768) is a no-op.
        dst[i].l = (sample_t)(((int32_t)tmp[i].l * gain) >> 15);
        dst[i].r = (sample_t)(((int32_t)tmp[i].r * gain) >> 15);
    }
    return got;
}

uint32_t usb_audio_fifo_level(void) {
    return tud_audio_available() / sizeof(frame_t);
}

int usb_audio_connected(void) { return tud_connected() ? 1 : 0; }
int usb_audio_mounted(void) { return tud_mounted() ? 1 : 0; }
int usb_audio_streaming(void) { return s_streaming_alt; }

// ---------------------------------------------------------------------------
// FEEDBACK
// ---------------------------------------------------------------------------
// Clock recovery is fully closed-loop inside TinyUSB now: the FIFO_COUNT method
// (selected in tud_audio_feedback_params_cb) recomputes and ships the feedback
// value every SOF to hold the OUT FIFO half full, with no per-loop work from us.
// This hook is therefore a no-op. It remains as the place to layer an additional
// measured ppm trim on top via tud_audio_n_fb_set(0, q16_16) if ever needed, but
// FIFO_COUNT alone holds the FIFO steady (verified: zero over/underruns).
void usb_audio_update_feedback(void) {}

// ===========================================================================
// TinyUSB audio callbacks — VERIFY SIGNATURES against your TinyUSB version.
// ===========================================================================

// Tell TinyUSB how to generate the async feedback value. We use FIFO_COUNT —
// the same method as the uac2_speaker_fb example — which closes the loop
// entirely inside the driver: each SOF it nudges the feedback value to hold its
// OUT FIFO half full, so the host's send rate tracks our true consumption rate.
//
// We deliberately do NOT use FREQUENCY_FIXED here. Despite the name it is not a
// constant: it computes feedback = cycles * sample_freq / mclk_freq every SOF
// and REQUIRES (a) mclk_freq set below and (b) the firmware feeding measured
// MCLK cycles via tud_audio_feedback_update() from an SOF ISR. We do neither, so
// FREQUENCY_FIXED left feedback.value pinned at 0 — the device asked the host
// for 0 samples/frame. A running stream coasted on the host's own estimator, but
// restarting the stream (e.g. switching videos) made the host re-read feedback,
// get 0, and stall its rate loop — hanging host audio/video. FIFO_COUNT needs
// only the method and sample_freq.
// NOTE: returns void in TinyUSB 0.18.0 (the prototype has no bool return).
void tud_audio_feedback_params_cb(uint8_t func_id, uint8_t alt_itf,
                                  audio_feedback_params_t *feedback_param) {
    (void)func_id;
    (void)alt_itf;
    feedback_param->method = AUDIO_FEEDBACK_METHOD_FIFO_COUNT;
    feedback_param->sample_freq = DAC_SAMPLE_RATE_HZ;
}

// Host audio arrived on the OUT EP. We deliberately do NOTHING here: the data
// stays in TinyUSB's ep_out_ff and the mixer drains it via usb_audio_read() at
// the DAC rate. Leaving it in place is what lets the FIFO_COUNT feedback loop
// measure a real fill level (see the buffering note up top). Draining here is
// exactly the bug that caused the "fan" dropouts.
bool tud_audio_rx_done_pre_read_cb(uint8_t rhport, uint16_t n_bytes_received,
                                   uint8_t func_id, uint8_t ep_out,
                                   uint8_t cur_alt_setting) {
    (void)rhport;
    (void)n_bytes_received;
    (void)func_id;
    (void)ep_out;
    (void)cur_alt_setting;
    return true;
}

// Alt-setting selected (host opened or switched the streaming interface).
// TinyUSB clears ep_out_ff itself on the interface change, so there is nothing
// for us to reset here beyond recording the alt setting.
bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request) {
    (void)rhport;
    uint8_t const alt = tu_u16_low(tu_le16toh(p_request->wValue));
    s_streaming_alt = alt;  // 1 = host opened the audio stream
    return true;
}

// Streaming EP closed (host went to alt 0). Drop buffered audio.
//
// CRITICAL RP2350 WORKAROUND. On this port TinyUSB manages ISO endpoints via the
// "ISO alloc" path (TUP_DCD_EDPT_ISO_ALLOC), where usbd_edpt_close() is a no-op
// (audio_device.c gates it out) and dcd_edpt_iso_activate() only rewrites the
// endpoint-control register. NOTHING clears the DPRAM buffer-control AVAILABLE
// bit. So if the host stops a stream (alt -> 0) while an OUT buffer is still
// armed, that AVAILABLE bit stays set. When the host restarts the stream
// (alt -> 1 — e.g. switching a YouTube video), audiod_set_interface re-arms the
// OUT EP via usbd_edpt_xfer(); the dcd sees AVAILABLE already set and calls
// panic("ep 01 was already available"), which locks up Core 0. USB then dies and
// the host's audio/video hangs. (Confirmed by halting the MCU: Core 0 in LOCKUP
// with the fault stack pointing at this exact panic.)
//
// Fix: clear the buffer-control registers for our streaming EP (number 1, both
// the OUT data EP and the shared feedback IN EP) here, on close, so the next
// alt -> 1 re-arms from a clean slate. This callback fires from the SET_INTERFACE
// control transfer (audio_device.c:1828), before the subsequent re-open.
bool tud_audio_set_itf_close_EP_cb(uint8_t rhport,
                                   tusb_control_request_t const *p_request) {
    (void)rhport;
    (void)p_request;
    s_streaming_alt = 0;

    // Drop any stale AVAILABLE bit left in DPRAM for the OUT data EP and the
    // feedback IN EP so re-arming on the next stream start can't trip the dcd's
    // "already available" panic.
    usb_dpram->ep_buf_ctrl[USB_AUDIO_EP_NUM].out = 0;
    usb_dpram->ep_buf_ctrl[USB_AUDIO_EP_NUM].in = 0;
    return true;
}

// ---- Control GET requests (clock frequency / valid, feature unit) ----------
static bool clock_get_request(uint8_t rhport, audio_control_request_t const *request) {
    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_4_t cur = {.bCur = (int32_t)tu_htole32(s_sample_rate)};
            return tud_audio_buffer_and_schedule_control_xfer(
                rhport, (tusb_control_request_t const *)request, &cur, sizeof(cur));
        }
        if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            // Single fixed sub-range = the DAC rate.
            audio_control_range_4_n_t(1) rng = {
                .wNumSubRanges = tu_htole16(1),
                .subrange[0] = {.bMin = (int32_t)USB_SAMPLE_RATE_HZ,
                                .bMax = (int32_t)USB_SAMPLE_RATE_HZ,
                                .bRes = 0}};
            return tud_audio_buffer_and_schedule_control_xfer(
                rhport, (tusb_control_request_t const *)request, &rng, sizeof(rng));
        }
    } else if (request->bControlSelector == AUDIO_CS_CTRL_CLK_VALID &&
               request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t valid = {.bCur = 1};
        return tud_audio_buffer_and_schedule_control_xfer(
            rhport, (tusb_control_request_t const *)request, &valid, sizeof(valid));
    }
    return false;
}

static bool feature_unit_get_request(uint8_t rhport,
                                     audio_control_request_t const *request) {
    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE &&
        request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t cur = {.bCur = s_mute[request->bChannelNumber]};
        return tud_audio_buffer_and_schedule_control_xfer(
            rhport, (tusb_control_request_t const *)request, &cur, sizeof(cur));
    }
    if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_2_t cur = {
                .bCur = tu_htole16(s_volume[request->bChannelNumber])};
            return tud_audio_buffer_and_schedule_control_xfer(
                rhport, (tusb_control_request_t const *)request, &cur, sizeof(cur));
        }
        if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_2_n_t(1) rng = {
                .wNumSubRanges = tu_htole16(1),
                .subrange[0] = {.bMin = tu_htole16(-90 * 256),  // -90 dB
                                .bMax = tu_htole16(0),           //   0 dB
                                .bRes = tu_htole16(256)}};       //   1 dB step
            return tud_audio_buffer_and_schedule_control_xfer(
                rhport, (tusb_control_request_t const *)request, &rng, sizeof(rng));
        }
    }
    return false;
}

bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request) {
    audio_control_request_t const *request =
        (audio_control_request_t const *)p_request;
    if (request->bEntityID == UAC2_ENTITY_CLOCK)
        return clock_get_request(rhport, request);
    if (request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT)
        return feature_unit_get_request(rhport, request);
    return false;
}

// ---- Control SET requests (mute / volume; clock is fixed so ignore) --------
bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request,
                                 uint8_t *buf) {
    (void)rhport;
    audio_control_request_t const *request =
        (audio_control_request_t const *)p_request;

    if (request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT) {
        if (request->bControlSelector == AUDIO_FU_CTRL_MUTE) {
            s_mute[request->bChannelNumber] = ((audio_control_cur_1_t *)buf)->bCur;
            usb_recompute_gain();  // apply to the USB stream
            return true;
        }
        if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
            s_volume[request->bChannelNumber] =
                (int16_t)tu_le16toh(((audio_control_cur_2_t *)buf)->bCur);
            usb_recompute_gain();
            return true;
        }
    }
    // Clock is a fixed source; accept (ignore) any SET so the host doesn't error.
    return true;
}
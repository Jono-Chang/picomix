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

#include "tusb.h"

#include "audio_config.h"

// Entity IDs — MUST match usb_descriptors.c.
enum {
    UAC2_ENTITY_CLOCK = 0x04,
    UAC2_ENTITY_SPK_INPUT_TERMINAL = 0x01,
    UAC2_ENTITY_SPK_FEATURE_UNIT = 0x02,
    UAC2_ENTITY_SPK_OUTPUT_TERMINAL = 0x03,
};

// ---------------------------------------------------------------------------
// Host-audio FIFO (stream A): SPSC, USB producer -> Core 0 mixer consumer.
// ---------------------------------------------------------------------------
// Both sides live on Core 0 (RX callback vs. mixer), so this is a single-core
// SPSC FIFO: producer owns head, consumer owns tail. Sized for a few ms of
// slack; we keep USB latency tight rather than buffering deeply.
#define USB_FIFO_FRAMES 512u  // ~10 ms @ 48 kHz

static struct {
    frame_t buf[USB_FIFO_FRAMES];
    volatile uint32_t head;  // producer (RX cb)
    volatile uint32_t tail;  // consumer (mixer)
} s_fifo;

static inline uint32_t usb_fifo_count(void) { return s_fifo.head - s_fifo.tail; }
static inline uint32_t usb_fifo_space(void) {
    return USB_FIFO_FRAMES - usb_fifo_count();
}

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
    memset(&s_fifo, 0, sizeof(s_fifo));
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
    uint32_t avail = usb_fifo_count();
    if (n > avail) n = avail;
    int32_t gain = s_gain_q15;  // snapshot (host may change it concurrently)
    uint32_t tail = s_fifo.tail;
    for (uint32_t i = 0; i < n; i++) {
        frame_t f = s_fifo.buf[(tail + i) % USB_FIFO_FRAMES];
        // Apply the host volume. gain is 0..32768; unity (32768) is a no-op.
        dst[i].l = (sample_t)(((int32_t)f.l * gain) >> 15);
        dst[i].r = (sample_t)(((int32_t)f.r * gain) >> 15);
    }
    s_fifo.tail = tail + n;
    return n;
}

uint32_t usb_audio_fifo_level(void) { return usb_fifo_count(); }

// Current streaming-interface alt setting (set in tud_audio_set_itf_cb below).
static volatile uint8_t s_streaming_alt;

int usb_audio_connected(void) { return tud_connected() ? 1 : 0; }
int usb_audio_mounted(void) { return tud_mounted() ? 1 : 0; }
int usb_audio_streaming(void) { return s_streaming_alt; }

// ---------------------------------------------------------------------------
// FEEDBACK — ISOLATED, HAND-TUNE HERE ONLY.
// ---------------------------------------------------------------------------
// We let TinyUSB compute and ship the feedback value from its SOF interrupt via
// tud_audio_feedback_params_cb() below; that's the robust default. The
// per-loop hook here is the place to apply a measured ppm trim once the DAC is
// running and you have a real DAC-vs-USB-frame rate estimate. Kept a no-op so
// it can't perturb the SOF-driven feedback during bring-up.
void usb_audio_update_feedback(void) {
    // TODO: if hand-tuning, compute the DAC's true rate vs the USB SOF clock and
    //   tud_audio_n_fb_set(0, q16_16_value);
    // Nominal full-speed value for 48 kHz = 48 << 16 in 16.16 (FORMAT_CORRECTION
    // converts to the on-wire 10.14). Trim by the measured ppm error.
}

// ===========================================================================
// TinyUSB audio callbacks — VERIFY SIGNATURES against your TinyUSB version.
// ===========================================================================

// Tell TinyUSB how to generate the async feedback value. FREQUENCY_FIXED ships
// a constant feedback at the DAC rate — enough to enumerate and stream; the
// fine ppm trim is the TODO in usb_audio_update_feedback(). For a self-closing
// loop you can switch method to AUDIO_FEEDBACK_METHOD_FIFO_COUNT (TinyUSB then
// steers feedback to hold its OUT FIFO half full).
// NOTE: returns void in TinyUSB 0.18.0 (the prototype has no bool return).
void tud_audio_feedback_params_cb(uint8_t func_id, uint8_t alt_itf,
                                  audio_feedback_params_t *feedback_param) {
    (void)func_id;
    (void)alt_itf;
    feedback_param->method = AUDIO_FEEDBACK_METHOD_FREQUENCY_FIXED;
    feedback_param->sample_freq = DAC_SAMPLE_RATE_HZ;
}

// Host audio arrived on the OUT EP. Pull it from the class FIFO into ours,
// converting bytes -> stereo frames. On overflow we drop the newest frames
// (never block, never advance the consumer's tail): prioritise USB latency over
// completeness. Steady state shouldn't overflow because feedback matches rates.
bool tud_audio_rx_done_pre_read_cb(uint8_t rhport, uint16_t n_bytes_received,
                                   uint8_t func_id, uint8_t ep_out,
                                   uint8_t cur_alt_setting) {
    (void)func_id;
    (void)ep_out;
    (void)cur_alt_setting;

    static uint8_t tmp[CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ];
    uint16_t want = n_bytes_received;
    if (want > sizeof(tmp)) want = sizeof(tmp);

    uint16_t got = tud_audio_read(tmp, want);
    uint32_t frames = got / sizeof(frame_t);

    const frame_t *src = (const frame_t *)tmp;
    uint32_t space = usb_fifo_space();
    if (frames > space) frames = space;  // drop overflow tail

    uint32_t head = s_fifo.head;
    for (uint32_t i = 0; i < frames; i++) {
        s_fifo.buf[(head + i) % USB_FIFO_FRAMES] = src[i];
    }
    s_fifo.head = head + frames;

    (void)rhport;
    return true;
}

// Alt-setting selected (host opened or switched the streaming interface). Clear
// stale audio so a fresh stream starts clean.
bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request) {
    (void)rhport;
    uint8_t const itf = tu_u16_low(tu_le16toh(p_request->wIndex));
    uint8_t const alt = tu_u16_low(tu_le16toh(p_request->wValue));
    (void)itf;
    s_streaming_alt = alt;      // 1 = host opened the audio stream
    s_fifo.head = s_fifo.tail;  // reset FIFO (consumer-safe: both indices equal)
    return true;
}

// Streaming EP closed (host went to alt 0). Drop buffered audio.
bool tud_audio_set_itf_close_EP_cb(uint8_t rhport,
                                   tusb_control_request_t const *p_request) {
    (void)rhport;
    (void)p_request;
    s_streaming_alt = 0;
    s_fifo.head = s_fifo.tail;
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
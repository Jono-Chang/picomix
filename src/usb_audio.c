// usb_audio.c — UAC2 speaker + async feedback. STUB.
//
// Implements the host->device audio sink and the FIFO the mixer drains. The
// descriptor set and the exact audio callback signatures MUST be copied from
// the installed TinyUSB version's `examples/device/uac2_speaker` (see
// usb_descriptors.c) — the audio class callbacks drift between TinyUSB versions,
// so VERIFY EVERY SIGNATURE against your tree before relying on this.
//
// Single audio function only: no CDC, no HID. The UAC+CDC composite is the
// flaky combination on RP2040/RP2350; that's exactly why logging goes over RTT.

#include "usb_audio.h"

#include <string.h>

#include "tusb.h"

// ---------------------------------------------------------------------------
// Host-audio FIFO (stream A)
// ---------------------------------------------------------------------------
// Decoded host PCM lands here from the TinyUSB audio RX callback and is drained
// by the Core 0 mixer. Sized for a few blocks of slack. This is a plain SPSC
// FIFO on a single core (USB IRQ producer, mixer consumer) — for the cross-core
// path see ring_buffer.h; here a smaller dedicated FIFO keeps USB latency tight.
#define USB_FIFO_FRAMES 512u  // ~10 ms @ 48 kHz; power-of-two not required here

static struct {
    frame_t buf[USB_FIFO_FRAMES];
    volatile uint32_t head;
    volatile uint32_t tail;
} s_fifo;

static inline uint32_t usb_fifo_count(void) { return s_fifo.head - s_fifo.tail; }

// ---------------------------------------------------------------------------
// Async feedback state
// ---------------------------------------------------------------------------
// The feedback IN endpoint publishes the DAC's true rate so the host paces its
// isochronous OUT sends. Format is Q16.16 samples-per-(micro)frame in the
// classic UAC2 representation; TinyUSB exposes a helper but the value is
// finicky on RP2350 and usually needs hand-tuning. KEEP THIS ISOLATED.
static volatile uint32_t s_feedback_value;  // current published feedback (raw)

void usb_audio_init(void) {
    memset(&s_fifo, 0, sizeof(s_fifo));
    s_feedback_value = 0;

    // TODO: init TinyUSB device stack. rhport 0 on RP2350.
    //   tusb_init();   // or tud_init(BOARD_TUD_RHPORT)
    // Descriptors are provided by usb_descriptors.c (copy from uac2_speaker).
    tusb_init();
}

void usb_audio_task(void) {
    // Pump the device stack. Must be called frequently (the Core 0 service loop
    // does). Keep nothing else heavy on this path so USB stays low-latency.
    tud_task();
}

uint32_t usb_audio_read(frame_t *dst, uint32_t n) {
    uint32_t avail = usb_fifo_count();
    if (n > avail) n = avail;
    uint32_t tail = s_fifo.tail;
    for (uint32_t i = 0; i < n; i++) {
        dst[i] = s_fifo.buf[(tail + i) % USB_FIFO_FRAMES];
    }
    s_fifo.tail = tail + n;
    return n;
}

uint32_t usb_audio_fifo_level(void) { return usb_fifo_count(); }

// ---------------------------------------------------------------------------
// FEEDBACK — ISOLATED, HAND-TUNE HERE ONLY.
// ---------------------------------------------------------------------------
// TinyUSB's built-in feedback computation is known to be finicky on RP2040/
// RP2350. Two options:
//   1) Let TinyUSB compute it from the master clock (tud_audio_feedback_params
//      / TUD_OPT_HIGH_SPEED config) — try first.
//   2) Publish a hand-computed value here from the measured DAC drain rate.
// Until the I2S engine is live and a real rate measurement exists, this is a
// no-op so it can't perturb enumeration.
void usb_audio_update_feedback(void) {
    // TODO: compute feedback from the DAC's true rate vs USB SOF and publish via
    //   tud_audio_n_fb_set(0, s_feedback_value);
    // Q16.16 nominal for 48 kHz full-speed (1 ms frame) = 48 << 16. Trim by the
    // measured ppm error between the DAC clock and the USB frame clock.
    (void)s_feedback_value;
}

// ---------------------------------------------------------------------------
// TinyUSB audio callbacks — VERIFY SIGNATURES against your TinyUSB version.
// ---------------------------------------------------------------------------
// The real RX path copies received host frames into s_fifo. Sketch only:
//
// bool tud_audio_rx_done_post_read_cb(uint8_t rhport, uint16_t n_bytes_received,
//                                     uint8_t func_id, uint8_t ep_out,
//                                     uint8_t cur_alt_setting) {
//     // read from the audio EP FIFO, write frames into s_fifo (drop on overflow
//     // — prioritise USB latency over completeness), return true.
// }
//
// Also typically needed (names/signatures vary by version):
//   tud_audio_set_itf_cb / tud_audio_set_itf_close_EP_cb  (alt-setting changes)
//   tud_audio_feedback_params_cb / tud_audio_feedback_format_cb (feedback)
// Copy the exact set from examples/device/uac2_speaker for your TinyUSB tree.

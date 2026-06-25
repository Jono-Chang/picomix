// SPDX-License-Identifier: MIT
// usb_descriptors.c — UAC2 speaker descriptors for picomix.
//
// ====================================================================
// MODELED ON the TinyUSB example examples/device/uac2_speaker. The macros below
// (TUD_AUDIO_DESC_*) are stable across recent TinyUSB, but the entity layout,
// argument lists, and a few enum names DO drift between versions. Before relying
// on this, DIFF it against the uac2_speaker/usb_descriptors.c that ships with
// YOUR vendored TinyUSB (the one inside your Pico SDK) and reconcile any deltas.
// A wrong audio descriptor fails enumeration in confusing ways.
// ====================================================================
//
// Shape: UAC2 SPEAKER only (host -> device, OUT) + an asynchronous feedback IN
// endpoint, stereo / 16-bit / 48 kHz. SINGLE audio function — NO CDC, NO HID
// (that composite is the flaky combo; logging is on RTT so we can avoid it).

#include <string.h>

#include "tusb.h"

#include "usb_descriptors.h"  // ITF_NUM_*, entity IDs, STEREO_FB convenience macro

// ---------------------------------------------------------------------------
// Device descriptor
// ---------------------------------------------------------------------------
// 0xCafe is the TinyUSB example placeholder VID — replace with a real VID/PID
// before shipping anything outside your bench.
#define USB_VID 0xCafe
#define USB_PID 0x4011  // example uac2_speaker PID; adjust if it clashes
#define USB_BCD 0x0200  // USB 2.0, full-speed

tusb_desc_device_t const desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = USB_BCD,
    // Audio uses an IAD, so the device class must be the IAD/MISC triple (per
    // USB spec), exactly as the uac2_speaker_fb example does.
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&desc_device;
}

// ---------------------------------------------------------------------------
// Configuration descriptor — built from the version-matched convenience macro
// in usb_descriptors.h (entity IDs and ITF_NUM live there too).
// ---------------------------------------------------------------------------
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + CFG_TUD_AUDIO_FUNC_1_DESC_LEN)

// EP numbers. The data OUT EP and its feedback IN EP share EP number 1 (the
// macro ORs 0x80 onto the feedback EP for the IN direction).
#define EPNUM_AUDIO_OUT 0x01
#define EPNUM_AUDIO_FB 0x01

uint8_t const desc_configuration[] = {
    // Config: number=1, itf count, string idx=0, total len, attributes, 100 mA.
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),

    // Full UAC2 stereo speaker + feedback function. Args: first itf, string idx,
    // bytes/sample, bits/sample, OUT EP, OUT EP size, feedback EP (IN), fb size.
    TUD_AUDIO_SPEAKER_STEREO_FB_DESCRIPTOR(
        /*_itfnum*/ ITF_NUM_AUDIO_CONTROL, /*_stridx*/ 4,
        /*_nBytesPerSample*/ CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_RX,
        /*_nBitsUsedPerSample*/ CFG_TUD_AUDIO_FUNC_1_RESOLUTION_RX,
        /*_epout*/ EPNUM_AUDIO_OUT,
        /*_epoutsize*/ CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX,
        /*_epfb*/ EPNUM_AUDIO_FB | 0x80, /*_epfbsize*/ 4),
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;  // only one configuration
    return desc_configuration;
}

// ---------------------------------------------------------------------------
// String descriptors
// ---------------------------------------------------------------------------
enum { STRID_LANGID = 0, STRID_MANUFACTURER, STRID_PRODUCT, STRID_SERIAL };

static char const *string_desc_arr[] = {
    (const char[]){0x09, 0x04},  // 0: supported language = English (0x0409)
    "picomix",                   // 1: Manufacturer
    "picomix USB+BT mixer",      // 2: Product
    "123456",                    // 3: Serial — TODO: derive from board unique ID
    "picomix speaker",           // 4: Audio interface (referenced by the macro)
};

static uint16_t _desc_str[32];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    uint8_t chr_count;

    if (index == STRID_LANGID) {
        memcpy(&_desc_str[1], string_desc_arr[0], 2);
        chr_count = 1;
    } else {
        if (index >= sizeof(string_desc_arr) / sizeof(string_desc_arr[0])) {
            return NULL;
        }
        const char *str = string_desc_arr[index];
        chr_count = (uint8_t)strlen(str);
        if (chr_count > 31) chr_count = 31;
        for (uint8_t i = 0; i < chr_count; i++) {
            _desc_str[1 + i] = str[i];  // ASCII -> UTF-16
        }
    }

    // First word: length (bytes, incl. header) and descriptor type.
    _desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
    return _desc_str;
}
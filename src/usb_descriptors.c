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
    .bDeviceClass = 0x00,  // class defined at interface level (audio)
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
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
// Entity IDs (must match the entity references used in usb_audio.c control cbs)
// ---------------------------------------------------------------------------
enum {
    UAC2_ENTITY_CLOCK = 0x04,
    UAC2_ENTITY_SPK_INPUT_TERMINAL = 0x01,
    UAC2_ENTITY_SPK_FEATURE_UNIT = 0x02,
    UAC2_ENTITY_SPK_OUTPUT_TERMINAL = 0x03,
};

// ---------------------------------------------------------------------------
// Configuration descriptor
// ---------------------------------------------------------------------------
enum {
    ITF_NUM_AUDIO_CONTROL = 0,
    ITF_NUM_AUDIO_STREAMING,
    ITF_NUM_TOTAL,
};

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + CFG_TUD_AUDIO_FUNC_1_DESC_LEN)

// EP addresses. OUT for audio data, IN for the async feedback value. The UAC2
// spec pairs a data OUT EP with its feedback IN EP at the same EP number.
#define EPNUM_AUDIO_OUT 0x01
#define EPNUM_AUDIO_FB 0x81  // 0x80 | 0x01 -> IN direction, EP number 1

uint8_t const desc_configuration[] = {
    // Config: number=1, itf count, string idx=0, total len, attributes, 100 mA.
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),

    // Interface Association: the two audio interfaces below form one function.
    TUD_AUDIO_DESC_IAD(/*_firstitf*/ ITF_NUM_AUDIO_CONTROL, /*_nitfs*/ 0x02,
                       /*_stridx*/ 0x00),

    // --- Audio Control interface (4.7.1) ---
    TUD_AUDIO_DESC_STD_AC(/*_itfnum*/ ITF_NUM_AUDIO_CONTROL, /*_nEPs*/ 0x00,
                          /*_stridx*/ 0x00),
    TUD_AUDIO_DESC_CS_AC(
        /*_bcdADC*/ 0x0200, /*_category*/ AUDIO_FUNC_DESKTOP_SPEAKER,
        /*_totallen*/ TUD_AUDIO_DESC_CLK_SRC_LEN + TUD_AUDIO_DESC_INPUT_TERM_LEN +
            TUD_AUDIO_DESC_OUTPUT_TERM_LEN +
            TUD_AUDIO_DESC_FEATURE_UNIT_TWO_CHANNEL_LEN,
        /*_ctrl*/ AUDIO_CS_AS_INTERFACE_CTRL_LATENCY_POS),

    // Clock source: internal fixed clock at the DAC rate, frequency readable.
    TUD_AUDIO_DESC_CLK_SRC(/*_clkid*/ UAC2_ENTITY_CLOCK,
                           /*_attr*/ AUDIO_CLOCK_SOURCE_ATT_INT_FIX_CLK,
                           /*_ctrl*/ (AUDIO_CTRL_R
                                      << AUDIO_CLOCK_SOURCE_CTRL_CLK_FRQ_POS),
                           /*_assocTerm*/ 0x00, /*_stridx*/ 0x00),

    // Input terminal: USB streaming in, 2 logical channels (front L/R).
    TUD_AUDIO_DESC_INPUT_TERM(
        /*_termid*/ UAC2_ENTITY_SPK_INPUT_TERMINAL,
        /*_termtype*/ AUDIO_TERM_TYPE_USB_STREAMING, /*_assocTerm*/ 0x00,
        /*_clkid*/ UAC2_ENTITY_CLOCK, /*_nchannelslogical*/ 0x02,
        /*_channelcfg*/ AUDIO_CHANNEL_CONFIG_NON_PREDEFINED,
        /*_idxchannelnames*/ 0x00,
        /*_ctrl*/ 0 * (AUDIO_CTRL_R << AUDIO_IN_TERM_CTRL_CONNECTOR_POS),
        /*_stridx*/ 0x00),

    // Feature unit: per-channel mute + volume (we store them; mix at unity).
    TUD_AUDIO_DESC_FEATURE_UNIT_TWO_CHANNEL(
        /*_unitid*/ UAC2_ENTITY_SPK_FEATURE_UNIT,
        /*_srcid*/ UAC2_ENTITY_SPK_INPUT_TERMINAL,
        /*_ctrlch0master*/ (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS |
                            AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS),
        /*_ctrlch1*/ (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS |
                      AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS),
        /*_ctrlch2*/ (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS |
                      AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS),
        /*_stridx*/ 0x00),

    // Output terminal: generic speaker, fed by the feature unit.
    TUD_AUDIO_DESC_OUTPUT_TERM(/*_termid*/ UAC2_ENTITY_SPK_OUTPUT_TERMINAL,
                               /*_termtype*/ AUDIO_TERM_TYPE_OUT_GENERIC_SPEAKER,
                               /*_assocTerm*/ 0x00,
                               /*_srcid*/ UAC2_ENTITY_SPK_FEATURE_UNIT,
                               /*_clkid*/ UAC2_ENTITY_CLOCK, /*_ctrl*/ 0x0000,
                               /*_stridx*/ 0x00),

    // --- Audio Streaming interface (4.9.1) ---
    // Alt 0: zero-bandwidth (idle, no EPs).
    TUD_AUDIO_DESC_STD_AS_INT(/*_itfnum*/ ITF_NUM_AUDIO_STREAMING,
                              /*_altset*/ 0x00, /*_nEPs*/ 0x00, /*_stridx*/ 0x00),
    // Alt 1: operational (data OUT EP + feedback IN EP).
    TUD_AUDIO_DESC_STD_AS_INT(/*_itfnum*/ ITF_NUM_AUDIO_STREAMING,
                              /*_altset*/ 0x01, /*_nEPs*/ 0x02, /*_stridx*/ 0x00),
    TUD_AUDIO_DESC_CS_AS_INT(/*_termid*/ UAC2_ENTITY_SPK_INPUT_TERMINAL,
                             /*_ctrl*/ AUDIO_CTRL_NONE,
                             /*_formattype*/ AUDIO_FORMAT_TYPE_I,
                             /*_formats*/ AUDIO_DATA_FORMAT_TYPE_I_PCM,
                             /*_nchannelsphysical*/ 0x02,
                             /*_channelcfg*/ AUDIO_CHANNEL_CONFIG_NON_PREDEFINED,
                             /*_stridx*/ 0x00),
    // Type-I format: bytes-per-sample / bit-resolution from tusb_config.h.
    TUD_AUDIO_DESC_TYPE_I_FORMAT(
        CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_RX,
        CFG_TUD_AUDIO_FUNC_1_FORMAT_1_RESOLUTION_RX),

    // Data OUT endpoint: isochronous, asynchronous, data.
    TUD_AUDIO_DESC_STD_AS_ISO_EP(
        /*_ep*/ EPNUM_AUDIO_OUT,
        /*_attr*/ (uint8_t)(TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ASYNCHRONOUS |
                            TUSB_ISO_EP_ATT_DATA),
        /*_maxEPsize*/ CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX, /*_interval*/ 0x01),
    TUD_AUDIO_DESC_CS_AS_ISO_EP(
        /*_attr*/ AUDIO_CS_AS_ISO_DATA_EP_ATT_NON_MAX_PACKETS_OK,
        /*_ctrl*/ AUDIO_CTRL_NONE,
        /*_lockdelayunit*/ AUDIO_CS_AS_ISO_DATA_EP_LOCK_DELAY_UNIT_MILLISEC,
        /*_lockdelay*/ 0x0001),

    // Feedback IN endpoint: host reads our published rate from here.
    TUD_AUDIO_DESC_STD_AS_ISO_FB_EP(/*_ep*/ EPNUM_AUDIO_FB, /*_interval*/ 0x01),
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

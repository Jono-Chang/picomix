// usb_descriptors.c — UAC2 speaker descriptors. STUB.
//
// ====================================================================
// ACTION REQUIRED: copy the descriptor set from the TinyUSB example
//   examples/device/uac2_speaker/src/usb_descriptors.c
// that ships with YOUR installed TinyUSB version (the one vendored in the Pico
// SDK you are building against). Do NOT hand-author or invent these — the audio
// class descriptor macros and the matching callback signatures change between
// TinyUSB versions, and a mismatch fails enumeration in confusing ways.
// ====================================================================
//
// Requirements for picomix:
//   - UAC2 SPEAKER only (host -> device, OUT). No microphone/IN audio stream.
//   - An asynchronous feedback IN endpoint on the streaming interface.
//   - Stereo, 16-bit, 48 kHz (DAC_SAMPLE_RATE_HZ).
//   - SINGLE audio function. NO CDC, NO HID. (Composite UAC+CDC is the flaky
//     combo; logging is on RTT precisely so we can avoid it.)
//
// What the copied file must provide (names per TinyUSB convention):
//   - tusb_desc_device_t            desc_device      (VID/PID, bcdUSB)
//   - uint8_t const desc_configuration[]             (CONFIG + UAC2 speaker)
//   - tud_descriptor_device_cb()    returns &desc_device
//   - tud_descriptor_configuration_cb() returns desc_configuration
//   - tud_descriptor_string_cb()    string table
//
// Keep CFG_TUD_AUDIO* and the EP sizes in tusb_config.h in sync with whatever
// the copied descriptors declare (TUD_AUDIO_SPEAKER_STEREO_FB_DESC_LEN etc).

#include "tusb.h"

// TODO: replace this entire file with the version-matched uac2_speaker
// descriptors. The stubs below exist only so the project links during
// scaffolding; they are NOT valid USB descriptors.

tusb_desc_device_t const desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,  // defined at interface level (audio)
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0xCafe,   // TODO: use a real/placeholder VID per the example
    .idProduct = 0x4011,  // TODO: from the uac2_speaker example
    .bcdDevice = 0x0100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&desc_device;
}

// TODO: real configuration descriptor (TUD_AUDIO_SPEAKER_STEREO_FB_DESCRIPTOR
// or the current example's equivalent). Returning NULL here means enumeration
// will fail — that is intentional until the real descriptors are pasted in.
uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return NULL;  // TODO: return desc_configuration from the copied example.
}

// TODO: real string descriptor table from the example.
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)index;
    (void)langid;
    return NULL;  // TODO: return string descriptor from the copied example.
}

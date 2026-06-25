// tusb_config.h — TinyUSB device-mode UAC2 speaker config for picomix.
//
// Device mode only. Single audio function (UAC2 speaker) — NO CDC, NO HID.
// CFG_TUSB_MCU is OPT_MCU_RP2040 for RP2350 in the current Pico SDK (correct,
// not a typo). Logging is on RTT, so USB serial/CDC is deliberately absent.
//
// NOTE: the CFG_TUD_AUDIO_* sizes below MUST match whatever the descriptor set
// in usb_descriptors.c declares once you copy it from the version-matched
// uac2_speaker example. Treat the values here as placeholders to reconcile.

#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// MCU / port
// ---------------------------------------------------------------------------
#define CFG_TUSB_MCU OPT_MCU_RP2040  // correct for RP2350 in current SDK
#define CFG_TUSB_OS OPT_OS_PICO
#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif
#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

// ---------------------------------------------------------------------------
// Device stack
// ---------------------------------------------------------------------------
#define CFG_TUD_ENABLED 1
#define CFG_TUD_ENDPOINT0_SIZE 64

// Interface counts: ONE audio function, nothing else.
#define CFG_TUD_AUDIO 1
#define CFG_TUD_CDC 0
#define CFG_TUD_MSC 0
#define CFG_TUD_HID 0
#define CFG_TUD_MIDI 0
#define CFG_TUD_VENDOR 0

// ---------------------------------------------------------------------------
// UAC2 speaker audio class — RECONCILE WITH usb_descriptors.c
// ---------------------------------------------------------------------------
// These values mirror the TinyUSB uac2_speaker example for stereo/16-bit/48k
// with a feedback EP. VERIFY against the version-matched example: the
// CFG_TUD_AUDIO_* names and the descriptor macros are coupled and drift.
//
// CFG_TUD_AUDIO_FUNC_1_DESC_LEN uses the convenience length macro from
// audio_device.h. It is only expanded later (inside the class headers, after
// the macro is defined), so referencing it here is fine — this is exactly how
// the TinyUSB example does it.
#define CFG_TUD_AUDIO_FUNC_1_DESC_LEN TUD_AUDIO_SPEAKER_STEREO_FB_DESC_LEN

#define CFG_TUD_AUDIO_FUNC_1_N_AS_INT 1  // one audio streaming interface (OUT)

// RX (host -> device) PCM format: stereo, 16-bit. These feed both the
// descriptor (Type-I format) and the internal FIFO/decode sizing.
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX 2
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_N_BYTES_PER_SAMPLE_RX 2  // 16-bit
#define CFG_TUD_AUDIO_FUNC_1_FORMAT_1_RESOLUTION_RX 16

// We do PCM passthrough — no TinyUSB-side type encoding/decoding.
#define CFG_TUD_AUDIO_ENABLE_ENCODING 0
#define CFG_TUD_AUDIO_ENABLE_DECODING 0

// EP buffer sizing for stereo, 16-bit, 48 kHz. One full-speed frame = 1 ms:
//   48 samples * 2 ch * 2 bytes = 192 bytes; +1 sample slack for async = 196.
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX 196
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ (CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX * 2)
#define CFG_TUD_AUDIO_ENABLE_EP_OUT 1

// Asynchronous feedback IN endpoint (host paces sends to the DAC clock). The
// FORMAT_CORRECTION shim fixes the 16.16 vs 10.14 feedback format quirk that
// bites on full-speed RP2040/RP2350 hosts.
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP 1
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_FORMAT_CORRECTION 1
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX 4  // feedback is a 4-byte value

// Control buffer for class requests (clock freq / mute / volume).
#define CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ 64

#ifdef __cplusplus
}
#endif

#endif  // _TUSB_CONFIG_H_

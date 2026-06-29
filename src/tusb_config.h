// SPDX-License-Identifier: MIT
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
// UAC2 speaker audio class — mirrors TinyUSB 0.18.0 uac2_speaker_fb example.
// ---------------------------------------------------------------------------
// The CFG_TUD_AUDIO_* names here are coupled to the descriptor macro in
// src/usb_descriptors.h; keep them in lockstep if you bump TinyUSB.
//
// CFG_TUD_AUDIO_FUNC_1_DESC_LEN is the explicit sum of the building-block
// descriptor lengths (the same sum the example's STEREO_FB_DESC_LEN expands to).
// We spell it out because the audio driver (audio_device.c) expands this macro
// and does NOT include our usb_descriptors.h, so it can't see the convenience
// length macro. These TUD_AUDIO_DESC_*_LEN tokens come from tusb.h and are only
// expanded later, so referencing them here is fine.
#define CFG_TUD_AUDIO_FUNC_1_DESC_LEN                                          \
    (TUD_AUDIO_DESC_IAD_LEN + TUD_AUDIO_DESC_STD_AC_LEN +                      \
     TUD_AUDIO_DESC_CS_AC_LEN + TUD_AUDIO_DESC_CLK_SRC_LEN +                   \
     TUD_AUDIO_DESC_INPUT_TERM_LEN + TUD_AUDIO_DESC_OUTPUT_TERM_LEN +          \
     TUD_AUDIO_DESC_FEATURE_UNIT_TWO_CHANNEL_LEN +                            \
     TUD_AUDIO_DESC_STD_AS_INT_LEN + TUD_AUDIO_DESC_STD_AS_INT_LEN +           \
     TUD_AUDIO_DESC_CS_AS_INT_LEN + TUD_AUDIO_DESC_TYPE_I_FORMAT_LEN +         \
     TUD_AUDIO_DESC_STD_AS_ISO_EP_LEN + TUD_AUDIO_DESC_CS_AS_ISO_EP_LEN +      \
     TUD_AUDIO_DESC_STD_AS_ISO_FB_EP_LEN)

#define CFG_TUD_AUDIO_FUNC_1_N_AS_INT 1  // one audio streaming interface (OUT)

// RX (host -> device) PCM format: stereo, 16-bit, 48 kHz. Names match the
// example and the convenience descriptor macro's expectations.
#define CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX 2
#define CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_RX 2  // 16-bit
#define CFG_TUD_AUDIO_FUNC_1_RESOLUTION_RX 16
#define CFG_TUD_AUDIO_FUNC_1_MAX_SAMPLE_RATE 48000

// EP OUT enabled; size derived from rate/bytes/channels via the SDK helper.
#define CFG_TUD_AUDIO_ENABLE_EP_OUT 1
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX                                     \
    TUD_AUDIO_EP_SIZE(CFG_TUD_AUDIO_FUNC_1_MAX_SAMPLE_RATE,                    \
                      CFG_TUD_AUDIO_FUNC_1_N_BYTES_PER_SAMPLE_RX,              \
                      CFG_TUD_AUDIO_FUNC_1_N_CHANNELS_RX)
// SW FIFO depth. This FIFO is the host-audio jitter/clock-recovery buffer: the
// FIFO_COUNT feedback method steers the host to hold it HALF FULL, so its depth
// sets the steady-state USB latency and the slack against under/overrun. At full
// speed 16 * 196 B ≈ 784 frames, giving a ~8 ms target (half) with ~8 ms of room
// each way — comfortably more than one I2S block (96 frames) so a slightly late
// service-loop pump can't underrun. (HS keeps the example's 32x.)
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ                                  \
    ((TUD_OPT_HIGH_SPEED ? 32 : 16) * CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX)

// Asynchronous feedback IN endpoint (host paces sends to the DAC clock).
// FORMAT_CORRECTION must be 1 for a full-speed device talking to macOS: with it
// off, TinyUSB ships the feedback value in 16.16 format, which per its own
// host-compatibility table (audio_device.c, audiod_fb_send) only Linux/Windows
// accept — macOS only accepts the 10.14 format that correction produces on FS.
// With it off, macOS misreads the rate (48000 -> ~192000), grossly overfeeds the
// OUT endpoint, and the CoreAudio engine periodically stalls (audio/video hangs).
// The uac2_speaker example ships 0 because it is validated on Linux; our host is
// macOS. This is the "feedback is finicky" surface biting.
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP 1
#define CFG_TUD_AUDIO_ENABLE_FEEDBACK_FORMAT_CORRECTION 1

// Control buffer for class requests (clock freq / mute / volume).
#define CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ 64

#ifdef __cplusplus
}
#endif

#endif  // _TUSB_CONFIG_H_
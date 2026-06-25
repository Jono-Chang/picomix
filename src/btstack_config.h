// SPDX-License-Identifier: MIT
// btstack_config.h — BTstack feature/buffer config for picomix (A2DP sink).
//
// Model on the pico-examples BTstack demos (pico-examples/pico_w/bt/config/).
// Enables Classic Bluetooth, A2DP sink, AVRCP, and the SBC decoder with enough
// HCI buffering for streaming audio. Tune buffer counts/sizes if you see HCI
// flow-control stalls during A2DP playback.

#ifndef PICOMIX_BTSTACK_CONFIG_H
#define PICOMIX_BTSTACK_CONFIG_H

// ---------------------------------------------------------------------------
// Port / features
// ---------------------------------------------------------------------------
#ifndef ENABLE_CLASSIC
#define ENABLE_CLASSIC          // Bluetooth Classic (A2DP is Classic, not BLE)
#endif                          // (pico_btstack_classic also defines this)
#define ENABLE_LOG_INFO
#define ENABLE_LOG_ERROR
#define ENABLE_PRINTF_HEXDUMP

// SBC is the mandatory A2DP codec; we sink+decode it.
#define ENABLE_SBC_DECODER

// AVRCP (optional but cheap): play/pause/track metadata from the phone.
#define ENABLE_AVRCP
#define ENABLE_AVRCP_CONTROLLER

// ---------------------------------------------------------------------------
// HCI / ACL buffers — A2DP streams large ACL payloads; keep these generous.
// ---------------------------------------------------------------------------
#define HCI_ACL_PAYLOAD_SIZE 1021
#define HCI_INCOMING_PRE_BUFFER_SIZE 14
// Required by the Pico cyw43 HCI transport: room for the CYW43 packet header
// (4 bytes) and 4-byte ACL chunk alignment.
#define HCI_OUTGOING_PRE_BUFFER_SIZE 4
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT 4
#define MAX_NR_HCI_CONNECTIONS 1

// L2CAP / AVDTP service records and channels.
#define MAX_NR_L2CAP_SERVICES 4
#define MAX_NR_L2CAP_CHANNELS 4
#define MAX_NR_RFCOMM_MULTIPLEXERS 0
#define MAX_NR_RFCOMM_SERVICES 0
#define MAX_NR_RFCOMM_CHANNELS 0

// AVDTP / A2DP / AVRCP connection slots.
#define MAX_NR_AVDTP_CONNECTIONS 1
#define MAX_NR_AVDTP_STREAM_ENDPOINTS 1
#define MAX_NR_AVRCP_CONNECTIONS 1

// Device DB / link keys (paired phones).
#define MAX_NR_LE_DEVICE_DB_ENTRIES 0
#define MAX_NR_BTSTACK_LINK_KEY_DB_MEMORY_ENTRIES 4

#define MAX_NR_SERVICE_RECORD_ITEMS 4
#define MAX_NR_GATT_CLIENTS 0
#define MAX_NR_WHITELIST_ENTRIES 0

// ---------------------------------------------------------------------------
// Misc
// ---------------------------------------------------------------------------
#define NVM_NUM_DEVICE_DB_ENTRIES 4
#define NVM_NUM_LINK_KEYS 4

// HCI host buffer for incoming ACL when controller-to-host flow control is on.
#define HCI_HOST_ACL_PACKET_LEN 1024
#define HCI_HOST_ACL_PACKET_NUM 8
#define HCI_HOST_SCO_PACKET_LEN 0
#define HCI_HOST_SCO_PACKET_NUM 0

#endif  // PICOMIX_BTSTACK_CONFIG_H
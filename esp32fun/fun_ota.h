/* SPDX-License-Identifier: MIT
 * transport-neutral framed/resumable OTA adapter over fun_boot_update.
 *
 * Provides one deterministic binary packet protocol with CRC-32 integrity,
 * sequence numbers, duplicate/reorder handling, bounded retries, explicit
 * resume/restart semantics, plus stream (TCP/UART), BLE GATT (ATT-MTU) and
 * datagram (ESP-NOW/UDP) bindings.
 *
 * Security boundary:
 * - Transport CRCs detect corruption; they never authenticate an image.
 * - Image authorization (Ed25519 signature, target ID, version policy,
 *   protected slot exclusions) is enforced solely by fun_boot_update_finish().
 * - No heap, no blocking I/O, no radio dependency: any link can feed packets.
 */
#ifndef FUN_OTA_H
#define FUN_OTA_H
#include <stddef.h>
#include <stdint.h>
#include "fun_boot_update.h"
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_OTA_VERSION 1u
#define FUN_OTA_REQ_HEADER_BYTES 24u
#define FUN_OTA_REQ_TRAILER_BYTES 8u
#define FUN_OTA_REQ_OVERHEAD (FUN_OTA_REQ_HEADER_BYTES + FUN_OTA_REQ_TRAILER_BYTES)
#define FUN_OTA_MAX_PAYLOAD FUN_BOOT_UPDATE_CHUNK /* 256 bytes */
#define FUN_OTA_ESPNOW_MAX_PAYLOAD 200u           /* 232-byte packet <= 250-byte ESP-NOW limit */
#define FUN_OTA_MAX_PACKET (FUN_OTA_REQ_OVERHEAD + FUN_OTA_MAX_PAYLOAD)
#define FUN_OTA_REPLY_BYTES 48u
#define FUN_OTA_DEFAULT_MAX_RETRIES 16u

enum {
    FUN_OTA_OP_STATUS = 1u,
    FUN_OTA_OP_BEGIN  = 2u,
    FUN_OTA_OP_CHUNK  = 3u,
    FUN_OTA_OP_FINISH = 4u,
    FUN_OTA_OP_ABORT  = 5u,
    FUN_OTA_OP_ACK    = 0x80u,
    FUN_OTA_OP_NACK   = 0x81u
};

enum {
    FUN_OTA_FLAG_FACTORY       = 1u << 0,
    FUN_OTA_FLAG_FORCE_RESTART = 1u << 1
};

enum {
    FUN_OTA_OUT_OF_ORDER    = -90,
    FUN_OTA_BAD_SESSION     = -91,
    FUN_OTA_RETRY_EXHAUSTED = -92,
    FUN_OTA_BAD_FRAME       = -93
};

typedef struct {
    uint32_t packets_rx;
    uint32_t chunks_accepted;
    uint32_t duplicate_chunks;
    uint32_t out_of_order_chunks;
    uint32_t corrupt_packets;
    uint32_t retries_used;
    uint32_t sessions_started;
    uint32_t sessions_finished;
    uint32_t sessions_aborted;
} fun_ota_stats;

typedef struct {
    fun_boot_update *engine;
    uint32_t session_id;
    uint32_t max_payload;
    uint32_t max_retries;
    uint32_t consecutive_errors;
    uint32_t last_seq;
    uint8_t session_active;
    uint8_t slot;
    uint32_t total_bytes;
    fun_ota_stats stats;
} fun_ota_session;

typedef struct {
    uint8_t buf[2u + FUN_OTA_MAX_PACKET];
    size_t used;
    uint16_t expected_len;
} fun_ota_stream;

typedef struct {
    uint8_t buf[FUN_OTA_MAX_PACKET];
    size_t used;
    uint8_t expected_total;
    uint8_t next_index;
    uint16_t att_mtu;
} fun_ota_ble;

typedef int (*fun_ota_tx_fn)(void *user, const uint8_t *data, size_t len);

/* IEEE 802.3 CRC-32 matching zlib.crc32 and fun_boot_update. */
uint32_t fun_ota_crc32(const void *data, size_t len);

/* Initialize a caller-owned OTA transport session over an initialized
 * fun_boot_update engine. max_payload must be in [1..FUN_OTA_MAX_PAYLOAD]
 * (0 defaults to FUN_OTA_MAX_PAYLOAD; pass FUN_OTA_ESPNOW_MAX_PAYLOAD for
 * ESP-NOW links). max_retries == 0 uses FUN_OTA_DEFAULT_MAX_RETRIES. */
int fun_ota_init(fun_ota_session *ota, fun_boot_update *engine,
                 uint32_t max_payload, uint32_t max_retries);

/* Process one complete OTA datagram/packet (ESP-NOW / UDP / framed).
 * Always writes a FUN_OTA_REPLY_BYTES ACK or NACK into reply_out when
 * reply_cap >= FUN_OTA_REPLY_BYTES and sets *reply_len = FUN_OTA_REPLY_BYTES.
 * Returns 0 on ACK or negative error code on NACK. */
int fun_ota_handle_packet(fun_ota_session *ota,
                          const uint8_t *packet, size_t packet_len,
                          uint8_t *reply_out, size_t reply_cap, size_t *reply_len,
                          uint32_t *budget);

/* Reset byte-stream framer (TCP / Wi-Fi / binary UART). */
void fun_ota_stream_init(fun_ota_stream *stream);

/* Feed arbitrary byte chunks (1..N bytes) from a TCP/byte stream.
 * Wire framing: u16 LE packet length followed by packet bytes.
 * For each complete frame, dispatches to fun_ota_handle_packet() and emits a
 * length-prefixed reply via tx(). Returns 0 on success or negative error. */
int fun_ota_stream_feed(fun_ota_stream *stream, fun_ota_session *ota,
                        const uint8_t *bytes, size_t len,
                        fun_ota_tx_fn tx, void *tx_user, uint32_t *budget);

/* Reset BLE GATT write/notify fragment reassembler.
 * att_payload_max is the ATT Write/Notify value limit (e.g. 20..244, min 6). */
int fun_ota_ble_init(fun_ota_ble *ble, uint16_t att_payload_max);

/* Feed one GATT Write fragment: [frag_index, frag_total, payload...].
 * When the final fragment arrives, dispatches to fun_ota_handle_packet() and
 * emits the reply fragmented to att_payload_max via notify_tx(). */
int fun_ota_ble_write(fun_ota_ble *ble, fun_ota_session *ota,
                      const uint8_t *frag, size_t frag_len,
                      fun_ota_tx_fn notify_tx, void *tx_user, uint32_t *budget);

/* Helper to encode a request packet (useful for peer/client/host tests).
 * Returns encoded packet length or negative error. */
int fun_ota_encode_request(uint8_t op, uint8_t flags, uint8_t slot,
                           uint32_t session_id, uint32_t seq, uint32_t offset,
                           const void *payload, uint16_t payload_len,
                           uint8_t *out, size_t out_cap);

typedef struct {
    uint8_t op;
    uint8_t req_op;
    uint8_t phase;
    uint32_t session_id;
    uint32_t seq;
    int32_t rc;
    uint32_t received;
    uint32_t total;
    uint32_t confirmed;
    uint32_t candidate;
    uint32_t sequence_lo;
    uint32_t retries_remaining;
} fun_ota_reply;

/* Decode and verify a FUN_OTA_REPLY_BYTES reply packet. */
int fun_ota_decode_reply(const uint8_t *data, size_t len, fun_ota_reply *out);

#ifdef __cplusplus
}
#endif
#endif

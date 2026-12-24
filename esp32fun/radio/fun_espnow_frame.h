/* SPDX-License-Identifier: MIT */
#ifndef FUN_ESPNOW_FRAME_H
#define FUN_ESPNOW_FRAME_H
#include "fun_wifi_frame.h"

#define FUN_ESPNOW_V1_PAYLOAD_MAX 250u
#define FUN_ESPNOW_V1_HEADER_BYTES 39u
typedef struct {
    const uint8_t *destination, *source, *payload;
    size_t bytes;
    uint32_t random_value;
    uint16_t sequence;
    uint8_t retry;
} fun_espnow_frame;

/* Caller supplies a fresh random value and sequence. This codec provides no
 * encryption, authentication, random source or duplicate/replay protection.
 * Output excludes FCS; the MAC backend must supply/check it.
 */
static inline int fun_espnow_v1_build(uint8_t *out, size_t capacity,
    const uint8_t *destination, const uint8_t *source, unsigned sequence,
    uint32_t random_value, const uint8_t *payload, size_t bytes)
{
    if (!out || !destination || !source || (!payload && bytes) ||
        bytes > FUN_ESPNOW_V1_PAYLOAD_MAX || sequence > 4095) return FUN_RADIO_INVALID;
    if (capacity < FUN_ESPNOW_V1_HEADER_BYTES + bytes) return FUN_RADIO_CAPACITY;
    const uint8_t broadcast[6] = {255, 255, 255, 255, 255, 255};
    uint8_t header[FUN_ESPNOW_V1_HEADER_BYTES];
    fun_wifi_header(header, 0x00d0, destination, source, broadcast, sequence);
    header[24] = 127; header[25] = 0x18; header[26] = 0xfe; header[27] = 0x34;
    fun_radio_put32(header + 28, random_value);
    header[32] = 221; header[33] = (uint8_t)(5 + bytes);
    header[34] = 0x18; header[35] = 0xfe; header[36] = 0x34;
    header[37] = 4; header[38] = 1;
    fun_radio_move(out + sizeof(header), payload, bytes);
    fun_radio_move(out, header, sizeof(header));
    return (int)(sizeof(header) + bytes);
}

static inline int fun_espnow_v1_parse(const uint8_t *packet, size_t bytes, fun_espnow_frame *view)
{
    if (!view) return FUN_RADIO_INVALID;
    fun_wifi_frame frame;
    int result = fun_wifi_frame_parse(packet, bytes, &frame);
    if (result) return result;
    if ((frame.control & 0x00fcu) != 0x00d0u || (frame.control & 0xc700u) ||
        (frame.sequence & 15u)) return FUN_RADIO_UNSUPPORTED;
    if (bytes < FUN_ESPNOW_V1_HEADER_BYTES) return FUN_RADIO_TRUNCATED;
    const uint8_t broadcast[6] = {255, 255, 255, 255, 255, 255};
    const uint8_t oui[3] = {0x18, 0xfe, 0x34};
    if (!fun_radio_equal(frame.address3, broadcast, 6) || packet[24] != 127 ||
        !fun_radio_equal(packet + 25, oui, 3) || packet[32] != 221 ||
        !fun_radio_equal(packet + 34, oui, 3) || packet[37] != 4 || packet[38] != 1)
        return FUN_RADIO_UNSUPPORTED;
    if (packet[33] < 5 || bytes != 34u + packet[33]) return FUN_RADIO_TRUNCATED;
    fun_espnow_frame output = {frame.address1, frame.address2, packet + 39, bytes - 39,
                              fun_radio_le32(packet + 28), (uint16_t)(frame.sequence >> 4),
                              (uint8_t)((frame.control >> 11) & 1u)};
    *view = output;
    return 0;
}
#endif

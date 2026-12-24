/* SPDX-License-Identifier: MIT */
#ifndef FUN_WIFI_FRAME_H
#define FUN_WIFI_FRAME_H
#include "fun_radio_packet.h"

typedef struct {
    uint16_t control, sequence;
    size_t header_bytes, body_bytes;
    const uint8_t *address1, *address2, *address3, *address4, *body;
    uint8_t amsdu;
} fun_wifi_frame;

/* Input excludes FCS. Views borrow the input until its RX buffer is recycled.
 * Management/data headers supported, including QoS, address4 and HT-control
 * lengths. Control frames and mesh-control extensions require another parser.
 */
static inline int fun_wifi_frame_parse(const uint8_t *packet, size_t bytes, fun_wifi_frame *view)
{
    if (!packet || !view) return FUN_RADIO_INVALID;
    if (bytes < 2) return FUN_RADIO_TRUNCATED;
    uint16_t fc = fun_radio_le16(packet);
    unsigned type = fc & 12u;
    if ((fc & 3u) || (type != 0u && type != 8u)) return FUN_RADIO_UNSUPPORTED;
    if (bytes < 24) return FUN_RADIO_TRUNCATED;
    size_t header = 24;
    const uint8_t *fourth = NULL;
    uint8_t amsdu = 0;
    if (type == 8u && (fc & 0x300u) == 0x300u) { fourth = packet + header; header += 6; }
    if (type == 8u && (fc & 0x80u)) {
        if (bytes < header + 2) return FUN_RADIO_TRUNCATED;
        amsdu = (uint8_t)((packet[header] >> 7) & 1u);
        /* Bit 8 of QoS control is mesh-control present in mesh data frames. */
        if ((fc & 0x300u) == 0x300u && (packet[header + 1] & 1u)) return FUN_RADIO_UNSUPPORTED;
        header += 2;
        if (fc & 0x8000u) header += 4;
    } else if (type == 0u && (fc & 0x8000u)) {
        return FUN_RADIO_UNSUPPORTED;
    }
    if (bytes < header) return FUN_RADIO_TRUNCATED;
    fun_wifi_frame result = {fc, fun_radio_le16(packet + 22), header, bytes - header,
                            packet + 4, packet + 10, packet + 16, fourth, packet + header, amsdu};
    *view = result;
    return 0;
}

static inline void fun_wifi_header(uint8_t *out, uint16_t control, const uint8_t *a1,
                                   const uint8_t *a2, const uint8_t *a3, unsigned sequence)
{
    fun_radio_put16(out, control); fun_radio_put16(out + 2, 0);
    fun_radio_move(out + 4, a1, 6); fun_radio_move(out + 10, a2, 6);
    fun_radio_move(out + 16, a3, 6); fun_radio_put16(out + 22, (uint16_t)(sequence << 4));
}

/* Unencrypted Ethernet-II MSDU carried in an ordinary 802.11 data frame.
 * direction: 0=IBSS/no-DS, 1=station to AP, 2=AP to station. FCS is not included.
 */
static inline int fun_wifi_data_build(uint8_t *out, size_t capacity, unsigned direction,
    const uint8_t *destination, const uint8_t *source, const uint8_t *bssid,
    unsigned sequence, uint16_t ether_type, const uint8_t *payload, size_t bytes)
{
    if (!out || !destination || !source || !bssid || (!payload && bytes) ||
        sequence > 4095 || direction > 2 || ether_type < 0x600u || bytes > 1500)
        return FUN_RADIO_INVALID;
    if (capacity < 32 + bytes) return FUN_RADIO_CAPACITY;
    uint8_t header[32];
    fun_wifi_header(header, (uint16_t)(8u | direction << 8),
        direction == 1 ? bssid : destination, direction == 2 ? bssid : source,
        direction == 1 ? destination : direction == 2 ? source : bssid, sequence);
    header[24] = 0xaa; header[25] = 0xaa; header[26] = 3;
    header[27] = header[28] = header[29] = 0;
    header[30] = (uint8_t)(ether_type >> 8); header[31] = (uint8_t)ether_type;
    fun_radio_move(out + 32, payload, bytes);
    fun_radio_move(out, header, sizeof(header));
    return (int)(32 + bytes);
}

typedef struct {
    const uint8_t *destination, *source, *payload;
    size_t bytes;
    uint16_t ether_type;
} fun_wifi_msdu;

static inline int fun_wifi_data_parse(const uint8_t *packet, size_t bytes, fun_wifi_msdu *view)
{
    if (!view) return FUN_RADIO_INVALID;
    fun_wifi_frame frame;
    int result = fun_wifi_frame_parse(packet, bytes, &frame);
    if (result) return result;
    if ((frame.control & 12u) != 8u || (frame.control & 0x4040u) ||
        (frame.control & 0x400u) || (frame.sequence & 15u) || frame.amsdu)
        return FUN_RADIO_UNSUPPORTED;
    if (frame.body_bytes < 8) return FUN_RADIO_TRUNCATED;
    const uint8_t *p = frame.body;
    if (p[0] != 0xaa || p[1] != 0xaa || p[2] != 3 || p[3] || p[4] || p[5])
        return FUN_RADIO_UNSUPPORTED;
    uint16_t ether_type = (uint16_t)((uint16_t)p[6] << 8 | p[7]);
    if (ether_type < 0x600u) return FUN_RADIO_UNSUPPORTED;
    unsigned direction = (frame.control >> 8) & 3u;
    fun_wifi_msdu output = {
        direction & 1u ? frame.address3 : frame.address1,
        direction == 3 ? frame.address4 : direction == 2 ? frame.address3 : frame.address2,
        p + 8, frame.body_bytes - 8, ether_type
    };
    *view = output;
    return 0;
}
#endif

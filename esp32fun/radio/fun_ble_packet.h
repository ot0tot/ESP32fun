/* SPDX-License-Identifier: MIT */
#ifndef FUN_BLE_PACKET_H
#define FUN_BLE_PACKET_H
#include "fun_radio_packet.h"

#define FUN_BLE_ADV_ACCESS_ADDRESS UINT32_C(0x8e89bed6)
#define FUN_BLE_ADV_CRC_INIT UINT32_C(0x555555)
/* CRCInit is in Core-specification bit order; return is in transmitted byte
 * order (low byte first). PDU includes its header and excludes AA/preamble/CRC.
 */
static inline uint32_t fun_ble_crc24(const uint8_t *pdu, size_t bytes, uint32_t crc_init)
{
    /* Four reflected polynomial steps per lookup. 64 bytes of read-only data;
     * generated from 0xda6000, without a RAM table or first-call setup. */
    static const uint32_t nibble[16] = {
        0x000000u, 0x1b4c00u, 0x369800u, 0x2dd400u,
        0x6d3000u, 0x767c00u, 0x5ba800u, 0x40e400u,
        0xda6000u, 0xc12c00u, 0xecf800u, 0xf7b400u,
        0xb75000u, 0xac1c00u, 0x81c800u, 0x9a8400u
    };
    uint32_t crc = 0;
    for (unsigned bit = 0; bit < 24; ++bit) { crc = (crc << 1) | (crc_init & 1u); crc_init >>= 1; }
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= pdu[i];
        crc = (crc >> 4) ^ nibble[crc & 15u];
        crc = (crc >> 4) ^ nibble[crc & 15u];
    }
    return crc;
}

/* Whitening is its own inverse. Channel is the BLE channel index, not MHz.
 * Applies to the complete PDU plus CRC, excluding AA and preamble.
 */
static inline int fun_ble_whiten(uint8_t *packet, size_t bytes, unsigned channel)
{
    if ((!packet && bytes) || channel > 39) return FUN_RADIO_INVALID;
    /* The 8-step LFSR transform is linear in its seven input bits. Combine
     * low-four and high-three contributions: low byte = XOR mask, high byte =
     * next state. 48 bytes replace the branch/shift loop for every packet byte. */
    static const uint16_t low[16] = {
        0x0000u, 0x62c9u, 0x4d92u, 0x2f5bu, 0x1324u, 0x71edu, 0x5eb6u, 0x3c7fu,
        0x2648u, 0x4481u, 0x6bdau, 0x0913u, 0x356cu, 0x57a5u, 0x78feu, 0x1a37u
    };
    static const uint16_t high[8] = {
        0x0000u, 0x4c90u, 0x1120u, 0x5db0u, 0x2240u, 0x6ed0u, 0x3360u, 0x7ff0u
    };
    unsigned state = channel | 0x40u;
    for (size_t i = 0; i < bytes; ++i) {
        unsigned next = low[state & 15u] ^ high[state >> 4];
        packet[i] ^= (uint8_t)next;
        state = next >> 8;
    }
    return 0;
}

static inline int fun_ble_channel_mhz(unsigned channel)
{
    if (channel > 39) return FUN_RADIO_INVALID;
    if (channel == 37) return 2402;
    if (channel == 38) return 2426;
    if (channel == 39) return 2480;
    return (int)(channel < 11 ? 2404 + 2 * channel : 2406 + 2 * channel);
}

typedef struct {
    const uint8_t *address, *data;
    size_t bytes;
    uint8_t type, random_address, channel_selection2;
} fun_ble_advertisement;

/* Legacy undirected advertising PDUs: ADV_IND, ADV_NONCONN_IND, SCAN_RSP,
 * ADV_SCAN_IND. Directed/extended advertising requires separate formats.
 */
static inline int fun_ble_adv_build(uint8_t *out, size_t capacity, unsigned type,
    unsigned random_address, const uint8_t *address, const uint8_t *data, size_t bytes)
{
    if (!out || !address || (!data && bytes) || bytes > 31 || random_address > 1)
        return FUN_RADIO_INVALID;
    if (type != 0 && type != 2 && type != 4 && type != 6) return FUN_RADIO_UNSUPPORTED;
    if (capacity < 8 + bytes) return FUN_RADIO_CAPACITY;
    uint8_t header[8];
    header[0] = (uint8_t)(type | random_address << 6); header[1] = (uint8_t)(6 + bytes);
    fun_radio_move(header + 2, address, 6);
    fun_radio_move(out + 8, data, bytes); fun_radio_move(out, header, sizeof(header));
    return (int)(8 + bytes);
}

static inline int fun_ble_adv_parse(const uint8_t *pdu, size_t bytes, fun_ble_advertisement *view)
{
    if (!pdu || !view) return FUN_RADIO_INVALID;
    if (bytes < 2) return FUN_RADIO_TRUNCATED;
    unsigned type = pdu[0] & 15u;
    if ((pdu[0] & 0x90u) || (type != 0 && (pdu[0] & 0x20u)) || (pdu[1] & 0xc0u) ||
        (type != 0 && type != 2 && type != 4 && type != 6)) return FUN_RADIO_UNSUPPORTED;
    if (pdu[1] < 6 || pdu[1] > 37 || bytes != (size_t)pdu[1] + 2) return FUN_RADIO_TRUNCATED;
    fun_ble_advertisement output = {pdu + 2, pdu + 8, bytes - 8,
                                   (uint8_t)type, (uint8_t)((pdu[0] >> 6) & 1u),
                                   (uint8_t)((pdu[0] >> 5) & 1u)};
    *view = output;
    return 0;
}

static inline int fun_ble_wire_encode(uint8_t *out, size_t capacity, const uint8_t *pdu,
                                      size_t bytes, uint32_t crc_init, unsigned channel)
{
    if (!out || !pdu || bytes < 2 || bytes > 257 || channel > 39 || crc_init > 0xffffffu)
        return FUN_RADIO_INVALID;
    if (capacity < bytes + 3) return FUN_RADIO_CAPACITY;
    uint32_t crc = fun_ble_crc24(pdu, bytes, crc_init);
    fun_radio_move(out, pdu, bytes);
    out[bytes] = (uint8_t)crc; out[bytes + 1] = (uint8_t)(crc >> 8); out[bytes + 2] = (uint8_t)(crc >> 16);
    fun_ble_whiten(out, bytes + 3, channel);
    return (int)(bytes + 3);
}

/* In-place dewhitening. On a CRC error, the caller still owns the dewhitened
 * buffer, but must discard it. Success returns PDU bytes excluding CRC.
 */
static inline int fun_ble_wire_decode(uint8_t *packet, size_t bytes, uint32_t crc_init, unsigned channel)
{
    if (!packet || bytes < 5 || bytes > 260 || channel > 39 || crc_init > 0xffffffu)
        return FUN_RADIO_INVALID;
    fun_ble_whiten(packet, bytes, channel);
    size_t length = bytes - 3;
    uint32_t expected = (uint32_t)packet[length] | (uint32_t)packet[length + 1] << 8 |
                        (uint32_t)packet[length + 2] << 16;
    return fun_ble_crc24(packet, length, crc_init) == expected ? (int)length : FUN_RADIO_CRC;
}
#endif

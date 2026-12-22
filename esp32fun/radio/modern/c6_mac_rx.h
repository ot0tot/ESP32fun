/* SPDX-License-Identifier: Apache-2.0 */
/* Original Espressif Wi-Fi library notice:
 * Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 *
 * Adaptation: receive-only ESP32-C6 Wi-Fi MAC DMA defaults, sniffer filter
 * configuration, raw crypto bypass, and single-MPDU receive buffer parser.
 * Zero vendor archives, zero ROM MAC calls, zero TX queue initialization.
 * Derived from ESP-IDF v5.3.1 esp32c6/libpp.a (sha256:
 * 475e3fc0f82066f2f730878455f08682c7b23d6801748d124bc338f927aab803).
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C6_MAC_RX_H
#define FUN_MODERN_C6_MAC_RX_H

#include "mac_registers.h"
#include "mac_rx.h"

static inline void fun_c6_mac_rx_priority_defaults(void)
{
    fun_c5_mac_update(0x600a4dd8u, 0u, 0x20u);
    fun_c5_mac_update(0x600a4dd8u, 0u, 0x10u);
    fun_c5_mac_update(0x600a42fcu, 0xffu, 0u);
    fun_c5_mac_update(0x600a4dd8u, 15u, 1u);
}

/* C6 mac_last_rxbuf_init (shifted -4 from C5: 0x600a411c / 0x600a4120..0x600a416c). */
static inline void fun_c6_mac_last_rx_defaults(void)
{
    static const uint32_t offsets[6] = { 6u, 6u, 6u, 28u, 28u, 17u };
    static const uint32_t matches[6] = { 0x608u, 0x808u, 0x8e88u, 0x44004300u, 0x43004400u, 1u };
    static const uint32_t masks[6]   = { 0xffffu, 0xffffu, 0xffffu, 0xffffffffu, 0xffffffffu, 0xffu };
    for (unsigned n = 0; n < 6u; ++n) {
        FUN_C5_MAC_WRITE(0x600a4120u + 4u * n, 0x23000u | offsets[n]);
        FUN_C5_MAC_WRITE(0x600a413cu + 4u * n, matches[n]);
        FUN_C5_MAC_WRITE(0x600a4158u + 4u * n, masks[n]);
    }
    fun_c5_mac_update(0x600a411cu, 0u, 0x3f00u);
    fun_c5_mac_update(0x600a411cu, 0u, 0x7eu);
    fun_c5_mac_update(0x600a4098u, 0u, 0x08000000u);
    fun_c5_mac_update(FUN_C5_MAC_RX_CONTROL, 0u, 0x08000000u);
}

static inline int fun_c6_mac_rx_pipeline_defaults(unsigned jitter)
{
    if (jitter > 10u) return FUN_C5_MAC_INVALID;
    fun_c5_mac_rx_stop();
    fun_c5_mac_update(0x600a4c8cu, 0u, 0x8080a000u);
    fun_c5_mac_update(0x600a4c8cu, 0u, 0x1000u);
    fun_c5_mac_update(0x600a4c8cu, 0u, 0x10000000u);
    fun_c5_mac_update(0x600a4c98u, 8u, 0u);
    for (unsigned i = 0; i < 4u; ++i)
        fun_c5_mac_update(0x600a40f8u + i * 4u, 0xffff0000u, 0u);
    for (unsigned i = 0; i < 2u; ++i)
        fun_c5_mac_update(0x600a40f8u + i * 4u, 0u, 0x05000000u);
    fun_c5_mac_update(0x600a4c8cu, 0u, 0x200u);
    fun_c5_mac_update(0x600a4110u, 0u, 0x11u);
    fun_c5_mac_update(0x600a4114u, 0x0ff00000u, 0x81b00000u);
    fun_c5_mac_update(0x600a4c9cu, 0u, 3u);
    /* C6 chip timing (hal_he_set_mac_delay actual-chip branch) */
    fun_c5_mac_update(0x600a4c58u, 0x001ffc00u, 0x000f0000u);
    fun_c5_mac_update(0x600a4c58u, 0x000003ffu, 0x100u + jitter);
    fun_c5_mac_update(0x600a4c58u, 0x7fe00000u, 0x0bc00000u);
    fun_c5_mac_update(0x600a4c54u, 0x7fe00000u, (0x101u + jitter) << 21);
    fun_c5_mac_update(0x600a4c54u, 0x001ffc00u, 0x0009d800u);
    /* Legacy ACK/CTS rate defaults + RX hang watchdog */
    FUN_C5_MAC_WRITE(0x600a4440u, 0x00090a0bu);
    FUN_C5_MAC_WRITE(0x600a444cu, 0x00090a0bu);
    FUN_C5_MAC_WRITE(0x600a4444u, 0x00050100u);
    FUN_C5_MAC_WRITE(0x600a4450u, 0x00050100u);
    fun_c5_mac_update(0x600a4c1cu, 0xfffu, 15u);
    fun_c5_mac_update(0x600a4c1cu, 0u, 0xc0000000u);
    fun_c5_mac_update(0x600a4c20u, 0xfffu, 0xf0u);
    fun_c5_mac_update(0x600a4c24u, 0xfffu, 0xf0u);
    fun_c5_mac_update(0x600a4ca4u, 0xf0u, 0x40u);
    fun_c5_mac_update(0x600a4c60u, 0u, 0xffff0000u);
    fun_c5_mac_update(0x600a4308u, 0u, 2u);
    fun_c5_mac_update(0x600a42ccu, 7u, 32u); /* hal_attenna_init RX default */
    fun_c5_mac_update(0x600a4ca8u, 0x00ff1000u, 0u); /* hal_mac_init */
    /* RX-side hal_he_init defaults */
    fun_c5_mac_update(0x600a4c80u, 0xc0000ff8u, 0x00000be0u);
    fun_c5_mac_update(0x600a410cu, 0x000c0000u, 0x00080000u);
    fun_c5_mac_update(0x600a4048u, 0x000000fcu, 0x000000f0u);
    fun_c5_mac_update(0x600a4c2cu, 0x00001000u, 0u);
    fun_c5_mac_update(0x600a4c98u, 0u, 4u);
    fun_c5_mac_update(0x600a4cbcu, 0u, 0x80000000u);
    fun_c5_mac_update(0x600a4c88u, 0u, 3u);
    fun_c5_mac_update(0x600a42d4u, 0xc0000000u, 0x40000000u);
    fun_c5_mac_update(0x600a4400u, 0u, 0x00020000u);
    fun_c5_mac_update(0x600a4020u, 0x00020100u, 0u);
    fun_c6_mac_rx_priority_defaults();
    fun_c6_mac_last_rx_defaults();
    return 0;
}

static inline void fun_c6_mac_sniffer_defaults(void)
{
    FUN_C5_MAC_WRITE(FUN_C5_MAC_IRQ_ENABLE, 0u);
    for (unsigned i = 0; i < 4u; ++i) {
        uint32_t filter = 0x600a40d8u + i * 4u;
        fun_c5_mac_update(filter, 0x2440u, 0x285u);
    }
    for (unsigned i = 0; i < 3u; ++i) {
        fun_c5_mac_update(0x600a4004u + i * 8u, 0x80000000u, 0u);
        fun_c5_mac_update(0x600a4060u + i * 8u, 0x10000u, 0u);
        fun_c5_mac_update(0x600a40d8u + i * 4u, 0x450u, 0u);
        fun_c5_mac_update(0x600a4004u + i * 8u, 0x40000000u, i == 1u ? 0x40000000u : 0u);
    }
    fun_c5_mac_update(0x600a40d8u, 0u, 0x00000410u);
    fun_c5_mac_update(0x600a40e4u, 0x0000038fu, 0x00020000u);
    fun_c5_mac_update(0x600a40f4u, 0x0007fe00u, 0x00058600u);
    fun_c5_mac_update(0x600a4098u, 0x0080ffffu, 0x00000101u);
    fun_c5_mac_update(0x600a410cu, 1u, 0u);
    fun_c5_mac_update(0x600a4c7cu, 0x40000u, 0u);
    fun_c5_mac_update(0x600a4c00u, 0xf0u, 0u);
}

static inline void fun_c6_mac_crypto_raw_bypass(void)
{
    for (unsigned off = 0; off <= 0x14u; off += 4u)
        FUN_C5_MAC_WRITE(0x600a4800u + off, 0u);
}

/* C6 single-MPDU receive buffer parser (wdev.o get_sublen_offset: base 84,
 * optional CSI at buf[33..34], per-MPDU length at offset..offset+1, status at
 * offset+4, 802.11 payload at offset+8 = 92, RSSI at buf[0]). */
static inline int fun_c6_mac_receive_view(const uint8_t *buffer, unsigned used,
                                          uint32_t filter_misc,
                                          enum fun_c5_mac_fcs_mode fcs,
                                          fun_c5_mac_receive_packet *out)
{
    if (!buffer || !out || used < 92u ||
        (fcs != FUN_C5_MAC_FCS_STRIPPED && fcs != FUN_C5_MAC_FCS_PRESERVED))
        return FUN_C5_MAC_INVALID;
    unsigned offset = 84u;
    if (filter_misc & 0x00800000u) {
        unsigned csi = (((unsigned)buffer[34] & 3u) << 8) | (unsigned)buffer[33];
        if ((buffer[34] & 4u) || csi) offset += (csi + 3u) & 0x7fcu;
    }
    if (offset > used || used - offset < 8u) return FUN_C5_MAC_INVALID;
    unsigned air = ((unsigned)buffer[offset] | ((unsigned)buffer[offset + 1u] << 8)) & 0x3fffu;
    if (air < 14u) return FUN_C5_MAC_INVALID;
    unsigned body = air - 4u;
    unsigned stored = (fcs == FUN_C5_MAC_FCS_PRESERVED) ? air : body;
    if (used - offset - 8u < stored) return FUN_C5_MAC_INVALID;
    const uint8_t *frame = buffer + offset + 8u;
    uint8_t status = buffer[offset + 4u];
    if (fcs == FUN_C5_MAC_FCS_PRESERVED) {
        uint32_t actual = (uint32_t)frame[body] | ((uint32_t)frame[body + 1u] << 8) |
                          ((uint32_t)frame[body + 2u] << 16) | ((uint32_t)frame[body + 3u] << 24);
        if (fun_c5_mac_frame_crc32(frame, body) != actual) return FUN_C5_MAC_RX_INTEGRITY;
    }
    int candidate = 0;
    if (frame[1] & 0x40u) {
        if ((frame[0] & 12u) != 8u || body < 24u || (frame[1] & 4u)) return FUN_C5_MAC_RX_INTEGRITY;
        unsigned header = 24u;
        if ((frame[1] & 3u) == 3u) header += 6u;
        if (frame[0] & 0x80u) {
            header += 2u;
            if (frame[1] & 0x80u) header += 4u;
        }
        if (body < header + 16u || (frame[22] & 15u) || frame[header + 2u] ||
            (frame[header + 3u] & 63u) != 32u)
            return FUN_C5_MAC_RX_INTEGRITY;
        candidate = 1;
    } else if (status) {
        return FUN_C5_MAC_RX_INTEGRITY;
    }
    fun_c5_mac_receive_packet packet = {
        { frame, body, offset, (int8_t)buffer[0] },
        air, status,
        (uint8_t)(fcs == FUN_C5_MAC_FCS_PRESERVED),
        (uint8_t)(fcs == FUN_C5_MAC_FCS_PRESERVED)
    };
    *out = packet;
    return candidate ? 2 : 1;
}

#endif

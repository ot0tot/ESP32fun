/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of the classic legacy MAC setup from licensed
 * libpp.a hal_mac.o/hal_crypto.o/hal_mac_tx.o. See docs/radio-sources.json. No archive
 * is linked by this header. Changes: caller-owned RX DMA chain, bounded reset
 * handshake, polled operation, no proprietary low-rate mode or OS state.
 * Register field names not established by the evidence remain numeric offsets.
 * Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef ESP32_RADIO_MAC_INIT_H
#define ESP32_RADIO_MAC_INIT_H
#include "io.h"

static inline int esp32_mac_init(uint32_t first_rx_descriptor, unsigned polls)
{
    if (first_rx_descriptor && ((first_rx_descriptor & 3u) ||
        first_rx_descriptor < 0x3ffae000u || first_rx_descriptor > 0x3ffffff4u)) return -2;
    esp32_radio_update(0x3ff73cb8u, 0x17ffu, 0); /* release MAC control gate */
    esp32_radio_update(0x3ff73d24u, 2u, 2u);
    int ready = 0;
    while (polls) {
        --polls;
        if (ESP32_RADIO_READ(0x3ff73d24u) & 1u) { ready = 1; break; }
    }
    if (!ready) return -1;
    ESP32_RADIO_WRITE(0x3ff73c40u, 0);
    ESP32_RADIO_WRITE(0x3ff73c4cu, 0xffffffffu);

    /* TX/RX timing and mode fields. Preserve all bits outside the recovered
     * read-modify-write masks rather than replaying absolute register words. */
    esp32_radio_update(0x3ff73c6cu, 0x80802000u, 0x80802000u);
    esp32_radio_update(0x3ff73c6cu, 0x100u, 0x100u);
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t address = 0x3ff730d8u + 4u*i;
        esp32_radio_update(address, 0x40u, 0x40u);
        esp32_radio_update(address, 0x20u, 0);
    }
    esp32_radio_update(0x3ff73c74u, 8u, 8u);
    for (unsigned i = 0; i < 4; ++i) esp32_radio_update(0x3ff730f8u+4u*i, 0xffff0000u, 0);
    for (unsigned i = 0; i < 2; ++i) {
        esp32_radio_update(0x3ff730f8u+4u*i, 0x01000000u, 0x01000000u);
        esp32_radio_update(0x3ff730f8u+4u*i, 0x04000000u, 0x04000000u);
    }
    esp32_radio_update(0x3ff7310cu, 0xf0u, 0);
    esp32_radio_update(0x3ff73114u, 0x80000000u, 0x80000000u);
    esp32_radio_update(0x3ff73114u, 0x0ff00000u, 0x01b00000u);
    esp32_radio_update(0x3ff73c78u, 3u, 3u);
    esp32_radio_update(0x3ff73d78u, 0xf0u, 0);
    esp32_radio_update(0x3ff73c54u, 0xffu, 4u);
    esp32_radio_update(0x3ff73c54u, 0xff00u, 0x400u);
    for (unsigned i = 0; i < 3; ++i) esp32_radio_update(0x3ff73c1cu+4u*i, 0xfffu, 0xf0u);
    esp32_radio_update(0x3ff73c1cu, 0x80000000u, 0x80000000u);
    esp32_radio_update(0x3ff73c1cu, 0x40000000u, 0x40000000u);
    esp32_radio_update(0x3ff73cacu, 0xf0u, 0x40u);
    esp32_radio_update(0x3ff73c5cu, 0x7fff0000u, 0x7fff0000u);
    esp32_radio_update(0x3ff73c5cu, 0x80000000u, 0x80000000u);
    esp32_radio_update(0x3ff73c88u, 0x0f000000u, 0);
    esp32_radio_update(0x3ff73288u, 2u, 2u);
    esp32_radio_update(0x3ff73084u, 0x80000000u, 0); /* RX remains stopped */

    for (unsigned i = 0; i < 4; ++i) esp32_radio_update(0x3ff730d8u+4u*i, 0x905u, 5u);
    for (unsigned i = 0; i < 3; ++i) {
        esp32_radio_update(0x3ff730d8u+4u*i, 0x110u, 0);
        esp32_radio_update(0x3ff73024u+8u*i, 0x10000u, 0);
        esp32_radio_update(0x3ff73064u+8u*i, 0x10000u, 0);
    }
    /* DMA pointer guard windows and caller-supplied receive descriptor. */
    ESP32_RADIO_WRITE(0x3ff7311cu, 0x3ffae000u);
    ESP32_RADIO_WRITE(0x3ff73124u, 0x3ffae000u);
    ESP32_RADIO_WRITE(0x3ff73118u, 0x400a0000u);
    ESP32_RADIO_WRITE(0x3ff73120u, 0x400a0000u);
    esp32_radio_update(0x3ff73080u, 0xffu, 0);
    ESP32_RADIO_WRITE(0x3ff73088u, first_rx_descriptor);
    esp32_radio_update(0x3ff73080u, 0x20000000u, 0);
    ESP32_RADIO_WRITE(0x3ff7314cu, 0x3000u);
    ESP32_RADIO_WRITE(0x3ff73158u, 0);
    ESP32_RADIO_WRITE(0x3ff73164u, 12);
    esp32_radio_update(0x3ff73148u, 0x800u, 0x800u);
    esp32_radio_update(0x3ff73148u, 0x100u, 0x100u);
    esp32_radio_update(0x3ff7309cu, 0x08000000u, 0x08000000u);

    /* Legacy auto-ACK rate table. Does not enable ACK/address filtering. */
    ESP32_RADIO_WRITE(0x3ff73404u, 0);
    ESP32_RADIO_WRITE(0x3ff73400u, 0);
    ESP32_RADIO_WRITE(0x3ff7340cu, 0x03020100u);
    ESP32_RADIO_WRITE(0x3ff73408u, 0x07060500u);
    ESP32_RADIO_WRITE(0x3ff73414u, 0x0b0b0b0bu);
    ESP32_RADIO_WRITE(0x3ff73410u, 0x0b0b0b0bu);
    ESP32_RADIO_WRITE(0x3ff7341cu, 0x090b0b0bu);
    ESP32_RADIO_WRITE(0x3ff73418u, 0x09090909u);
#if !defined(ESP32_RADIO_SOFTWARE_CCMP) || !ESP32_RADIO_SOFTWARE_CCMP
    /* Native key engine is a separate path. Software CCMP must retain the
     * complete protected MPDU, including frames without a hardware key. */
    ESP32_RADIO_WRITE(0x3ff73800u, 0x30000u);
    ESP32_RADIO_WRITE(0x3ff73804u, 0x30000u);
    for (unsigned i = 0; i < 3; ++i) ESP32_RADIO_WRITE(0x3ff73808u+4u*i, 0);
#endif
    for (unsigned i = 0; i < 8; ++i) {
        uint32_t address = 0x3ff7425cu-60u*i;
        esp32_radio_update(address, 7u, 0);
        esp32_radio_update(address, 8u, 0);
        esp32_radio_update(address, 0x20u, 0x20u);
        esp32_radio_update(address, 0x10u, 0);
    }
    esp32_radio_update(0x3ff73284u, 7u, 0);
    esp32_radio_update(0x3ff73284u, 0x20u, 0x20u);
    ESP32_RADIO_WRITE(0x3ff73c40u, 0x01e839e0u);
    esp32_radio_update(0x3ff7309cu, 0xffu, 2u);
    return 0;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Classic source reconstruction of lmacSetTxFrame, hal_mac_tx_config_edca,
 * mac_tx_set_plcp0/duration, hal_mac_get_txq_state/pmd and queue start.
 * Exact classic archive/disassembly inputs: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt. No vendor calls. */
#ifndef ESP32_RADIO_TX_QUEUE_H
#define ESP32_RADIO_TX_QUEUE_H
#include "mac.h"
static inline int esp32_radio_tx_queue_policy(unsigned slot,uint32_t descriptor,unsigned bytes,
    unsigned aifsn,unsigned backoff,unsigned duration,unsigned no_ack)
{
    if(slot>=4||!esp32_mac_dma_address(descriptor,12)||bytes<24||bytes>1596||
       !aifsn||aifsn>15||backoff>1023||duration>65535||no_ack>1u)return -2;
    uintptr_t plcp=0x3ff73d20u-8u*slot;
    if(ESP32_RADIO_READ(plcp)&0xc0000000u)return -3;
    ESP32_RADIO_WRITE(0x3ff73cc4u,1u<<slot);
    ESP32_RADIO_WRITE(plcp-4u,(aifsn<<24)|(backoff<<12)|0x3ffu);
    /* Native mac_tx_set_plcp0 uses policy0 for an explicit no-ACK frame,
     * policy1 for an ordinary ACK exchange. RA alone does not select it. */
    ESP32_RADIO_WRITE(plcp,(descriptor&0xfffffu)|(no_ack?0x00600000u:0x01600000u));
#ifndef FUN_D4_RADIO_RATE
#define FUN_D4_RADIO_RATE 0u
#endif
    /* Rate code in the same field as esp32_mac_tx_queue;
     * 8-15 is legacy OFDM, response choice follows the C5 mac_tx.h table. */
    static const uint8_t ofdm_response[8]={9,9,10,11,9,9,10,11};
    unsigned rate=FUN_D4_RADIO_RATE,response=rate<8u?rate:ofdm_response[rate-8u];
    ESP32_RADIO_WRITE(0x3ff74258u-60u*slot,0x10000000u|(bytes+4u)|(rate<<12));
    ESP32_RADIO_WRITE(0x3ff7425cu-60u*slot,0x20u|(response<<6));
    ESP32_RADIO_WRITE(0x3ff74268u-60u*slot,duration|(duration<<16));
    esp32_radio_update(plcp-4u,0x02000000u,0x02000000u);
    esp32_radio_update(plcp,0xc0000000u,0xc0000000u);
    return 0;
}
static inline int esp32_radio_tx_queue(unsigned slot,uint32_t descriptor,unsigned bytes,
    unsigned aifsn,unsigned backoff,unsigned duration)
{return esp32_radio_tx_queue_policy(slot,descriptor,bytes,aifsn,backoff,duration,0);}
/* Kind1 is a native queue timeout, not successful TX. Latch PMD before
 * kind2 W1C; ACK status bits are retained raw until independently qualified. */
static inline int esp32_radio_tx_poll(unsigned slot,uint32_t *pmd)
{
    if(slot>=4||!pmd)return -2;
    if(ESP32_RADIO_READ(0x3ff73cc0u)&(1u<<(16u+slot)))return -4;
    if(!(ESP32_RADIO_READ(0x3ff73cc8u)&(1u<<slot)))return 0;
    *pmd=ESP32_RADIO_READ(0x3ff74270u-60u*slot);
    ESP32_RADIO_WRITE(0x3ff73cc4u,1u<<slot);
    return 1;
}
#endif

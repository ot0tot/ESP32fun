/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic chip_sleep_prot_dis, including its
 * ram_enable_agc dispatch. Exact licensed provenance: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * This releases documented native sleep-protection gates; it does not
 * force RX on, program a MAC request or prove successful RF reception. */
#ifndef ESP32_RADIO_RX_REQUEST_H
#define ESP32_RADIO_RX_REQUEST_H
#include "io.h"
#define ESP32_RADIO_RX_SLEEP_GATES 0x07ff8000u
typedef struct {
    uint32_t saved_mac,saved_agc,before_mac,after_mac,failed_address;
    unsigned active;
} esp32_radio_rx_request_state;
/* Call after source MAC/BB/RX controls/coexistence, with MAC DMA stopped.
 * The native channel wrapper disables these gates after channel changes.
 * Its APB60033cb8 register is the same classic MAC DPORT3ff73cb8 register
 * used by the independently qualified source MAC initializer.
 * No waits are required: exactly two RMWs and two readback checks. */
static inline int esp32_radio_rx_request_start(esp32_radio_rx_request_state *s)
{
    if(!s||s->active)return -2;
    s->saved_agc=ESP32_RADIO_READ(0x3ff5c030u);
    s->saved_mac=ESP32_RADIO_READ(0x3ff73cb8u);s->before_mac=s->saved_mac;
    s->active=1;s->failed_address=0;
    esp32_radio_update(0x3ff5c030u,0x100u,0); /* ram_enable_agc */
    esp32_radio_update(0x3ff73cb8u,ESP32_RADIO_RX_SLEEP_GATES,0);
    s->after_mac=ESP32_RADIO_READ(0x3ff73cb8u);
    if(s->after_mac&ESP32_RADIO_RX_SLEEP_GATES){s->failed_address=0x3ff73cb8u;return -4;}
    if(ESP32_RADIO_READ(0x3ff5c030u)&0x100u){s->failed_address=0x3ff5c030u;return -4;}
    return 0;
}
/* Stop MAC DMA/force RF off first. Restore before outer RX/BB state.
 * Preserve every unrelated MAC/AGC field; retain active on mismatch. */
static inline int esp32_radio_rx_request_restore(esp32_radio_rx_request_state *s)
{
    if(!s||!s->active)return -2;
    esp32_radio_update(0x3ff73cb8u,ESP32_RADIO_RX_SLEEP_GATES,s->saved_mac);
    esp32_radio_update(0x3ff5c030u,0x100u,s->saved_agc);
    if((ESP32_RADIO_READ(0x3ff73cb8u)&ESP32_RADIO_RX_SLEEP_GATES)!=
       (s->saved_mac&ESP32_RADIO_RX_SLEEP_GATES)){s->failed_address=0x3ff73cb8u;return -4;}
    if((ESP32_RADIO_READ(0x3ff5c030u)&0x100u)!=(s->saved_agc&0x100u)){
        s->failed_address=0x3ff5c030u;return -4;
    }
    s->active=0;s->failed_address=0;return 0;
}
#endif

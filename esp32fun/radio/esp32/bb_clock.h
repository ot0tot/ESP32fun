/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic mac_enable_bb with explicit ownership.
 * Source references in docs/radio-sources.json. Full license:
 * ../../../licenses/Apache-2.0.txt. No archive or ROM controller called. */
#ifndef ESP32_RADIO_BB_CLOCK_H
#define ESP32_RADIO_BB_CLOCK_H
#include "io.h"
typedef struct {uint32_t saved,failed_address;unsigned active;} esp32_radio_bb_clock_state;
/* Caller owns CPU/APB80, RF forced off, stopped MAC DMA and cold init.
 * Optional EARLY placement must precede ALL PBUS/gain/channel table writes;
 * never pulse again after programming those tables. Native itself invokes
 * this in phy_reg_init late in bb_init; early placement is an explicit
 * source-order diagnostic, not a demonstrated native prerequisite. */
static inline int esp32_radio_bb_clock_start(esp32_radio_bb_clock_state *s)
{
    if(!s||s->active)return -2;
    s->saved=ESP32_RADIO_READ(0x3ff00024u);s->active=1;s->failed_address=0;
    esp32_radio_update(0x3ff00024u,0x10000000u,0x10000000u);
    for(unsigned n=0;n<3;++n){
        esp32_radio_update(0x3ff00024u,2u,0);
        esp32_radio_update(0x3ff00024u,2u,2u);
    }
    if((ESP32_RADIO_READ(0x3ff00024u)&0x10000002u)!=0x10000002u){s->failed_address=0x3ff00024u;return -4;}
    return 0;
}
/* After MAC/RF stop and BEFORE outer power/CPU restoration, restore all
 * dependent tables/controllers first. This restores only BB-owned bits. */
static inline int esp32_radio_bb_clock_restore(esp32_radio_bb_clock_state *s)
{
    if(!s||!s->active)return -2;
    esp32_radio_update(0x3ff00024u,0x10000002u,s->saved);
    if((ESP32_RADIO_READ(0x3ff00024u)&0x10000002u)!=(s->saved&0x10000002u)){
        s->failed_address=0x3ff00024u;return -4;
    }
    s->active=0;s->failed_address=0;return 0;
}
#endif

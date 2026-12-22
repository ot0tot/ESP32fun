/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic ram_set_pbus_mem. Exact licensed inputs,
 * native tables and disassembly hashes: docs/radio-sources.json. Complete license:
 * ../../../licenses/Apache-2.0.txt. No vendor archive/controller called.
 * Cold-reset initialization only, with TX/RX held off. The sequencer RAM is
 * caller-owned until digital reset/power-down; restore() restores registers,
 * not the previous RAM contents. Range readbacks do not qualify RF packets. */
#ifndef ESP32_RADIO_PBUS_PROGRAM_H
#define ESP32_RADIO_PBUS_PROGRAM_H
#include "io.h"
typedef struct {
    uint32_t control,ranges[6];
    unsigned active,words;
} esp32_radio_pbus_program_state;
static const uint32_t esp32_radio_pbus_rxon[]={0x000709ffu,0x001713ffu,0x00f50000u,0x00f60000u};
static const uint32_t esp32_radio_pbus_rxoff[]={0x000401ffu,0x001401ffu,0x001801ffu};
static const uint32_t esp32_radio_pbus_txon[]={0x000403ffu,0x0014f9ffu,0x00f00000u,0x00f10000u,0x00f20000u};
static const uint32_t esp32_radio_pbus_rxon_bt[]={0x000709ffu,0x001717ffu,0x00f50000u,0x00f60000u};
static const uint32_t esp32_radio_pbus_paon[]={0x0044ffffu,0x00f30000u};
static const uint32_t esp32_radio_pbus_paoff[]={0x004401ffu,0x005401ffu};
static const uint32_t esp32_radio_pbus_txon_bt[]={0x000403ffu,0x0014fdffu,0x00f00000u,0x00f10000u,0x00f20000u};
static inline int esp32_radio_pbus_program_start(esp32_radio_pbus_program_state *s)
{
    if(!s||s->active)return -2;
    /* Reject live RF use. Cold diagnostic owns all sequencer entries. */
    if((ESP32_RADIO_READ(0x3ff460a0u)&0x3f00u)!=0x2a00u)return -3;
    static const uint32_t *const tables[]={esp32_radio_pbus_rxon,esp32_radio_pbus_rxoff,
        esp32_radio_pbus_txon,esp32_radio_pbus_rxoff,esp32_radio_pbus_paon,esp32_radio_pbus_paoff,
        esp32_radio_pbus_rxon_bt,esp32_radio_pbus_rxoff,esp32_radio_pbus_txon_bt,
        esp32_radio_pbus_rxoff,esp32_radio_pbus_paon,esp32_radio_pbus_paoff};
    static const uint8_t counts[]={4,3,5,3,2,2,4,3,5,3,2,2};
    s->control=ESP32_RADIO_READ(0x3ff45034u);
    for(unsigned n=0;n<6;++n)s->ranges[n]=ESP32_RADIO_READ(0x3ff46030u+4u*n);
    s->active=1;s->words=0;
    for(unsigned n=0;n<12;++n){
        unsigned first=s->words,last=first+counts[n]-1u,shift=(n&1u)*16u;
        uintptr_t range=0x3ff46030u+4u*(n/2u);
        uint32_t mask=0xffffu<<shift,value=((last<<8)|first)<<shift;
        esp32_radio_update(range,mask,value);
        for(unsigned i=0;i<counts[n];++i){
            ESP32_RADIO_WRITE(0x3ff45038u,tables[n][i]);
            /* Native index[9:0] includes PBUS-RAM bank0x200. Strobe falls
             * after the address write; preserve every other port bit. */
            esp32_radio_update(0x3ff45034u,0x3ff00u,(0x200u+s->words)<<8);
            esp32_radio_update(0x3ff45034u,0x30000u,0);
            ++s->words;
        }
        if((ESP32_RADIO_READ(range)&mask)!=value)return -4;
    }
    return 0;
}
static inline int esp32_radio_pbus_program_restore(esp32_radio_pbus_program_state *s)
{
    if(!s||!s->active)return -2;
    for(unsigned n=6;n;--n)ESP32_RADIO_WRITE(0x3ff46030u+4u*(n-1u),s->ranges[n-1u]);
    ESP32_RADIO_WRITE(0x3ff45034u,s->control);
    for(unsigned n=0;n<6;++n)
        if(ESP32_RADIO_READ(0x3ff46030u+4u*n)!=s->ranges[n])return -4;
    if(ESP32_RADIO_READ(0x3ff45034u)!=s->control)return -4;
    s->active=0;return 0;
}
#endif

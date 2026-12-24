/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic ram_rfpll_set_freq and immutable
 * write_rfpll_sdm/restart_cal/wait_rfpll_cal_end. Exact inputs are recorded
 * in docs/radio-sources.json. Full license: ../../../licenses/Apache-2.0.txt.
 * No vendor archive, whole ROM controller, opaque context or channel-memory
 * replay. Direct SDM diagnostic is not the hardware channel-table algorithm;
 * capacitor correction/channel memory and RF qualification remain separate. */
#ifndef ESP32_RADIO_RFPLL_COLD_H
#define ESP32_RADIO_RFPLL_COLD_H
#include "calibration.h"
typedef struct {uint8_t saved[5],active,dirty,status,sdm[3];unsigned attempts;} esp32_radio_rfpll_state;
static inline unsigned esp32_radio_channel_mhz(unsigned channel)
{return channel>=1&&channel<=13?2407u+5u*channel:channel==14?2484u:0;}
static inline int esp32_radio_rfpll_sdm(unsigned mhz,unsigned xtal,int offset,uint8_t out[3])
{
    if(!out||mhz<2400||mhz>2500||(xtal!=24&&xtal!=26&&xtal!=40)||offset<-32768||offset>32767)return -2;
    /* Preserve the native sequence's IEEE single-precision rounding. Rational
     * truncation differs at low SDM bits; optimize only against this oracle. */
    volatile float fvco=(float)((double)((int)mhz*1024+offset)*4.0/3.0);
    volatile float divider=fvco/(float)(xtal*1024u);
    volatile float part=divider-32.0f;
    for(unsigned i=0;i<3;++i){unsigned byte=(unsigned)part;out[i]=(uint8_t)byte;part=(part-(float)byte)*256.0f;}
    return 0;
}
static inline int esp32_radio_rfpll_start(esp32_radio_rfpll_state *s,unsigned polls)
{
    if(!s||s->active||polls<2)return -2;
    for(unsigned n=0;n<4;++n){unsigned reg=n? n+2u:0u;int r=esp32_analog_read(99,0,(uint8_t)reg,&s->saved[n],polls);if(r)return r;}
    int r=esp32_analog_read(98,1,0,&s->saved[4],polls);if(r)return r;
    s->active=1;s->dirty=0;s->attempts=0;s->status=0;return 0;
}
/* Tune to any 2400..2500 MHz frequency (BLE uses 2402..2480). */
static inline int esp32_radio_rfpll_tune_mhz(esp32_radio_rfpll_state *s,unsigned mhz,unsigned xtal,int offset,unsigned polls)
{
    if(!s||!s->active||polls<2)return -2;
    int r=esp32_radio_rfpll_sdm(mhz,xtal,offset,s->sdm);if(r)return r;
    s->dirty=1;
    r=esp32_analog_write(99,0,0,7,polls);if(r)return r;
    for(unsigned n=0;n<3;++n){r=esp32_analog_write(99,0,(uint8_t)(3+n),s->sdm[n],polls);if(r)return r;}
    r=esp32_analog_write(99,0,0,0x17,polls);if(r)return r;
    /* Native restart_cal edge order: enable6, clear5, set5, clear6. */
    r=esp32_analog_update(98,1,0,0x40,0x40,polls);if(r)return r;
    r=esp32_analog_update(98,1,0,0x20,0,polls);if(r)return r;
    r=esp32_analog_update(98,1,0,0x20,0x20,polls);if(r)return r;
    r=esp32_analog_update(98,1,0,0x40,0,polls);if(r)return r;
    s->attempts=0;
    for(unsigned n=0;n<100;++n){
        ESP32_RADIO_DELAY(20);++s->attempts;
        r=esp32_analog_read(98,1,7,&s->status,polls);if(r)return r;
        if(s->status&0x80u)return 0;
    }
    return ESP32_ANALOG_TIMEOUT;
}
static inline int esp32_radio_rfpll_tune(esp32_radio_rfpll_state *s,unsigned channel,unsigned xtal,int offset,unsigned polls)
{return esp32_radio_rfpll_tune_mhz(s,esp32_radio_channel_mhz(channel),xtal,offset,polls);}
static inline int esp32_radio_rfpll_restore(esp32_radio_rfpll_state *s,unsigned polls)
{
    if(!s||!s->active||polls<2)return -2;
    /* Wait for analog engine before caller may power down after restoration. */
    if(s->dirty){
        int r=esp32_analog_write(99,0,0,7,polls);if(r)return r;
        for(unsigned n=1;n<4;++n){r=esp32_analog_write(99,0,(uint8_t)(n+2),s->saved[n],polls);if(r)return r;}
        r=esp32_analog_write(99,0,0,s->saved[0],polls);if(r)return r;
        r=esp32_analog_write(98,1,0,s->saved[4],polls);if(r)return r;
    }
    s->active=0;s->dirty=0;return 0;
}
#endif

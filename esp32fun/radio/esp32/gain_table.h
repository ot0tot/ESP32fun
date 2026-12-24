/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic ram_gen_rx_gain_table. Exact licensed
 * object/ELF/constant/assembly hashes are recorded in docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No vendor radio archive or ROM PHY controller is called. */
#ifndef ESP32_RADIO_GAIN_TABLE_H
#define ESP32_RADIO_GAIN_TABLE_H
#include <stddef.h>
#include <stdint.h>
#define ESP32_RADIO_RX_GAIN_MAX_ENTRIES 127u
#define ESP32_RADIO_RX_GAIN_WORDS 64u
typedef struct {unsigned entries,last_index,words;} esp32_radio_rx_gain_result;
/* Frozen generic chip constants, not board measurements or saved RF state. */
static const uint16_t esp32_radio_rx_coarse[5]={0,1,5,13,29};
static const uint8_t esp32_radio_wifi_gain_sweep[12]={0,4,48,52,56,64,68,72,80,84,88,92};
static const int8_t esp32_radio_wifi_gain_steps[12]={5,9,6,5,3,6,5,4,6,4,5,0};
static const uint8_t esp32_radio_bt_gain_sweep[9]={0,4,48,52,56,64,68,80,84};
static const int8_t esp32_radio_bt_gain_steps[9]={5,9,6,5,3,6,9,12,0};
/* Each entry is a native 16-bit RF/coarse/fine gain code, low-half first.
 * The terminal gain > lpf_max is INCLUDED; last_index is not a count.
 * Signed steps are compared against the unsigned running gain, exactly as
 * l8ui+sext+branch in the native code. A negative step never matches.
 * Native coarse lookup has only five entries, so reject lpf_max>28 and
 * max_bb>29 rather than read past it. The native 127-entry guard's magic
 * return85 is not a valid count: this bounded source returns -3 instead.
 * Caller storage, result and sweep/step inputs must be disjoint. Two passes
 * avoid partial output on capacity failure. Returns0/-1capacity/-2invalid/
 * -3native iteration bound. Outputs are unchanged on failure. */
static inline int esp32_radio_rx_gain_generate(uint32_t *table,size_t words,
    unsigned lpf_max,const uint8_t *sweep,const int8_t *steps,unsigned sweep_count,
    unsigned max_bb,esp32_radio_rx_gain_result *result)
{
    if(!table||!result||!sweep||!steps||!sweep_count||sweep_count>12u||lpf_max>28u||max_bb>29u)return -2;
    unsigned entries=0;
    for(unsigned pass=0;pass<2u;++pass){
        unsigned gain=0,segment=0,index=0;
        for(;;){
            if((int)gain==(int)steps[segment]&&segment+1u<sweep_count){
                do{++segment;}while(!steps[segment]&&segment+1u<sweep_count);
                gain=segment+1u<sweep_count?0u:max_bb;
            }
            unsigned coarse=gain/6u;
            if(coarse>=5u)return -2;
            unsigned code=((unsigned)sweep[segment]<<8)+(esp32_radio_rx_coarse[coarse]<<3)+gain%6u;
            if(pass){
                if(!(index&1u))table[index/2u]=code&65535u;
                else table[index/2u]|=(uint32_t)(code&65535u)<<16;
            }
            ++index;
            if(gain>lpf_max)break;
            if(index==ESP32_RADIO_RX_GAIN_MAX_ENTRIES)return -3;
            gain=(gain+1u)&255u;
        }
        if(!pass){entries=index;if(words<(entries+1u)/2u)return -1;}
    }
    esp32_radio_rx_gain_result next={entries,entries-1u,(entries+1u)/2u};*result=next;return 0;
}
/* offset shortens the END of the Wi-Fi RF sweep, not its beginning. */
static inline int esp32_radio_wifi_rx_gain_generate(uint32_t *table,size_t words,
    unsigned offset,esp32_radio_rx_gain_result *result)
{
    if(offset>11u)return -2;
    return esp32_radio_rx_gain_generate(table,words,offset>2u?28u:22u,
        esp32_radio_wifi_gain_sweep,esp32_radio_wifi_gain_steps,12u-offset,0,result);
}
static inline int esp32_radio_bt_rx_gain_generate(uint32_t *table,size_t words,
    esp32_radio_rx_gain_result *result)
{
    return esp32_radio_rx_gain_generate(table,words,28u,esp32_radio_bt_gain_sweep,
        esp32_radio_bt_gain_steps,9u,6u,result);
}
#ifdef ESP32FUN_ESP32
#include "gain_cold.h"
/* Native set_rx_gain_table's inclusive AGC last-index and correction gates.
 * Caller must restore outer digital/FE state or power down after use. */
static inline int esp32_radio_rx_gain_enable_wifi(unsigned last_index)
{
    if(last_index>=ESP32_RADIO_RX_GAIN_MAX_ENTRIES)return -2;
    esp32_radio_update(0x3ff5c02cu,0x7f00u,last_index<<8);
    esp32_radio_update(0x3ff450dcu,0x800u,0x800u);
    esp32_radio_update(0x3ff450dcu,0x1000u,0x1000u);
    esp32_radio_update(0x3ff450dcu,0x08000000u,0x08000000u);
    esp32_radio_update(0x3ff450dcu,0x10000000u,0x10000000u);
    return ((ESP32_RADIO_READ(0x3ff5c02cu)>>8)&127u)==last_index &&
        (ESP32_RADIO_READ(0x3ff450dcu)&0x18001800u)==0x18001800u?0:-4;
}
/* Explicit DIAGNOSTIC neutral corrections: RF I/Q=256, BB I/Q=256, IQ=0.
 * IQ0 encodes signed gain0/phase0 in the native 5+6-bit RX IQ field.
 * These values are NOT measured calibration. No capture or hidden board
 * state is consumed. This only writes entries; caller owns RF power/clock,
 * AGC maximum-index registers and whether correction application is enabled.
 * Validate every code before the first MMIO write. */
static inline int esp32_radio_rx_gain_install_neutral(const uint32_t *table,
    size_t words,unsigned entries,unsigned first_index)
{
    if(!table||!entries||entries>ESP32_RADIO_RX_GAIN_MAX_ENTRIES||
       words<(entries+1u)/2u||first_index>255u||entries>256u-first_index)return -2;
    for(unsigned i=0;i<entries;++i)
        if(((table[i/2u]>>(16u*(i&1u)))&65535u)>32767u)return -2;
    for(unsigned i=0;i<entries;++i){
        unsigned gain=(table[i/2u]>>(16u*(i&1u)))&65535u;uint32_t high,low;
        if(esp32_radio_rx_gain_pack(gain,256,256,256,256,0,&high,&low))return -2;
        if(esp32_radio_gain_write(first_index+i,high,low))return -2;
    }
    return 0;
}
#endif
#endif

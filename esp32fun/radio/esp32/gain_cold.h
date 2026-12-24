/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of ram_write_gain_mem, wr_rx_gain_mem and mac_enable_bb; exact
 * archive/object inputs in docs/radio-sources.json. Full Apache license:
 * ../../../licenses/Apache-2.0.txt. No vendor archive or controller called.
 * This write primitive does not supply an RX gain table or calibration. */
#ifndef ESP32_RADIO_GAIN_COLD_H
#define ESP32_RADIO_GAIN_COLD_H
#include "io.h"
/* Native wr_rx_gain_mem field layout. All corrections are explicit caller
 * inputs; supplying neutral values does not count as measured calibration. */
static inline int esp32_radio_rx_gain_pack(unsigned gain,unsigned rf_i,unsigned rf_q,
    unsigned bb_i,unsigned bb_q,unsigned iq_correction,uint32_t *high,uint32_t *low)
{
    if(!high||!low||gain>32767u||rf_i>511u||rf_q>511u||bb_i>511u||bb_q>511u||iq_correction>2047u)return -2;
    *high=(gain<<17)|(rf_q<<8)|(bb_q>>1);
    *low=(rf_i<<22)|((bb_q&1u)<<31)|(bb_i<<13)|(iq_correction<<2);return 0;
}
static inline int esp32_radio_gain_write(unsigned index,uint32_t high,uint32_t low)
{
    if(index>255u)return -2;
    ESP32_RADIO_WRITE(0x3ff45038u,low);
    esp32_radio_update(0x3ff45034u,0x3ffffu,(index<<8)|0x100f0u);
    ESP32_RADIO_WRITE(0x3ff45038u,high);
    esp32_radio_update(0x3ff45034u,0x3ffffu,(index<<8)|0x1000fu);
    esp32_radio_update(0x3ff45034u,0x30000u,0);return 0;
}
static inline void esp32_radio_baseband_clock_enable(void)
{
    esp32_radio_update(0x3ff00024u,1u<<28,1u<<28);
    for(unsigned n=0;n<3;++n){esp32_radio_update(0x3ff00024u,2u,0);esp32_radio_update(0x3ff00024u,2u,2u);}
}
#endif

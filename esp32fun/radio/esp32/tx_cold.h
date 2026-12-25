/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic set_tx_gain_table, tx_paon_set,
 * tx_delay_cfg(false)'s Wi-Fi fields and write_wifi_dig_gain. The Bluetooth
 * IFS callback is excluded: its separately gated peripheral is not owned.
 * Exact inputs and limits: docs/radio-sources.json. No vendor archive/controller call.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * Explicit caller corrections and gain codes are not measured calibration. */
#ifndef ESP32_RADIO_TX_COLD_H
#define ESP32_RADIO_TX_COLD_H
#include "gain_cold.h"
typedef struct {uint32_t address,mask;} esp32_radio_tx_field;
static const esp32_radio_tx_field esp32_radio_tx_fields[]={
    {0x3ff46000u,0x03fc0000u},{0x3ff46004u,0xffffffffu},{0x3ff46008u,0xffffffffu},
    {0x3ff5d000u,0x1ffff800u},{0x3ff46048u,0xff00u},{0x3ff5c400u,0x70000u},
    {0x3ff450d0u,0x40000000u},{0x3ff450c4u,0xffffffffu},{0x3ff450c8u,0xffffffffu},
    {0x3ff4e054u,255u},{0x3ff5d030u,1023u},{0x3ff450f0u,511u}
};
#define ESP32_RADIO_TX_FIELDS (sizeof(esp32_radio_tx_fields)/sizeof(esp32_radio_tx_fields[0]))
typedef struct {uint32_t saved[ESP32_RADIO_TX_FIELDS],failed;unsigned active;} esp32_radio_tx_state;
/* Native four 9-bit DC codes, 11-bit IQ correction, 7-bit PA and 9-bit BB
 * gain (matches C3 legacy/mac_tx.h, ble_c3/tx_gain.h, and S3 xtensa/mac_tx.h;
 * bits 18:17 carry dc[3][1:0], so pa must stay within 0..127). */
static inline int esp32_radio_tx_gain_pack(unsigned pa,unsigned bb,const uint16_t dc[4],
    unsigned iq,uint32_t *high,uint32_t *low)
{
    if(!dc||!high||!low||pa>127u||bb>511u||iq>2047u)return -2;
    for(unsigned i=0;i<4;++i)if(dc[i]>511u)return -2;
    *high=((uint32_t)dc[0]<<12)|((uint32_t)dc[1]<<3)|(dc[2]>>6)|(iq<<21);
    *low=((uint32_t)dc[3]<<17)|((uint32_t)dc[2]<<26)|(pa<<10)|((bb>>6)&7u)|((bb&63u)<<3);
    return 0;
}
/* RF must be forced off and MAC DMA stopped. Gain RAM110..117 is owned
 * until digital reset/power-down, as for the RX and sequencer RAM stages. */
static inline int esp32_radio_tx_start(esp32_radio_tx_state *s,unsigned pa,unsigned bb,
    const uint16_t dc[4],unsigned iq,int digital)
{
    uint32_t high=0,low=0;
    if(!s||s->active||digital<-128||digital>30||esp32_radio_tx_gain_pack(pa,bb,dc,iq,&high,&low))return -2;
    if((ESP32_RADIO_READ(0x3ff460a0u)&0x3f00u)!=0x2a00u)return -3;
    for(unsigned i=0;i<ESP32_RADIO_TX_FIELDS;++i)s->saved[i]=ESP32_RADIO_READ(esp32_radio_tx_fields[i].address);
    s->active=1;s->failed=0;
    esp32_radio_update(0x3ff5d000u,0x1ffff800u,0x0f7e8000u);
    esp32_radio_update(0x3ff46048u,0xff00u,0xa400u);
    esp32_radio_update(0x3ff5c400u,0x70000u,0);
    esp32_radio_update(0x3ff450d0u,0x40000000u,0);
    ESP32_RADIO_WRITE(0x3ff450c4u,1000000u);ESP32_RADIO_WRITE(0x3ff450c8u,1000000u);
    esp32_radio_update(0x3ff4e054u,255u,100u);
    esp32_radio_update(0x3ff5d030u,1023u,100u);
    esp32_radio_update(0x3ff450f0u,511u,100u);
    esp32_radio_update(0x3ff5d000u,0x1f800000u,0x0f000000u);
    esp32_radio_update(0x3ff46000u,0x03fc0000u,0x01b80000u);
    for(unsigned i=110;i<118;++i)esp32_radio_gain_write(i,high,low);
    uint32_t d=(uint8_t)digital;d*=0x01010101u;
    ESP32_RADIO_WRITE(0x3ff46004u,d);ESP32_RADIO_WRITE(0x3ff46008u,d);
    const uint32_t expected[]={0x01b80000u,d,d,0x0f7e8000u,0xa400u,0,0,
        1000000u,1000000u,100u,100u,100u};
    for(unsigned i=0;i<ESP32_RADIO_TX_FIELDS;++i){
        const esp32_radio_tx_field *f=esp32_radio_tx_fields+i;
        if((ESP32_RADIO_READ(f->address)&f->mask)!=expected[i]){s->failed=f->address;return -4;}
    }
    return 0;
}
static inline int esp32_radio_tx_restore(esp32_radio_tx_state *s)
{
    if(!s||!s->active)return -2;
    for(unsigned n=ESP32_RADIO_TX_FIELDS;n;--n){
        const esp32_radio_tx_field *f=esp32_radio_tx_fields+n-1;
        esp32_radio_update(f->address,f->mask,s->saved[n-1]);
    }
    for(unsigned i=0;i<ESP32_RADIO_TX_FIELDS;++i){
        const esp32_radio_tx_field *f=esp32_radio_tx_fields+i;
        if((ESP32_RADIO_READ(f->address)&f->mask)!=(s->saved[i]&f->mask)){s->failed=f->address;return -4;}
    }
    s->active=0;return 0;
}
#endif

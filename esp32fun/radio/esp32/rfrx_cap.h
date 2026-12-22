/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic get_lna_vga_dcap_val and
 * chip_v7_rxmax_ext_ana(0); licensed inputs and hashes: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * Live PLL capacitor input, not a captured table or DC/IQ calibration.
 * No vendor archive, ROM controller or transmit stage is invoked. */
#ifndef ESP32_RADIO_RFRX_CAP_H
#define ESP32_RADIO_RFRX_CAP_H
#include "analog.h"
typedef struct {
    uint32_t saved_enable;
    uint8_t saved[2],cap,lna_code,vga_code,actual_lna,actual_vga;
    uint8_t active,saved_mask,dirty_mask,failed_block,failed_reg;
} esp32_radio_rfrx_cap_state;
/* Native signed truncation toward zero, then saturation to0..15. The
 * assembly mulsh/shift/sign-adjust constants implement divisors227/207.
 * Outputs are complete block100/host0 register4/7 bytes, including bit6.
 * Extension modes2/3 and measured calibration remain outside this stage. */
static inline int esp32_radio_rfrx_cap_values(unsigned cap,uint8_t *lna,uint8_t *vga)
{
    if(cap>255u||!lna||!vga||lna==vga)return -2;
    int numerator=(int)cap*24-340;
    int l=numerator<0?-((-numerator)/227):numerator/227;
    int v=((int)cap*23+29)/207;
    if(l<0)l=0;else if(l>15)l=15;
    if(v>15)v=15;
    *lna=(uint8_t)(0x40|l);*vga=(uint8_t)(0x40|v);return 0;
}
/* Cold diagnostic owner only: CPU/APB80, analog bus configured, final PLL
 * tune/calibration complete, RF forced off and no MAC DMA. State becomes
 * active before the first bus transaction, including ambiguous timeout.
 * On error the caller MUST restore before releasing outer analog/power
 * ownership. Dirty is marked before a write, since a timed-out command
 * may already have changed its register. */
static inline int esp32_radio_rfrx_cap_start(esp32_radio_rfrx_cap_state *s,unsigned polls)
{
    if(!s||s->active||polls<2u)return -2;
    s->saved_enable=ESP32_RADIO_READ(ESP32_ANALOG_ENABLE);
    s->active=1;s->saved_mask=s->dirty_mask=0;s->failed_block=100;s->failed_reg=4;
    int r=esp32_analog_read(100,0,4,&s->saved[0],polls);if(r)return r;s->saved_mask|=1u;
    s->failed_reg=7;r=esp32_analog_read(100,0,7,&s->saved[1],polls);if(r)return r;s->saved_mask|=2u;
    s->failed_block=98;s->failed_reg=5;
    r=esp32_analog_read(98,1,5,&s->cap,polls);if(r)return r;
    r=esp32_radio_rfrx_cap_values(s->cap,&s->lna_code,&s->vga_code);if(r)return r;
    s->failed_block=100;s->failed_reg=4;s->dirty_mask|=1u;
    r=esp32_analog_write(100,0,4,s->lna_code,polls);if(r)return r;
    s->failed_reg=7;s->dirty_mask|=2u;
    r=esp32_analog_write(100,0,7,s->vga_code,polls);if(r)return r;
    s->failed_reg=4;r=esp32_analog_read(100,0,4,&s->actual_lna,polls);if(r)return r;
    if(s->actual_lna!=s->lna_code)return -4;
    s->failed_reg=7;r=esp32_analog_read(100,0,7,&s->actual_vga,polls);if(r)return r;
    if(s->actual_vga!=s->vga_code)return -4;
    s->failed_block=s->failed_reg=0;return 0;
}
/* Restore only changed RX analog registers, in reverse order. Both used
 * bus engines must be idle before undoing an interrupted transfer's block
 * enable state. On any failure retain active/dirty ownership for retry. */
static inline int esp32_radio_rfrx_cap_restore(esp32_radio_rfrx_cap_state *s,unsigned polls)
{
    if(!s||!s->active||polls<2u)return -2;
    unsigned budget=polls;
    if(esp32_radio_wait_clear(ESP32_ANALOG_COMMAND,ESP32_ANALOG_BUSY,&budget))return -1;
    budget=polls;
    if(esp32_radio_wait_clear(ESP32_ANALOG_COMMAND+4u,ESP32_ANALOG_BUSY,&budget))return -1;
    for(unsigned n=2;n;--n){
        unsigned i=n-1u,mask=1u<<i;
        if(!(s->dirty_mask&mask))continue;
        if(!(s->saved_mask&mask))return -2;
        s->failed_block=100;s->failed_reg=(uint8_t)(i?7:4);
        int r=esp32_analog_write(100,0,s->failed_reg,s->saved[i],polls);if(r)return r;
        uint8_t actual=0;r=esp32_analog_read(100,0,s->failed_reg,&actual,polls);if(r)return r;
        if(actual!=s->saved[i])return -4;
        s->dirty_mask=(uint8_t)(s->dirty_mask&~mask);
    }
    ESP32_RADIO_WRITE(ESP32_ANALOG_ENABLE,s->saved_enable);
    if(ESP32_RADIO_READ(ESP32_ANALOG_ENABLE)!=s->saved_enable)return -4;
    s->active=s->saved_mask=s->failed_block=s->failed_reg=0;return 0;
}
#endif

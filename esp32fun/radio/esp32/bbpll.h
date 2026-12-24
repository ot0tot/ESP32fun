/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from ESP-IDF classic clk_tree_ll.h: bounded analog transactions,
 * CPU stays on XTAL, 320 MHz only, explicit saved state. Full license:
 * ../../../licenses/Apache-2.0.txt. This is a clock prerequisite, not PHY
 * initialization or evidence of RF readiness. Single-core cold owner only. */
#ifndef ESP32_RADIO_BBPLL_H
#define ESP32_RADIO_BBPLL_H
#include "analog.h"
typedef struct { uint32_t options; uint8_t values[10]; unsigned saved; } esp32_radio_bbpll_state;
static const uint8_t esp32_bbpll_regs[10] = {0,1,4,10,12,11,9,2,3,5};
static inline int esp32_radio_bbpll_320(esp32_radio_bbpll_state *state, unsigned xtal, unsigned polls)
{
    if (!state || (xtal!=24u && xtal!=26u && xtal!=40u)) return -2;
    /* Never retune a live CPU PLL. Source selection remains unchanged. */
    if ((ESP32_RADIO_READ(0x3ff48070u)>>27)&3u) return -3;
    state->saved=0;
    state->options=ESP32_RADIO_READ(0x3ff48000u);
    ESP32_RADIO_WRITE(0x3ff48000u,state->options & ~0x540u);
    for(unsigned i=0;i<10;++i) {
        if(esp32_analog_read(102,4,esp32_bbpll_regs[i],&state->values[i],polls)) return -1;
    }
    state->saved=1;
    uint8_t values[10]={0x18,0x20,0x9a,0,0,0x43,0x84,0,32,0xc6};
    if(xtal!=40u) { values[7]=(uint8_t)(0xc0u+(xtal==26u?12u:11u)); values[8]=224; values[9]=0x40; }
    for(unsigned i=0;i<10;++i)
        if(esp32_analog_write(102,4,esp32_bbpll_regs[i],values[i],polls)) return -1;
    /* Covers the documented 80 us RC-slow / 160 us 32-kHz startup bounds. */
    ESP32_RADIO_DELAY(160);
    return 0;
}
static inline int esp32_radio_bbpll_restore(esp32_radio_bbpll_state *state,unsigned polls)
{
    if(!state || !state->saved) return -2;
    if((ESP32_RADIO_READ(0x3ff48070u)>>27)&3u) return -3;
    for(unsigned i=0;i<10;++i)
        if(esp32_analog_write(102,4,esp32_bbpll_regs[i],state->values[i],polls)) return -1;
    ESP32_RADIO_WRITE(0x3ff48000u,state->options);
    state->saved=0;
    return 0;
}
#endif

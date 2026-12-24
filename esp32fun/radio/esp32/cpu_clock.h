/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from ESP-IDF classic rtc_clk.c/clk_tree_ll.h and uart_ll.h.
 * Changes: fixed CPU80/APB80 baseline, no RTOS, saved-state restoration and
 * UART0 divider rescaling before any new output. BBPLL320 must already be
 * configured; this function refuses to retune a live PLL CPU. Full license:
 * ../../../licenses/Apache-2.0.txt. See docs/radio-sources.json. */
#ifndef ESP32_RADIO_CPU_CLOCK_H
#define ESP32_RADIO_CPU_CLOCK_H
#include "io.h"
#ifndef ESP32_RADIO_CPU_MHZ_SET
extern void fun_rom_set_cpu_mhz(uint32_t);
#define ESP32_RADIO_CPU_MHZ_SET(mhz) fun_rom_set_cpu_mhz(mhz)
#endif
typedef struct {
    uint32_t clock,period,bias,tick,apb_store,uart_div;
    unsigned old_mhz,active;
} esp32_radio_cpu_state;
static inline int esp32_radio_cpu80_start(esp32_radio_cpu_state *s,unsigned xtal)
{
    if(!s || (xtal!=24 && xtal!=26 && xtal!=40))return -2;
    uint32_t clock=ESP32_RADIO_READ(0x3ff48070u);
    if((clock>>27)&3u)return -3;
    unsigned old_mhz=xtal/((ESP32_RADIO_READ(0x3ff66000u)&1023u)+1u);
    if(!old_mhz)return -2;
    s->clock=clock;s->old_mhz=old_mhz;s->active=0;
    s->period=ESP32_RADIO_READ(0x3ff0003cu);
    s->bias=ESP32_RADIO_READ(0x3ff4807cu);
    s->tick=ESP32_RADIO_READ(0x3ff66008u);
    s->apb_store=ESP32_RADIO_READ(0x3ff480b4u);
    s->uart_div=ESP32_RADIO_READ(0x3ff40014u);
    uint32_t uart=s->uart_div;
    if(ESP32_RADIO_READ(0x3ff40020u)&(1u<<27)) {
        uint32_t q16=((uart&0xfffffu)<<4)|((uart>>20)&15u);
        q16=(uint32_t)(((uint64_t)q16*80u+old_mhz/2u)/old_mhz);
        if((q16>>4)>0xfffffu)return -2;
        uart=(uart&0xff000000u)|(q16>>4)|((q16&15u)<<20);
    }
    /* Drain queued diagnostic bytes before changing their APB baud clock. */
    ESP32_RADIO_DELAY(20000);
    ESP32_RADIO_WRITE(0x3ff0003cu,0);
    esp32_radio_update(0x3ff4807cu,7u<<11,4u<<11); /* SDK DIG_DBIAS_80M_160M */
    ESP32_RADIO_WRITE(0x3ff66008u,79);
    esp32_radio_update(0x3ff48070u,3u<<27,1u<<27);
    ESP32_RADIO_CPU_MHZ_SET(80);
    ESP32_RADIO_WRITE(0x3ff480b4u,0x4c4b4c4bu); /* duplicated 80 MHz >> 12 */
    ESP32_RADIO_WRITE(0x3ff40014u,uart);
    s->active=1;
    ESP32_RADIO_DELAY(160);
    return 0;
}
static inline int esp32_radio_cpu_restore(esp32_radio_cpu_state *s)
{
    if(!s || !s->active)return -2;
    ESP32_RADIO_DELAY(20000);
    ESP32_RADIO_WRITE(0x3ff48070u,s->clock);
    ESP32_RADIO_CPU_MHZ_SET(s->old_mhz);
    ESP32_RADIO_WRITE(0x3ff40014u,s->uart_div);
    ESP32_RADIO_WRITE(0x3ff0003cu,s->period);
    ESP32_RADIO_WRITE(0x3ff66008u,s->tick);
    ESP32_RADIO_WRITE(0x3ff480b4u,s->apb_store);
    ESP32_RADIO_WRITE(0x3ff4807cu,s->bias);
    s->active=0;
    return 0;
}
#endif

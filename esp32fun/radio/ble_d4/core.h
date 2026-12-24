/* SPDX-License-Identifier: MIT */
/* ESP32 (D4) BT block power, clock and reset for the RW BLE 8.0.9 core.
 * Clock and reset bits are the ESP-IDF v5.3.1 dport_reg.h values
 * (DPORT_WIFI_CLK_BT_EN 0x61<<11; BTBB/BTMAC/RW_BTMAC/RW_BTLP reset bits 3,
 * 4, 9, 10). The core register offsets are those the SDK peripheral reads
 * back natively: version 08000900 at +0x04, base time at +0x1c. */
#ifndef FUN_BLE_D4_CORE_H
#define FUN_BLE_D4_CORE_H
#include "../esp32/power.h"
#define FUN_BLE_D4_BASE 0x3ff71200u
#define FUN_BLE_D4_CNTL (FUN_BLE_D4_BASE+0x00u)
#define FUN_BLE_D4_VERSION (FUN_BLE_D4_BASE+0x04u)
#define FUN_BLE_D4_CONF (FUN_BLE_D4_BASE+0x08u)
#define FUN_BLE_D4_INTCNTL (FUN_BLE_D4_BASE+0x0cu)
#define FUN_BLE_D4_INTSTAT (FUN_BLE_D4_BASE+0x10u)
#define FUN_BLE_D4_INTRAW (FUN_BLE_D4_BASE+0x14u)
#define FUN_BLE_D4_INTACK (FUN_BLE_D4_BASE+0x18u)
#define FUN_BLE_D4_BASETIME (FUN_BLE_D4_BASE+0x1cu)
#define FUN_BLE_D4_FINETIME (FUN_BLE_D4_BASE+0x20u)
#define FUN_BLE_D4_BREDR_CNTL 0x3ff71000u
#define FUN_BLE_D4_BREDR_VERSION 0x3ff71004u
/* r_ea_time_get_halfslot_rounded: the arbiter's clock is the BR/EDR core's
 * native clock (312.5 us half-slots), latched by writing bit 31. */
#define FUN_BLE_D4_NATIVE_CLOCK 0x3ff7101cu
#define FUN_BLE_D4_NATIVE_FINE 0x3ff71020u
#define FUN_BLE_D4_EM 0x3ffb0000u
#define FUN_BLE_D4_VERSION_809 0x08000900u
#define FUN_BLE_D4_CLOCK_MASK (0x61u<<11)
#define FUN_BLE_D4_RESET_MASK ((1u<<3)|(1u<<4)|(1u<<9)|(1u<<10))
typedef struct { esp32_radio_power_state saved; unsigned active; } fun_ble_d4_core;
/* Latch and read a clock register (bit 31 clears when the sample is ready). */
static inline int fun_ble_d4_clock_sample(uint32_t address,uint32_t *value,unsigned polls)
{
    ESP32_RADIO_WRITE(address,(ESP32_RADIO_READ(address)&0x7fffffffu)|0x80000000u);
    while(polls--){uint32_t v=ESP32_RADIO_READ(address);if(!(v&0x80000000u)){*value=v;return 0;}}
    return -1;
}
/* BT clock on and BT reset pulsed, with the radio already powered and the
 * PLL running (the BT clocks do not run without it). Returns 0 when
 * the core reports 8.0.9 and the native clock advances. */
static inline int fun_ble_d4_core_clock(fun_ble_d4_core *c)
{
    if(c->active)return -3;
    c->saved=esp32_radio_power_snapshot();
    esp32_radio_update(ESP32_RADIO_CLOCK,FUN_BLE_D4_CLOCK_MASK,FUN_BLE_D4_CLOCK_MASK);
    esp32_radio_update(ESP32_RADIO_RESET,FUN_BLE_D4_RESET_MASK,FUN_BLE_D4_RESET_MASK);
    esp32_radio_update(ESP32_RADIO_RESET,FUN_BLE_D4_RESET_MASK,0);
    c->active=1;
    if(ESP32_RADIO_READ(FUN_BLE_D4_VERSION)!=FUN_BLE_D4_VERSION_809)return -4;
    uint32_t t0=0,t1=0;
    if(fun_ble_d4_clock_sample(FUN_BLE_D4_NATIVE_CLOCK,&t0,1000))return -6;
    ESP32_RADIO_DELAY(2000);
    if(fun_ble_d4_clock_sample(FUN_BLE_D4_NATIVE_CLOCK,&t1,1000))return -6;
    return t1!=t0?0:-5;
}
/* Power the radio first, then the BT clock (no PLL: clocks stop). */
static inline int fun_ble_d4_core_start(fun_ble_d4_core *c)
{
    if(c->active)return -3;
    esp32_radio_power_state saved=esp32_radio_power_snapshot();
    if(!esp32_radio_power_on())return -1;
    int r=fun_ble_d4_core_clock(c);c->saved=saved;return r;
}
/* BT reset asserted and the BT clock restored; the radio power stays with
 * its owner (rf.h cleanup). */
static inline int fun_ble_d4_core_release(fun_ble_d4_core *c)
{
    if(!c->active)return 0;
    esp32_radio_update(ESP32_RADIO_RESET,FUN_BLE_D4_RESET_MASK,FUN_BLE_D4_RESET_MASK);
    esp32_radio_update(ESP32_RADIO_CLOCK,FUN_BLE_D4_CLOCK_MASK,c->saved.clock);
    esp32_radio_update(ESP32_RADIO_RESET,FUN_BLE_D4_RESET_MASK,c->saved.reset);
    c->active=0;
    return (ESP32_RADIO_READ(ESP32_RADIO_CLOCK)&FUN_BLE_D4_CLOCK_MASK)==(c->saved.clock&FUN_BLE_D4_CLOCK_MASK)?0:-1;
}
static inline int fun_ble_d4_core_stop(fun_ble_d4_core *c)
{
    if(!c->active)return 0;
    esp32_radio_update(ESP32_RADIO_RESET,FUN_BLE_D4_RESET_MASK,FUN_BLE_D4_RESET_MASK);
    esp32_radio_update(ESP32_RADIO_CLOCK,FUN_BLE_D4_CLOCK_MASK,c->saved.clock);
    esp32_radio_update(ESP32_RADIO_RESET,FUN_BLE_D4_RESET_MASK,c->saved.reset);
    esp32_radio_power_restore(c->saved);c->active=0;
    return (ESP32_RADIO_READ(ESP32_RADIO_CLOCK)&FUN_BLE_D4_CLOCK_MASK)==(c->saved.clock&FUN_BLE_D4_CLOCK_MASK)?0:-1;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source adaptation of ESP32-C3 bt_bb_v2.o and bt_rw_v9.o register primitives.
 * ESP32-S3: the same functions traced from the pinned S3 libbtbb.a bt_bb_v2.o
 * (same registers; the values that differ are FUN_BLE_BB_S3 below).
 * Source references in docs/radio-sources.json. No vendor archive or
 * ROM controller is called. Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_BLE_C3_BB_H
#define FUN_BLE_C3_BB_H
#include <stdint.h>
#if defined(FUN_TARGET_NAME) && !defined(ESP32FUN_ESP32C3) && !defined(ESP32FUN_ESP32S3)
#error "This Bluetooth baseband map has evidence for ESP32-C3 and ESP32-S3 only"
#endif
#if defined(ESP32FUN_ESP32S3) || defined(FUN_BLE_BB_FORCE_S3)
#define FUN_BLE_BB_S3 1
#else
#define FUN_BLE_BB_S3 0
#endif
#ifndef FUN_BLE_C3_READ32
#define FUN_BLE_C3_READ32(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
#ifndef FUN_BLE_C3_WRITE32
#if defined(__XTENSA__)
#define FUN_BLE_C3_WRITE32(address,value) do { \
    __asm__ volatile("memw":::"memory"); \
    *(volatile uint32_t *)(uintptr_t)(address)=(value); \
    __asm__ volatile("memw":::"memory"); \
} while(0)
#else
#define FUN_BLE_C3_WRITE32(address,value) do { \
    *(volatile uint32_t *)(uintptr_t)(address)=(value); \
    __asm__ volatile("fence iorw,iorw":::"memory"); \
} while(0)
#endif
#endif
static inline void fun_ble_c3_update(uintptr_t address,uint32_t keep,uint32_t value)
{ FUN_BLE_C3_WRITE32(address,(FUN_BLE_C3_READ32(address)&keep)|value); }

static inline void fun_ble_c3_correlation(void)
{
    fun_ble_c3_update(0x60011064u,0xfc0fffffu,0x200000u);
    fun_ble_c3_update(0x60011064u,0xfff03fffu,0x8000u);
    fun_ble_c3_update(0x60011064u,0xffffc0ffu,FUN_BLE_BB_S3?0x700u:0x900u);
    fun_ble_c3_update(0x60011064u,0xffffff03u,4u);
    fun_ble_c3_update(0x60011068u,0x03ffffffu,0x10000000u);
    fun_ble_c3_update(0x60011068u,0xfffff81fu,0x60u);
    fun_ble_c3_update(0x60011068u,0xfc0fffffu,0xd00000u);
    fun_ble_c3_update(0x60011068u,0xfff00fffu,0xa1000u);
    fun_ble_c3_update(0x60011068u,0xffffffffu,0x800u);
}
static inline void fun_ble_c3_phase_offset(void)
{
    fun_ble_c3_update(0x60011038u,0xfffff87fu,FUN_BLE_BB_S3?0x280u:0x300u);
    fun_ble_c3_update(0x60011024u,0x87ffffffu,FUN_BLE_BB_S3?0x28000000u:0x30000000u);
    fun_ble_c3_update(0x60011020u,0xfffc3fffu,FUN_BLE_BB_S3?0x14000u:0x18000u);
    fun_ble_c3_update(0x60011020u,0xffffc3ffu,FUN_BLE_BB_S3?0x1400u:0x1800u);
    fun_ble_c3_update(0x60011020u,0xffffffc0u,6u);
    fun_ble_c3_update(0x60011024u,0xfffffffdu,0);
    fun_ble_c3_update(0x60011028u,0xffffffcfu,0x20u);
}
static inline void fun_ble_c3_restart_thresholds(void)
{
    fun_ble_c3_update(0x6001c084u,0xffe07fffu,0x188000u);
    fun_ble_c3_update(0x600118acu,0xfffc0fffu,0x31000u);
    fun_ble_c3_update(0x6001c084u,0xffff81ffu,0x1e00u);
    fun_ble_c3_update(0x600118a4u,0xffffffc0u,15u);
    fun_ble_c3_update(0x6001c058u,0xffdfffffu,0);
    fun_ble_c3_update(0x60011888u,0xefffffffu,0);
    fun_ble_c3_update(0x6001c090u,0x03ffffffu,0xd8000000u);
    fun_ble_c3_update(0x600118acu,0xfffff03fu,0xd80u);
    fun_ble_c3_update(0x6001c090u,0xfc0fffffu,0xa00000u);
    fun_ble_c3_update(0x600118a4u,0xf81fffffu,0x1400000u);
    fun_ble_c3_update(0x6001c1a0u,0xffffffc0u,12u);
    fun_ble_c3_update(0x600118a4u,0xffe07fffu,0x50000u);
    fun_ble_c3_update(0x6001c1a0u,0xfffff03fu,0xc40u);
    fun_ble_c3_update(0x600118acu,0xffffffc0u,0x31u);
}
static inline void fun_ble_c3_targets(void)
{
    fun_ble_c3_update(0x6001c080u,0xfffe00ffu,0x1d400u);
    fun_ble_c3_update(0x60011898u,0xfffffe00u,0x1d4u);
    fun_ble_c3_update(0x6001c144u,0xfffffe00u,0x1d4u);
    fun_ble_c3_update(0x6001189cu,0xfffffe00u,0x1d4u);
    fun_ble_c3_update(0x6001c0d0u,0xfffffe00u,0x1d4u);
    fun_ble_c3_update(0x60011840u,0xffc01fffu,0x3a8000u);
    fun_ble_c3_update(0x6001c144u,0xfffc01ffu,0x3a800u);
    fun_ble_c3_update(0x6001189cu,0xfffc01ffu,0x3a800u);
    if(!FUN_BLE_BB_S3){ /* not in the S3 bt_bb_target_set */
        fun_ble_c3_update(0x600118b0u,0x007fffffu,0xed000000u);
        fun_ble_c3_update(0x600118b0u,0xff803fffu,0x768000u);
    }
    fun_ble_c3_update(0x6001c080u,0xff81ffffu,0x180000u);
    fun_ble_c3_update(0x60011898u,0xffff81ffu,0x1800u);
    fun_ble_c3_update(0x6001c144u,0xff03ffffu,0x300000u);
    fun_ble_c3_update(0x6001189cu,0xff03ffffu,0x300000u);
    fun_ble_c3_update(0x6001c1a4u,0xfffffe00u,0x1d4u);
    fun_ble_c3_update(0x60011894u,0xff803fffu,0x750000u);
    fun_ble_c3_update(0x6001c1a4u,0xfffc01ffu,0x3a800u);
    fun_ble_c3_update(0x60011894u,0x007fffffu,0xea000000u);
}
static inline void fun_ble_c3_detection(void)
{
    fun_ble_c3_update(0x6001c1a0u,0xffe1ffffu,0x1a0000u);
    fun_ble_c3_update(0x600118acu,0xff87ffffu,0x680000u);
    fun_ble_c3_update(0x6001c07cu,0xf0ffffffu,0x3000000u);
    fun_ble_c3_update(0x600118a0u,0xf0ffffffu,0x3000000u);
    fun_ble_c3_update(0x600118a8u,0xff83ffffu,0x100000u);
    fun_ble_c3_update(0x6001c080u,0xffffffc1u,8u);
}
static inline void fun_ble_c3_gain_from_calibrated_phy(void)
{
    fun_ble_c3_update(0x6001c094u,0xffffffffu,1u);
    fun_ble_c3_update(0x60011854u,0xffffffffu,1u);
    fun_ble_c3_update(0x6001104cu,0xffffffffu,4u);
    uint32_t gain=(FUN_BLE_C3_READ32(0x6001c0d0u)>>9)&127u;
    fun_ble_c3_update(0x60011844u,0xffffc07fu,gain<<7);
    fun_ble_c3_update(0x60011844u,0xffffff80u,gain);
    fun_ble_c3_update(0x60011844u,0xff07ffffu,FUN_BLE_BB_S3?0xd00000u:((gain+18u)<<19)&0xf80000u);
    fun_ble_c3_update(0x60011854u,0xfffffe03u,200u);
    fun_ble_c3_update(0x60011854u,0xffffffffu,1u);
    uint32_t original=FUN_BLE_C3_READ32(0x6001c0a4u);gain=(original>>15)&127u;
    fun_ble_c3_update(0x60011850u,0xffe03fffu,gain<<14);
    fun_ble_c3_update(0x60011850u,0xffffc07fu,gain<<7);
    fun_ble_c3_update(0x60011850u,0xffffff80u,gain);
    fun_ble_c3_update(0x60011850u,0xf01fffffu,(original>>1)&0xfe00000u);
    fun_ble_c3_update(0x60011848u,0xff00ffffu,FUN_BLE_BB_S3?0x530000u:0x500000u);
    fun_ble_c3_update(0x6001184cu,0xffffffffu,0x4000000u);
    {uint32_t g=FUN_BLE_BB_S3?0x06172430u:0x2c2c2c2cu;FUN_BLE_C3_WRITE32(0x60011858u,g);FUN_BLE_C3_WRITE32(0x6001185cu,g);}
    fun_ble_c3_update(0x6001184cu,0xfff80000u,10000u);
}
static inline void fun_ble_c3_recorrection(void)
{
    fun_ble_c3_update(0x6001c080u,0x1fffffffu,0x40000000u);
    fun_ble_c3_update(0x60011840u,0xffffe3ffu,0x800u);
    fun_ble_c3_update(0x6001c084u,0xbfffffffu,0);
    fun_ble_c3_update(0x60011868u,0xffffffffu,0x2000u);
    fun_ble_c3_update(0x60011868u,0xffffffffu,0x20u);
    fun_ble_c3_update(0x60011868u,0xffffffffu,0x1000u);
    fun_ble_c3_update(0x60011868u,0xffffffe0u,10u);
    fun_ble_c3_update(0x600118b0u,0xffffc1ffu,0x1400u);
    fun_ble_c3_update(0x600118b0u,0xfffffe0fu,0xa0u);
}
/* Source bt_bb_v2_init_cmplx(0). Caller must first bring up/calibrate the C3
 * RF and clock domains. This configures the modem; it does not submit packets. */
static inline int fun_ble_c3_bb_init(unsigned rf_calibrated)
{
    if(!rf_calibrated)return -1;
    fun_ble_c3_update(0x6000e0c4u,0xffffffffu,0x2000000u);
    fun_ble_c3_update(0x60011018u,0xffff00ffu,0x2800u);
    fun_ble_c3_update(0x60011018u,0x00ffffffu,0x20000000u);
    fun_ble_c3_update(0x60011018u,0xffffff00u,1u);
    fun_ble_c3_update(0x60011008u,0xff81ffffu,0);
    fun_ble_c3_update(0x6001100cu,0xfffff0ffu,0x100u);
    fun_ble_c3_update(0x60026010u,0xffffffffu,0xf000bu);
    fun_ble_c3_update(0x60011008u,0xe07fffffu,4u<<23);
    fun_ble_c3_correlation();fun_ble_c3_phase_offset();fun_ble_c3_restart_thresholds();
    fun_ble_c3_targets();fun_ble_c3_detection();fun_ble_c3_gain_from_calibrated_phy();
    fun_ble_c3_update(0x6001c07cu,0xff00ffffu,0x9c0000u);
    fun_ble_c3_update(0x600118a0u,0xff00ffffu,0x9c0000u);
    fun_ble_c3_update(0x6001c1a0u,0xe01fffffu,0x92u<<21);
    fun_ble_c3_update(0x600118acu,0x807fffffu,0x92u<<23);
    fun_ble_c3_recorrection();
    fun_ble_c3_update(0x60033c18u,0x7fffffffu,0);
    fun_ble_c3_update(0x60011888u,0xdfffffffu,0);
    fun_ble_c3_update(0x60011888u,0xfffbffffu,0);
    if(!FUN_BLE_BB_S3){ /* not in the S3 bt_bb_v2_rx_set */
        fun_ble_c3_update(0x600118a0u,0xcfffffffu,0x20000000u);
        fun_ble_c3_update(0x600118a0u,0xffffff00u,10u);
    }
    fun_ble_c3_update(0x6001104cu,0xffffffffu,16u);
    fun_ble_c3_update(0x600060fcu,0xffff00ffu,0xc800u);
    fun_ble_c3_update(0x6000e0c4u,0xfdffffffu,0);
    return 0;
}
#endif

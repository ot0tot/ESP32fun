/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from ESP-IDF phy_init.c modem power sequencing and the S2/S3
 * clk_gate_ll.h common clock helpers. Changes: explicit paired force states,
 * saved controls, readback, and a single bare-metal owner without SDK/RTOS.
 * This stage does not perform RF calibration. Full license:
 * ../../../licenses/Apache-2.0.txt. Provenance: docs/radio-sources.json.
 */
#ifndef FUN_XTENSA_RADIO_POWER_H
#define FUN_XTENSA_RADIO_POWER_H
#include <stdint.h>
#if defined(ESP32FUN_ESP32S3)
#define FX_POWER_REG 0x60008090u
#define FX_ISO_REG 0x60008094u
#define FX_CLOCK_REG 0x60026014u
#define FX_RESET_REG 0x60026018u
#define FX_COMMON_CLOCKS 0x0078078fu
#define FX_RESETS 0x00002a1fu
#elif defined(ESP32FUN_ESP32S2)
#define FX_POWER_REG 0x3f40808cu
#define FX_ISO_REG 0x3f408090u
#define FX_CLOCK_REG 0x3f426090u
#define FX_RESET_REG 0x3f426094u
#define FX_COMMON_CLOCKS 0x000003c9u
#define FX_RESETS 0x0000021fu
#else
#error "Choose the verified S2 or S3 register profile"
#endif
#define FX_POWER_MASK (3u << 17)
#define FX_UP (1u << 18)
#define FX_DOWN (1u << 17)
#define FX_ISO_MASK (3u << 28)
#define FX_ISOLATE (1u << 28)
#define FX_NO_ISOLATE (1u << 29)
#ifndef FX_READ
#define FX_READ(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
#ifndef FX_WRITE
#define FX_WRITE(address, value) do { \
    *(volatile uint32_t *)(uintptr_t)(address) = (value); \
    __asm__ volatile ("memw" ::: "memory"); \
} while (0)
#endif
#ifndef FX_DELAY_US
#define FX_DELAY_US(us) Delay_Us(us)
extern void Delay_Us(uint32_t us);
#endif
typedef struct { uint32_t power, isolation, clocks, reset; } fun_xtensa_power_state;
static inline void fun_xtensa_update(uintptr_t address, uint32_t mask, uint32_t value)
{
    FX_WRITE(address, (FX_READ(address) & ~mask) | (value & mask));
}
static inline fun_xtensa_power_state fun_xtensa_power_snapshot(void)
{
    fun_xtensa_power_state state = { FX_READ(FX_POWER_REG), FX_READ(FX_ISO_REG),
                                    FX_READ(FX_CLOCK_REG), FX_READ(FX_RESET_REG) };
    return state;
}
static inline void fun_xtensa_power_off(void)
{
    fun_xtensa_update(FX_ISO_REG, FX_ISO_MASK, FX_ISOLATE);
    fun_xtensa_update(FX_POWER_REG, FX_POWER_MASK, FX_DOWN);
    fun_xtensa_update(FX_CLOCK_REG, FX_COMMON_CLOCKS, 0);
}
static inline int fun_xtensa_power_on(void)
{
    fun_xtensa_update(FX_POWER_REG, FX_POWER_MASK, FX_UP);
    FX_DELAY_US(10);
    fun_xtensa_update(FX_CLOCK_REG, FX_COMMON_CLOCKS, FX_COMMON_CLOCKS);
    fun_xtensa_update(FX_RESET_REG, FX_RESETS, FX_RESETS);
    fun_xtensa_update(FX_RESET_REG, FX_RESETS, 0);
    fun_xtensa_update(FX_ISO_REG, FX_ISO_MASK, FX_NO_ISOLATE);
    fun_xtensa_power_state state = fun_xtensa_power_snapshot();
    return (state.power & FX_POWER_MASK) == FX_UP &&
           (state.isolation & FX_ISO_MASK) == FX_NO_ISOLATE &&
           (state.clocks & FX_COMMON_CLOCKS) == FX_COMMON_CLOCKS && !(state.reset & FX_RESETS);
}
static inline void fun_xtensa_power_restore(fun_xtensa_power_state state)
{
    fun_xtensa_update(FX_ISO_REG, FX_ISO_MASK, FX_ISOLATE);
    fun_xtensa_update(FX_POWER_REG, FX_POWER_MASK, state.power);
    if (!(state.power & FX_DOWN)) FX_DELAY_US(10);
    fun_xtensa_update(FX_CLOCK_REG, FX_COMMON_CLOCKS, state.clocks);
    fun_xtensa_update(FX_RESET_REG, FX_RESETS, state.reset);
    fun_xtensa_update(FX_ISO_REG, FX_ISO_MASK, state.isolation);
}
#endif

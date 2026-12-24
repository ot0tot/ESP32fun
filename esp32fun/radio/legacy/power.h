/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from ESP-IDF v5.3.1 esp_phy/src/phy_init.c power sequencing and
 * hal/esp32c3/include/hal/clk_gate_ll.h common clock control. Changes: a single
 * bare-metal owner, mutually exclusive force-state pairs, explicit saved state,
 * bounded readback, and no SDK/RTOS.
 * This enables only the power/clock prerequisite; it does not initialize RF.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_C3_RADIO_POWER_H
#define FUN_C3_RADIO_POWER_H
#include "esp32fun.h"
#ifndef ESP32FUN_ESP32C3
#error "C3 power register map; other targets require their own verified map"
#endif

#define C3_RADIO_POWER_REG 0x60008088u
#define C3_RADIO_ISOLATION_REG 0x6000808cu
#define C3_RADIO_CLOCK_REG 0x60026014u
#define C3_RADIO_RESET_REG 0x60026018u
#define C3_RADIO_POWER_DOWN (1u << 17)
#define C3_RADIO_POWER_UP (1u << 18)
#define C3_RADIO_POWER_MASK (C3_RADIO_POWER_DOWN | C3_RADIO_POWER_UP)
#define C3_RADIO_ISOLATE (1u << 28)
#define C3_RADIO_NO_ISOLATE (1u << 29)
#define C3_RADIO_ISOLATION_MASK (C3_RADIO_ISOLATE | C3_RADIO_NO_ISOLATE)
#define C3_RADIO_COMMON_CLOCKS 0x0078078fu
#define C3_RADIO_RESET_MASK 0x00002a1fu

typedef struct {
    uint32_t power, isolation, clocks, reset;
} fun_c3_radio_power_state;

static inline volatile uint32_t *fun_c3_radio_reg(uintptr_t address)
{
    return (volatile uint32_t *)address;
}

static inline void fun_c3_radio_update(uintptr_t address, uint32_t mask, uint32_t value)
{
#if defined(LEGACY_READ) && defined(LEGACY_WRITE)
    LEGACY_WRITE((uint32_t)address, (LEGACY_READ((uint32_t)address) & ~mask) | (value & mask));
#else
    volatile uint32_t *reg = fun_c3_radio_reg(address);
    *reg = (*reg & ~mask) | (value & mask);
#ifdef __riscv
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
#endif
#endif
}

static inline fun_c3_radio_power_state fun_c3_radio_power_snapshot(void)
{
    fun_c3_radio_power_state state = {
        *fun_c3_radio_reg(C3_RADIO_POWER_REG), *fun_c3_radio_reg(C3_RADIO_ISOLATION_REG),
        *fun_c3_radio_reg(C3_RADIO_CLOCK_REG), *fun_c3_radio_reg(C3_RADIO_RESET_REG)
    };
    return state;
}

static inline void fun_c3_radio_power_off(void)
{
    fun_c3_radio_update(C3_RADIO_ISOLATION_REG, C3_RADIO_ISOLATION_MASK, C3_RADIO_ISOLATE);
    fun_c3_radio_update(C3_RADIO_POWER_REG, C3_RADIO_POWER_MASK, C3_RADIO_POWER_DOWN);
    fun_c3_radio_update(C3_RADIO_CLOCK_REG, C3_RADIO_COMMON_CLOCKS, 0);
}

static inline int fun_c3_radio_power_on(void)
{
    fun_c3_radio_update(C3_RADIO_POWER_REG, C3_RADIO_POWER_MASK, C3_RADIO_POWER_UP);
    Delay_Us(10);
    fun_c3_radio_update(C3_RADIO_CLOCK_REG, C3_RADIO_COMMON_CLOCKS, C3_RADIO_COMMON_CLOCKS);
    fun_c3_radio_update(C3_RADIO_RESET_REG, C3_RADIO_RESET_MASK, C3_RADIO_RESET_MASK);
    fun_c3_radio_update(C3_RADIO_RESET_REG, C3_RADIO_RESET_MASK, 0);
    fun_c3_radio_update(C3_RADIO_ISOLATION_REG, C3_RADIO_ISOLATION_MASK, C3_RADIO_NO_ISOLATE);
    fun_c3_radio_power_state state = fun_c3_radio_power_snapshot();
    return (state.power & C3_RADIO_POWER_MASK) == C3_RADIO_POWER_UP &&
           (state.isolation & C3_RADIO_ISOLATION_MASK) == C3_RADIO_NO_ISOLATE &&
           !(state.reset & C3_RADIO_RESET_MASK) &&
           (state.clocks & C3_RADIO_COMMON_CLOCKS) == C3_RADIO_COMMON_CLOCKS;
}

static inline void fun_c3_radio_power_restore(fun_c3_radio_power_state state)
{
    /* Restore the selected control bits, not powered-down modem contents. */
    fun_c3_radio_update(C3_RADIO_ISOLATION_REG, C3_RADIO_ISOLATION_MASK, C3_RADIO_ISOLATE);
    fun_c3_radio_update(C3_RADIO_POWER_REG, C3_RADIO_POWER_MASK, state.power);
    if (!(state.power & C3_RADIO_POWER_DOWN)) Delay_Us(10);
    fun_c3_radio_update(C3_RADIO_CLOCK_REG, C3_RADIO_COMMON_CLOCKS, state.clocks);
    fun_c3_radio_update(C3_RADIO_RESET_REG, C3_RADIO_RESET_MASK, state.reset);
    fun_c3_radio_update(C3_RADIO_ISOLATION_REG, C3_RADIO_ISOLATION_MASK, state.isolation);
}
#endif

/* Original notices of the ESP-IDF sources these facts come from follow. */
/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32p4 SYSTIMER facts for the FreeRTOS tick (ESP-IDF
 * c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74: soc/esp32p4 systimer_reg.h, hp_sys_clkrst_reg.h, interrupts.h, reg_base.h).
 * Unit 0 counts at 16 MHz (40 MHz XTAL, fixed 2.5 divider). Comparator 0 in period mode raises
 * TARGET0 (source 53). Built only; not run on a board. */
#ifndef FUN_RTOS_TICK_ESP32P4_H
#define FUN_RTOS_TICK_ESP32P4_H
#define FUN_RTOS_TICK_SOURCE 53u
#define FUN_RTOS_TICK_INPUT_HZ 16000000u
#define FUN_RTOS_TICK_CLOCK 0x500e601cu
#define FUN_RTOS_TICK_CLOCK_MASK 0x00800000u
#define FUN_RTOS_TICK_RESET 0x500e60c4u
#define FUN_RTOS_TICK_RESET_MASK 0x00000020u
#define FUN_RTOS_TICK_FUNC_CLOCK 0x500e6098u   /* function clock: enable set, source select cleared (XTAL) */
#define FUN_RTOS_TICK_FUNC_CLOCK_SET 0x40000000u
#define FUN_RTOS_TICK_FUNC_CLOCK_CLEAR 0x20000000u
#define FUN_RTOS_TICK_CONF 0x500e2000u
#define FUN_RTOS_TICK_TARGET0_CONF 0x500e2034u
#define FUN_RTOS_TICK_COMP0_LOAD 0x500e2050u
#define FUN_RTOS_TICK_INT_ENA 0x500e2064u
#define FUN_RTOS_TICK_INT_RAW 0x500e2068u
#define FUN_RTOS_TICK_INT_CLR 0x500e206cu
#define FUN_RTOS_TICK_CONF_CLK_EN 0x80000000u
#define FUN_RTOS_TICK_CONF_UNIT0_EN 0x40000000u
#define FUN_RTOS_TICK_CONF_TARGET0_EN 0x01000000u
#define FUN_RTOS_TICK_PERIOD_MODE 0x40000000u
#define FUN_RTOS_TICK_PERIOD_MASK 0x03ffffffu
#define FUN_RTOS_TICK_INT_TARGET0 0x1u
#endif

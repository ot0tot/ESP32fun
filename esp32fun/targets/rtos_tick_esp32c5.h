/* Original notices of the ESP-IDF sources these facts come from follow. */
/**
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32c5 SYSTIMER facts for the FreeRTOS tick (ESP-IDF
 * 880a203ae603d08a94d06aa01e0d6761958e5e9e: soc/esp32c5 systimer_reg.h, pcr_reg.h, interrupts.h, reg_base.h).
 * Unit 0 counts at 16 MHz with a 40 or 48 MHz XTAL (the divider follows the
 * crystal, as IDF systimer.c for the pinned release says). Comparator 0 in period mode raises
 * TARGET0 (source 61). Run on a XIAO ESP32-C5 (diagnostic, 2026-11-15). */
#ifndef FUN_RTOS_TICK_ESP32C5_H
#define FUN_RTOS_TICK_ESP32C5_H
#define FUN_RTOS_TICK_SOURCE 61u
#define FUN_RTOS_TICK_INPUT_HZ 16000000u
#define FUN_RTOS_TICK_CLOCK 0x6009606cu
#define FUN_RTOS_TICK_CLOCK_MASK 0x00000001u
#define FUN_RTOS_TICK_RESET 0x6009606cu
#define FUN_RTOS_TICK_RESET_MASK 0x00000002u
#define FUN_RTOS_TICK_FUNC_CLOCK 0x60096070u   /* function clock: enable set, source select cleared (XTAL) */
#define FUN_RTOS_TICK_FUNC_CLOCK_SET 0x00400000u
#define FUN_RTOS_TICK_FUNC_CLOCK_CLEAR 0x00100000u
#define FUN_RTOS_TICK_CONF 0x6000a000u
#define FUN_RTOS_TICK_TARGET0_CONF 0x6000a034u
#define FUN_RTOS_TICK_COMP0_LOAD 0x6000a050u
#define FUN_RTOS_TICK_INT_ENA 0x6000a064u
#define FUN_RTOS_TICK_INT_RAW 0x6000a068u
#define FUN_RTOS_TICK_INT_CLR 0x6000a06cu
#define FUN_RTOS_TICK_CONF_CLK_EN 0x80000000u
#define FUN_RTOS_TICK_CONF_UNIT0_EN 0x40000000u
#define FUN_RTOS_TICK_CONF_TARGET0_EN 0x01000000u
#define FUN_RTOS_TICK_PERIOD_MODE 0x40000000u
#define FUN_RTOS_TICK_PERIOD_MASK 0x03ffffffu
#define FUN_RTOS_TICK_INT_TARGET0 0x1u
#endif

/* Original notices of the ESP-IDF sources these facts come from follow. */
/**
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32c2 SYSTIMER facts for the FreeRTOS tick (ESP-IDF
 * c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74: soc/esp32c2 systimer_reg.h, system_reg.h, interrupts.h, reg_base.h).
 * Unit 0 counts at XTAL / 2.5: 10.4 MHz with the 26 MHz crystal (default), 16 MHz with 40 MHz. Comparator 0 in period mode raises
 * TARGET0 (source 26). Built only; not run on a board. */
#ifndef FUN_RTOS_TICK_ESP32C2_H
#define FUN_RTOS_TICK_ESP32C2_H
#define FUN_RTOS_TICK_SOURCE 26u
#ifndef FUN_RTOS_TICK_XTAL_HZ
#define FUN_RTOS_TICK_XTAL_HZ 26000000u /* board crystal: 26 or 40 MHz */
#endif
#define FUN_RTOS_TICK_INPUT_HZ (FUN_RTOS_TICK_XTAL_HZ / 5u * 2u)
#define FUN_RTOS_TICK_CLOCK 0x600c0010u
#define FUN_RTOS_TICK_CLOCK_MASK 0x20000000u
#define FUN_RTOS_TICK_RESET 0x600c0018u
#define FUN_RTOS_TICK_RESET_MASK 0x20000000u
#define FUN_RTOS_TICK_CONF 0x60023000u
#define FUN_RTOS_TICK_TARGET0_CONF 0x60023034u
#define FUN_RTOS_TICK_COMP0_LOAD 0x60023050u
#define FUN_RTOS_TICK_INT_ENA 0x60023064u
#define FUN_RTOS_TICK_INT_RAW 0x60023068u
#define FUN_RTOS_TICK_INT_CLR 0x6002306cu
#define FUN_RTOS_TICK_CONF_CLK_EN 0x80000000u
#define FUN_RTOS_TICK_CONF_UNIT0_EN 0x40000000u
#define FUN_RTOS_TICK_CONF_TARGET0_EN 0x01000000u
#define FUN_RTOS_TICK_PERIOD_MODE 0x40000000u
#define FUN_RTOS_TICK_PERIOD_MASK 0x03ffffffu
#define FUN_RTOS_TICK_INT_TARGET0 0x1u
#endif

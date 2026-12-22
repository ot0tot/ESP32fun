/**
 * SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned ESP-IDF v5.3.1: TIMG1/T0, checked APB input / derived divider =1 MHz.
 * TIMG0 stays entirely available to fun_time. No group reset is asserted,
 * preserving the independently owned watchdog. */
#ifndef FUN_RTOS_TICK_ESP32_H
#define FUN_RTOS_TICK_ESP32_H
#define FUN_RTOS_TICK_TG 1
#define FUN_RTOS_TICK_SOURCE 18u
#define FUN_RTOS_TICK_INPUT_HZ 1000000u
#define FUN_RTOS_TICK_CLOCK 0x3ff000c0u
#define FUN_RTOS_TICK_CLOCK_MASK 0x8000u
#define FUN_RTOS_TICK_RESET 0x3ff000c4u
#define FUN_RTOS_TICK_RESET_MASK 0x8000u
#define FUN_RTOS_TICK_CONF 0x3ff60000u
#define FUN_RTOS_TICK_INT_ENA 0x3ff60098u
#define FUN_RTOS_TICK_INT_RAW 0x3ff6009cu
#define FUN_RTOS_TICK_INT_CLR 0x3ff600a4u
#define FUN_RTOS_TICK_INT_TARGET0 1u
#endif

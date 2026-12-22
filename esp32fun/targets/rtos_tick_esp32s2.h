/** Copyright 2021 Espressif Systems (Shanghai) PTE LTD
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 */
/*
 * SPDX-FileCopyrightText: 2017-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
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
/* Pinned ESP-IDF v5.3.1: S2 SYSTIMER target0, 80 MHz logical counter.
 * STEP XTAL=2 / PLL=1, as esp_clk.c, with 40 MHz XTAL and 80 MHz APB.
 * Target work-enable belongs to TARGET0_CONF, not CONF; no COMP_LOAD. */
#ifndef FUN_RTOS_TICK_ESP32S2_H
#define FUN_RTOS_TICK_ESP32S2_H
#define FUN_RTOS_TICK_S2 1
#define FUN_RTOS_TICK_SOURCE 71u
#define FUN_RTOS_TICK_INPUT_HZ 80000000u
#define FUN_RTOS_TICK_CLOCK 0x3f4c0040u
#define FUN_RTOS_TICK_CLOCK_MASK 0x20000000u
#define FUN_RTOS_TICK_RESET 0x3f4c0048u
#define FUN_RTOS_TICK_RESET_MASK 0x20000000u
#define FUN_RTOS_TICK_CONF 0x3f423000u
#define FUN_RTOS_TICK_TARGET0_CONF 0x3f42302cu
#define FUN_RTOS_TICK_INT_ENA 0x3f423044u
#define FUN_RTOS_TICK_INT_RAW 0x3f423048u
#define FUN_RTOS_TICK_INT_CLR 0x3f42304cu
#define FUN_RTOS_TICK_INT_TARGET0 1u
#endif

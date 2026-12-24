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
// Copyright 2017-2021 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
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
/* Source-pinned esp32s3 SYSTIMER facts for the FreeRTOS tick (ESP-IDF
 * c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74: soc/esp32s3 systimer_reg.h,
 * system_reg.h, interrupts.h, reg_base.h). Unit 0 counts at 16 MHz from
 * XTAL; comparator 0 in period mode raises TARGET0 (source 57). */
#ifndef FUN_RTOS_TICK_ESP32S3_H
#define FUN_RTOS_TICK_ESP32S3_H
#define FUN_RTOS_TICK_SOURCE 57u
#define FUN_RTOS_TICK_INPUT_HZ 16000000u
#define FUN_RTOS_TICK_CLOCK 0x600c0018u        /* SYSTEM_PERIP_CLK_EN0 */
#define FUN_RTOS_TICK_CLOCK_MASK 0x20000000u   /* SYSTIMER_CLK_EN */
#define FUN_RTOS_TICK_RESET 0x600c0020u        /* SYSTEM_PERIP_RST_EN0 */
#define FUN_RTOS_TICK_RESET_MASK 0x20000000u   /* SYSTIMER_RST */
#define FUN_RTOS_TICK_CONF 0x60023000u         /* SYSTIMER_CONF */
#define FUN_RTOS_TICK_CONF_CLK_EN 0x80000000u
#define FUN_RTOS_TICK_CONF_UNIT0_EN 0x40000000u
#define FUN_RTOS_TICK_CONF_TARGET0_EN 0x01000000u
#define FUN_RTOS_TICK_TARGET0_CONF 0x60023034u /* period [25:0], period mode bit 30, unit select bit 31 */
#define FUN_RTOS_TICK_PERIOD_MODE 0x40000000u
#define FUN_RTOS_TICK_PERIOD_MASK 0x03ffffffu
#define FUN_RTOS_TICK_COMP0_LOAD 0x60023050u
#define FUN_RTOS_TICK_INT_ENA 0x60023064u
#define FUN_RTOS_TICK_INT_RAW 0x60023068u
#define FUN_RTOS_TICK_INT_CLR 0x6002306cu
#define FUN_RTOS_TICK_INT_TARGET0 0x1u
#endif

// Copyright 2020 Espressif Systems (Shanghai) PTE LTD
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
/* SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/* Numeric C3 INTC/TIMG facts from pinned ESP-IDF v5.3.1 headers.
 * Source hashes and scope: docs/runtime/c3-registers.json.
 * No SDK headers or runtime are required to build this file. */
#ifndef FUN_RUNTIME_ESP32C3_H
#define FUN_RUNTIME_ESP32C3_H
#define FUN_IRQ_MATRIX 0x600c2000u
#define FUN_IRQ_SOURCES 62u
#define FUN_IRQ_DISABLED_LINE 6u
#define FUN_IRQ_SOURCE_STATUS 0x600c20f8u
#define FUN_IRQ_CLOCK 0x600c2100u
#define FUN_IRQ_ENABLE 0x600c2104u
#define FUN_IRQ_TYPE 0x600c2108u
#define FUN_IRQ_CLEAR 0x600c210cu
#define FUN_IRQ_PENDING 0x600c2110u
#define FUN_IRQ_PRIORITY 0x600c2114u
#define FUN_IRQ_THRESHOLD 0x600c2194u
#define FUN_IRQ_RESERVED 0x0f000043u
#define FUN_IRQ_GPIO_SOURCE 16u
#define FUN_IRQ_TIMER_SOURCE 32u
#define FUN_IRQ_SOFTWARE0_SOURCE 50u
#define FUN_IRQ_SOFTWARE1_SOURCE 51u
#define FUN_IRQ_SOFTWARE0 0x600c0028u
#define FUN_IRQ_SOFTWARE1 0x600c002cu
#define FUN_TIME_BASE 0x6001f000u
#define FUN_TIME_CLOCK 0x600c0010u
#define FUN_TIME_RESET 0x600c0018u
#define FUN_TIME_CLOCK_MASK 0x2000u
#define FUN_TIME_CONFIG (FUN_TIME_BASE+0x00u)
#define FUN_TIME_LOW (FUN_TIME_BASE+0x04u)
#define FUN_TIME_HIGH (FUN_TIME_BASE+0x08u)
#define FUN_TIME_UPDATE (FUN_TIME_BASE+0x0cu)
#define FUN_TIME_ALARM_LOW (FUN_TIME_BASE+0x10u)
#define FUN_TIME_ALARM_HIGH (FUN_TIME_BASE+0x14u)
#define FUN_TIME_LOAD_LOW (FUN_TIME_BASE+0x18u)
#define FUN_TIME_LOAD_HIGH (FUN_TIME_BASE+0x1cu)
#define FUN_TIME_LOAD (FUN_TIME_BASE+0x20u)
#define FUN_TIME_INT_ENABLE (FUN_TIME_BASE+0x70u)
#define FUN_TIME_INT_RAW (FUN_TIME_BASE+0x74u)
#define FUN_TIME_INT_CLEAR (FUN_TIME_BASE+0x7cu)
#define FUN_TIME_WDT_CONFIG (FUN_TIME_BASE+0x48u)
#define FUN_TIME_REGISTER_CLOCK (FUN_TIME_BASE+0xfcu)
#define FUN_TIME_XTAL (1u<<9)
#define FUN_TIME_ALARM_ENABLE (1u<<10)
#define FUN_TIME_DIVIDER_SHIFT 13u
#define FUN_TIME_INCREASE (1u<<30)
#define FUN_TIME_ENABLE (1u<<31)
#define FUN_TIME_LATCH (1u<<31)
#define FUN_TIME_DIVIDER_RESET (1u<<12)
#define FUN_TIME_REGISTER_CLOCK_MASK (3u<<30)
#define FUN_TIME_COUNTER_BITS 54u
#define FUN_TIME_COUNTER_MASK ((UINT64_C(1)<<FUN_TIME_COUNTER_BITS)-1u)
#endif

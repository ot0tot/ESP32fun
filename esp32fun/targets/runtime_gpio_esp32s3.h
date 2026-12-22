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
/* SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/* S3 core-0 GPIO facts, including the non-contiguous second status bank.
 * Pin validity is silicon validity; board flash/PSRAM reservations still apply. */
#ifndef FUN_RUNTIME_GPIO_ESP32S3_H
#define FUN_RUNTIME_GPIO_ESP32S3_H
#define FUN_GPIO_IRQ_PINS 49u
#define FUN_GPIO_IRQ_MASK_TYPE uint64_t
#define FUN_GPIO_IRQ_VALID_MASK UINT64_C(0x1fffffc3fffff)
#define FUN_GPIO_IRQ_PIN_BASE 0x60004074u
#define FUN_GPIO_IRQ_STATUS 0x6000405cu
#define FUN_GPIO_IRQ_STATUS_HIGH 0x60004068u
#define FUN_GPIO_IRQ_CLEAR 0x6000404cu
#define FUN_GPIO_IRQ_CLEAR_HIGH 0x60004058u
#define FUN_GPIO_IRQ_ENABLE_MASK (31u<<13)
#define FUN_GPIO_IRQ_NORMAL_ENABLE (1u<<13)
#define FUN_GPIO_IRQ_TYPE_SHIFT 7u
#define FUN_GPIO_IRQ_FIELDS (FUN_GPIO_IRQ_ENABLE_MASK|(7u<<FUN_GPIO_IRQ_TYPE_SHIFT))
#endif

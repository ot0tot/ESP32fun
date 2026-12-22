/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
// Copyright 2015-2016 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at

//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned esp32 gpio facts; see docs/runtime/time-gpio-xtensa-registers.json. */
#ifndef FUN_RUNTIME_GPIO_ESP32_H
#define FUN_RUNTIME_GPIO_ESP32_H
#include <stdint.h>
#define FUN_GPIO_IRQ_MASK_TYPE uint64_t
#define FUN_GPIO_IRQ_PINS 0x28u
#define FUN_GPIO_IRQ_VALID_MASK UINT64_C(0xff0effffff)
#define FUN_GPIO_IRQ_PIN_BASE 0x3ff44088u
#define FUN_GPIO_IRQ_STATUS 0x3ff44068u
#define FUN_GPIO_IRQ_STATUS_HIGH 0x3ff4407cu
#define FUN_GPIO_IRQ_CLEAR 0x3ff4404cu
#define FUN_GPIO_IRQ_CLEAR_HIGH 0x3ff44058u
#define FUN_GPIO_IRQ_ENABLE_MASK 0x3e000u
#define FUN_GPIO_IRQ_NORMAL_ENABLE 0x8000u
#define FUN_GPIO_IRQ_TYPE_SHIFT 0x7u
#define FUN_GPIO_IRQ_FIELDS 0x3e380u
#endif

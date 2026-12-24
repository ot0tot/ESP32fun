/* Copyright (c) 2002-2013 Tensilica Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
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
/* SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: MIT AND Apache-2.0 */
/* S3 numeric ROM/matrix facts; pinned provenance: docs/runtime/s3-registers.json.
 * No SDK include or library is required by this backend. */
#ifndef FUN_RUNTIME_ESP32S3_H
#define FUN_RUNTIME_ESP32S3_H
#define FUN_IRQ_MATRIX 0x600c2000u
#define FUN_IRQ_SOURCES 99u
#define FUN_IRQ_DISABLED_LINE 16u
#define FUN_IRQ_SOURCE_STATUS 0x600c218cu
#define FUN_IRQ_CLOCK 0x600c219cu
#define FUN_IRQ_GPIO_SOURCE 16u
#define FUN_IRQ_TIMER_SOURCE 50u
#define FUN_IRQ_SOFTWARE0_SOURCE 79u
#define FUN_IRQ_SOFTWARE1_SOURCE 80u
#define FUN_IRQ_SOFTWARE0 0x600c0030u
#define FUN_IRQ_SOFTWARE1 0x600c0034u
#define FUN_IRQ_ROM_VECTORS 0x40000000u
#define FUN_IRQ_ROM_TABLE 0x3fcee170u
#define FUN_IRQ_ROM_ENABLED 0x3fcee168u
#define FUN_IRQ_ROM_VPRI_ENABLED 0x3fcee16cu
#define FUN_IRQ_ROM_SET_HANDLER 0x40001c2cu
#define FUN_IRQ_ROM_OFF 0x40001bf0u
#define FUN_IRQ_ROM_ON 0x40001bfcu
#define FUN_IRQ_ROM_ENTRY(line) (FUN_IRQ_ROM_TABLE+8u*(31u-(line)))
/* Peripheral C handlers: fixed priority 1, 2 or 3. Internal, NMI and
 * high-priority assembly-only lines are deliberately excluded. */
#define FUN_IRQ_LEVEL1_MASK 0x0006373fu
#define FUN_IRQ_LEVEL2_MASK 0x00380000u
#define FUN_IRQ_LEVEL3_MASK 0x08c00000u
#define FUN_IRQ_EDGE_MASK ((1u<<10)|(1u<<22))
#define FUN_IRQ_USABLE (FUN_IRQ_LEVEL1_MASK|FUN_IRQ_LEVEL2_MASK|FUN_IRQ_LEVEL3_MASK)
#define FUN_IRQ_RESERVED (~FUN_IRQ_USABLE)
#include "runtime_time_esp32s3.h"
#endif

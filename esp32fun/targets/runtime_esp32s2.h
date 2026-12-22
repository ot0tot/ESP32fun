/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
// Copyright 2017-2018 Espressif Systems (Shanghai) PTE LTD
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
 * SPDX-FileCopyrightText: 2017-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ESP32-S2 ROM address table (except symbols from libgcc and libc)
 * Generated for ROM with MD5sum: 0a2c7ec5109c17884606d23b47045796
 *
 * These are all weak symbols that could be overwritten in ESP-IDF.
 */
/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * xtensa/config/core-isa.h -- HAL definitions that are dependent on Xtensa
 *				processor CORE configuration
 *
 *  See <xtensa/config/core.h>, which includes this file, for more details.
 */
/*
 * tie.h -- compile-time HAL definitions dependent on CORE & TIE configuration
 *
 *  NOTE:  This header file is not meant to be included directly.
 */
/* Standalone esp32s2 core-0 interrupt facts; provenance in irq-xtensa-legacy-registers.json. */
#ifndef FUN_RUNTIME_ESP32S2_H
#define FUN_RUNTIME_ESP32S2_H
#define FUN_IRQ_MATRIX 0x3f4c2000u
#define FUN_IRQ_SOURCES 0x5fu
#define FUN_IRQ_DISABLED_LINE 0x10u
#define FUN_IRQ_SOURCE_STATUS 0x3f4c217cu
#define FUN_IRQ_GPIO_SOURCE 0x17u
#define FUN_IRQ_TIMER_SOURCE 0xfu
#define FUN_IRQ_SOFTWARE0_SOURCE 0x1cu
#define FUN_IRQ_SOFTWARE1_SOURCE 0x1du
#define FUN_IRQ_SOFTWARE0 0x3f4c0058u
#define FUN_IRQ_SOFTWARE1 0x3f4c005cu
#define FUN_IRQ_CLOCK 0x3f4c2188u
#define FUN_IRQ_ROM_VECTORS 0x40000000u
#define FUN_IRQ_ROM_TABLE 0x3fffed88u
#define FUN_IRQ_ROM_ENABLED 0x3fffed80u
#define FUN_IRQ_ROM_VPRI_ENABLED 0x3fffed84u
#define FUN_IRQ_ROM_SET_HANDLER 0x4001a344u
#define FUN_IRQ_ROM_OFF 0x4001a3e0u
#define FUN_IRQ_ROM_ON 0x4001a3bcu
#define FUN_IRQ_LEVEL1_MASK 0x6373fu
#define FUN_IRQ_LEVEL2_MASK 0x380000u
#define FUN_IRQ_LEVEL3_MASK 0x8c00000u
#define FUN_IRQ_EDGE_MASK 0x400400u
#define FUN_IRQ_ROM_ENTRY(line) (FUN_IRQ_ROM_TABLE+8u*(31u-(line)))
#define FUN_IRQ_USABLE (FUN_IRQ_LEVEL1_MASK|FUN_IRQ_LEVEL2_MASK|FUN_IRQ_LEVEL3_MASK)
#define FUN_IRQ_RESERVED (~FUN_IRQ_USABLE)
#include "runtime_time_esp32s2.h"
#endif

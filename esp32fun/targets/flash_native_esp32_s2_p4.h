/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2010-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2017-2023 Espressif Systems (Shanghai) CO LTD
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
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned numeric facts: docs/runtime/flash-esp32-s2-p4-registers.json. */
#ifndef FUN_FLASH_NATIVE_ESP32_S2_P4_H
#define FUN_FLASH_NATIVE_ESP32_S2_P4_H
#if defined(ESP32FUN_ESP32)
#define FUN_FLASH_SPI1 0x3ff42000u
#define FUN_FLASH_SPI0 0x3ff43000u
#define FUN_FLASH_CMD 0x0u
#define FUN_FLASH_ADDR 0x4u
#define FUN_FLASH_CTRL 0x8u
#define FUN_FLASH_CLOCK 0x18u
#define FUN_FLASH_USER 0x1cu
#define FUN_FLASH_USER1 0x20u
#define FUN_FLASH_USER2 0x24u
#define FUN_FLASH_MOSI 0x28u
#define FUN_FLASH_MISO 0x2cu
#define FUN_FLASH_MISC 0x34u
#define FUN_FLASH_DATA 0x80u
#define FUN_FLASH_EXTRA_SAVE 0x14u
#define FUN_FLASH_USR 0x40000u
#define FUN_FLASH_PE 0x0u
#define FUN_FLASH_USER_COMMAND 0x80000000u
#define FUN_FLASH_USER_ADDRESS 0x40000000u
#define FUN_FLASH_USER_DUMMY 0x20000000u
#define FUN_FLASH_USER_MISO 0x10000000u
#define FUN_FLASH_USER_MOSI 0x8000000u
#define FUN_FLASH_USER_CS_MASK 0x30u
#define FUN_FLASH_CLOCK_VALUE 0xf1cfu
#define FUN_FLASH_CS_DISABLE_MASK 0x6u
#define FUN_FLASH_ADDR_MSB 0x1u
#define FUN_FLASH_EFUSE_CRYPT 0x3ff5a000u
#define FUN_FLASH_EFUSE_SECURE 0x3ff5a018u
#define FUN_FLASH_CRYPT_MASK 0x7f00000u
#define FUN_FLASH_SECURE_MASK 0x30u
#define FUN_FLASH_CODE_BEGIN 0x40080000u
#define FUN_FLASH_CODE_END 0x400aa000u
#define FUN_FLASH_RAM_BEGIN 0x3fff0000u
#define FUN_FLASH_RAM_END 0x3fff6000u
#define FUN_FLASH_ICACHE 0x3ff00040u
#define FUN_FLASH_DCACHE 0x3ff00058u
#define FUN_FLASH_CACHE_ENABLE_MASK 0x8u
#define FUN_FLASH_CORE1_CLK 0x3ff00030u
#define FUN_FLASH_CORE1_CLK_MASK 0x1u
#elif defined(ESP32FUN_ESP32S2)
#define FUN_FLASH_SPI1 0x3f402000u
#define FUN_FLASH_SPI0 0x3f403000u
#define FUN_FLASH_CMD 0x0u
#define FUN_FLASH_ADDR 0x4u
#define FUN_FLASH_CTRL 0x8u
#define FUN_FLASH_CLOCK 0x14u
#define FUN_FLASH_USER 0x18u
#define FUN_FLASH_USER1 0x1cu
#define FUN_FLASH_USER2 0x20u
#define FUN_FLASH_MOSI 0x24u
#define FUN_FLASH_MISO 0x28u
#define FUN_FLASH_MISC 0x34u
#define FUN_FLASH_DATA 0x58u
#define FUN_FLASH_EXTRA_SAVE 0x10u
#define FUN_FLASH_USR 0x40000u
#define FUN_FLASH_PE 0x20000u
#define FUN_FLASH_USER_COMMAND 0x80000000u
#define FUN_FLASH_USER_ADDRESS 0x40000000u
#define FUN_FLASH_USER_DUMMY 0x20000000u
#define FUN_FLASH_USER_MISO 0x10000000u
#define FUN_FLASH_USER_MOSI 0x8000000u
#define FUN_FLASH_CLOCK_VALUE 0xf070fu
#define FUN_FLASH_CS_DISABLE_MASK 0x2u
#define FUN_FLASH_ADDR_MSB 0x0u
#define FUN_FLASH_EFUSE_CRYPT 0x3f41a034u
#define FUN_FLASH_EFUSE_SECURE 0x3f41a038u
#define FUN_FLASH_CRYPT_MASK 0x1c0000u
#define FUN_FLASH_SECURE_MASK 0x100000u
#define FUN_FLASH_CODE_BEGIN 0x40020000u
#define FUN_FLASH_CODE_END 0x40070000u
#define FUN_FLASH_RAM_BEGIN 0x3ffe5000u
#define FUN_FLASH_RAM_END 0x3ffeab00u
#define FUN_FLASH_ICACHE 0x61800040u
#define FUN_FLASH_DCACHE 0x61800000u
#define FUN_FLASH_DDR 0x3f4020d4u
#define FUN_FLASH_CACHE_ENABLE_MASK 0x1u
#elif defined(ESP32FUN_ESP32P4)
#define FUN_FLASH_SPI1 0x5008d000u
#define FUN_FLASH_SPI0 0x5008c000u
#define FUN_FLASH_CMD 0x0u
#define FUN_FLASH_ADDR 0x4u
#define FUN_FLASH_CTRL 0x8u
#define FUN_FLASH_CLOCK 0x14u
#define FUN_FLASH_USER 0x18u
#define FUN_FLASH_USER1 0x1cu
#define FUN_FLASH_USER2 0x20u
#define FUN_FLASH_MOSI 0x24u
#define FUN_FLASH_MISO 0x28u
#define FUN_FLASH_MISC 0x34u
#define FUN_FLASH_DATA 0x58u
#define FUN_FLASH_EXTRA_SAVE 0x10u
#define FUN_FLASH_USR 0x40000u
#define FUN_FLASH_PE 0x20000u
#define FUN_FLASH_USER_COMMAND 0x80000000u
#define FUN_FLASH_USER_ADDRESS 0x40000000u
#define FUN_FLASH_USER_DUMMY 0x20000000u
#define FUN_FLASH_USER_MISO 0x10000000u
#define FUN_FLASH_USER_MOSI 0x8000000u
#define FUN_FLASH_CLOCK_VALUE 0xf070fu
#define FUN_FLASH_CS_DISABLE_MASK 0x2u
#define FUN_FLASH_ADDR_MSB 0x0u
#define FUN_FLASH_EFUSE_CRYPT 0x5012d034u
#define FUN_FLASH_EFUSE_SECURE 0x5012d038u
#define FUN_FLASH_CRYPT_MASK 0x1c0000u
#define FUN_FLASH_SECURE_MASK 0x100000u
#define FUN_FLASH_CODE_BEGIN 0x4ff00000u
#define FUN_FLASH_CODE_END 0x4ffc0000u
#define FUN_FLASH_RAM_BEGIN 0x4ff33bd0u
#define FUN_FLASH_RAM_END 0x4ff3abd0u
#define FUN_FLASH_CACHE_BUS 0x3ff10270u
#define FUN_FLASH_CACHE_BUS_MASK 0x10u
#define FUN_FLASH_CACHE_PRELOAD 0x3ff102a8u
#define FUN_FLASH_CACHE_AUTOLOAD 0x3ff102b4u
#define FUN_FLASH_CACHE_FREEZE 0x3ff1028cu
#define FUN_FLASH_CACHE_FREEZE_EN 0x100000u
#define FUN_FLASH_CACHE_FREEZE_MODE 0x200000u
#define FUN_FLASH_CACHE_FREEZE_DONE 0x400000u
#define FUN_FLASH_CACHE_FREEZE_POLLS 0x1000u
#define FUN_FLASH_REQUIRE_MASKED_MAIN 0x1u
#define FUN_FLASH_CORE1_CLK 0x500e6014u
#define FUN_FLASH_CORE1_CLK_MASK 0x10u
#define FUN_FLASH_DDR 0x5008d0d4u
#define FUN_FLASH_CACHE_FREEZE_ACK 0x700000u
#define FUN_FLASH_CACHE_L1_PRELOAD0 0x3ff100a8u
#define FUN_FLASH_CACHE_L1_PRELOAD1 0x3ff100b4u
#define FUN_FLASH_CACHE_L1_PRELOAD2 0x3ff100c0u
#define FUN_FLASH_CACHE_L1_PRELOAD3 0x3ff100ccu
#define FUN_FLASH_CACHE_L1_PRELOAD4 0x3ff100d8u
#define FUN_FLASH_CACHE_L1_AUTOLOAD0 0x3ff100e4u
#define FUN_FLASH_CACHE_L1_AUTOLOAD1 0x3ff100f8u
#define FUN_FLASH_CACHE_L1_AUTOLOAD2 0x3ff1010cu
#define FUN_FLASH_CACHE_L1_AUTOLOAD3 0x3ff10120u
#define FUN_FLASH_CACHE_L1_AUTOLOAD4 0x3ff10134u
#define FUN_FLASH_CACHE_AUTOMATION_REGS {FUN_FLASH_CACHE_L1_PRELOAD0,FUN_FLASH_CACHE_L1_PRELOAD1,FUN_FLASH_CACHE_L1_PRELOAD2,FUN_FLASH_CACHE_L1_PRELOAD3,FUN_FLASH_CACHE_L1_PRELOAD4,FUN_FLASH_CACHE_L1_AUTOLOAD0,FUN_FLASH_CACHE_L1_AUTOLOAD1,FUN_FLASH_CACHE_L1_AUTOLOAD2,FUN_FLASH_CACHE_L1_AUTOLOAD3,FUN_FLASH_CACHE_L1_AUTOLOAD4}
#else
#error "Expected ESP32, S2 or P4 native flash target"
#endif
#endif

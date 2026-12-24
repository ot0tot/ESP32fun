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
/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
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
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned numeric facts; see docs/runtime/flash-native-registers.json. */
#ifndef FUN_FLASH_NATIVE_C3_S3_H
#define FUN_FLASH_NATIVE_C3_S3_H
#define FUN_FLASH_SPI1 0x60002000u
#define FUN_FLASH_SPI0 0x60003000u
#define FUN_FLASH_CMD 0x00u
#define FUN_FLASH_ADDR 0x04u
#define FUN_FLASH_CTRL 0x08u
#define FUN_FLASH_CLOCK 0x14u
#define FUN_FLASH_USER 0x18u
#define FUN_FLASH_USER1 0x1cu
#define FUN_FLASH_USER2 0x20u
#define FUN_FLASH_MOSI 0x24u
#define FUN_FLASH_MISO 0x28u
#define FUN_FLASH_MISC 0x34u
#define FUN_FLASH_DATA 0x58u
#define FUN_FLASH_USR (1u<<18)
#define FUN_FLASH_PE (1u<<17)
#define FUN_FLASH_USER_COMMAND (1u<<31)
#define FUN_FLASH_USER_ADDRESS (1u<<30)
#define FUN_FLASH_USER_DUMMY (1u<<29)
#define FUN_FLASH_USER_MISO (1u<<28)
#define FUN_FLASH_USER_MOSI (1u<<27)
#if defined(ESP32FUN_ESP32C3)
#define FUN_FLASH_ICACHE 0x600c4000u
#define FUN_FLASH_EFUSE_CRYPT 0x60008834u
#define FUN_FLASH_EFUSE_SECURE 0x60008838u
#define FUN_FLASH_RAM_BEGIN 0x3fcd5710u
#define FUN_FLASH_RAM_END 0x3fcdc710u
#elif defined(ESP32FUN_ESP32S3)
#define FUN_FLASH_ICACHE 0x600c4060u
#define FUN_FLASH_DCACHE 0x600c4000u
#define FUN_FLASH_CORE1 0x600c0000u
#define FUN_FLASH_DDR (FUN_FLASH_SPI1+0xe0u)
#define FUN_FLASH_EFUSE_CRYPT 0x60007034u
#define FUN_FLASH_EFUSE_SECURE 0x60007038u
#define FUN_FLASH_RAM_BEGIN 0x3fce2700u
#define FUN_FLASH_RAM_END 0x3fce9700u
#else
#error "Native flash controller backend pending for this target"
#endif
#endif

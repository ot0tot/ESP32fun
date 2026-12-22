/*
 * SPDX-FileCopyrightText: 2017-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Numeric register facts from ESP-IDF v5.3.1, recorded in
 * docs/runtime/flash-c2-c6-h2-registers.json. No SDK build dependency. */
#ifndef FUN_FLASH_NATIVE_C2_C6_H2_H
#define FUN_FLASH_NATIVE_C2_C6_H2_H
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
#if defined(ESP32FUN_ESP32C2)
#define FUN_FLASH_SPI1 0x60002000u
#define FUN_FLASH_SPI0 0x60003000u
#define FUN_FLASH_ICACHE 0x600c4000u
/* C2 keeps both security fields in REPEAT_DATA0, unlike C3. */
#define FUN_FLASH_EFUSE_CRYPT 0x60008830u
#define FUN_FLASH_EFUSE_SECURE 0x60008830u
#define FUN_FLASH_CRYPT_MASK (7u<<7)
#define FUN_FLASH_SECURE_MASK (1u<<21)
#define FUN_FLASH_CODE_BEGIN 0x4037c000u
#define FUN_FLASH_CODE_END 0x403c0000u
#define FUN_FLASH_RAM_BEGIN 0x3fcd5b70u
#define FUN_FLASH_RAM_END 0x3fcdcb70u
#elif defined(ESP32FUN_ESP32C6) || defined(ESP32FUN_ESP32H2)
#define FUN_FLASH_SPI1 0x60003000u
#define FUN_FLASH_SPI0 0x60002000u
#define FUN_FLASH_CACHE_BUS 0x600c8004u
#define FUN_FLASH_CACHE_BUS_MASK 3u
/* These offsets are four bytes above C5's production cache registers. */
#define FUN_FLASH_CACHE_PRELOAD 0x600c80d8u
#define FUN_FLASH_CACHE_AUTOLOAD 0x600c8134u
#define FUN_FLASH_DDR (FUN_FLASH_SPI1+0xd4u)
#define FUN_FLASH_EFUSE_CRYPT 0x600b0834u
#define FUN_FLASH_EFUSE_SECURE 0x600b0838u
#define FUN_FLASH_CRYPT_MASK (7u<<18)
#define FUN_FLASH_SECURE_MASK (1u<<20)
#define FUN_FLASH_CODE_BEGIN 0x40800000u
#define FUN_FLASH_REQUIRE_MASKED_MAIN 1
#if defined(ESP32FUN_ESP32C6)
#define FUN_FLASH_CODE_END 0x40880000u
#define FUN_FLASH_RAM_BEGIN 0x40875610u
#define FUN_FLASH_RAM_END 0x4087c610u
#else
#define FUN_FLASH_CODE_END 0x40850000u
#define FUN_FLASH_RAM_BEGIN 0x40845fd0u
#define FUN_FLASH_RAM_END 0x4084cfd0u
#endif
#else
#error "Expected C2, C6 or H2 native flash target"
#endif
#endif

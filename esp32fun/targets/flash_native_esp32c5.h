/**
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2025-2026 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Production C5 facts, pinned in docs/runtime/flash-c5-registers.json. */
#ifndef FUN_FLASH_NATIVE_ESP32C5_H
#define FUN_FLASH_NATIVE_ESP32C5_H
#define FUN_FLASH_SPI1 0x60003000u
#define FUN_FLASH_SPI0 0x60002000u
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
#define FUN_FLASH_CACHE_BUS 0x600c8004u
#define FUN_FLASH_CACHE_BUS_MASK 3u
#define FUN_FLASH_CACHE_PRELOAD 0x600c80d4u
#define FUN_FLASH_CACHE_AUTOLOAD 0x600c8130u
#define FUN_FLASH_DDR (FUN_FLASH_SPI1+0xd4u)
#define FUN_FLASH_EFUSE_CRYPT 0x600b4834u
#define FUN_FLASH_EFUSE_SECURE 0x600b4838u
#define FUN_FLASH_CRYPT_MASK (7u<<16)
#define FUN_FLASH_SECURE_MASK (1u<<25)
#define FUN_FLASH_CODE_BEGIN 0x40800000u
#define FUN_FLASH_CODE_END 0x40860000u
#define FUN_FLASH_RAM_BEGIN 0x40819000u
#define FUN_FLASH_RAM_END 0x40820000u
#define FUN_FLASH_REQUIRE_MASKED_MAIN 1
#endif

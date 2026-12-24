/* SPDX-License-Identifier: MIT */
#ifndef FUN_FLASH_NATIVE_TARGET_H
#define FUN_FLASH_NATIVE_TARGET_H
#if defined(ESP32FUN_ESP32C5)
#include "flash_native_esp32c5.h"
#elif defined(ESP32FUN_ESP32C2) || defined(ESP32FUN_ESP32C6) || defined(ESP32FUN_ESP32H2)
#include "flash_native_c2_c6_h2.h"
#elif defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32S2) || defined(ESP32FUN_ESP32P4)
#include "flash_native_esp32_s2_p4.h"
#else
#include "flash_native_c3_s3.h"
#endif
#ifndef FUN_FLASH_CODE_BEGIN
#define FUN_FLASH_CODE_BEGIN 0x40370000u
#define FUN_FLASH_CODE_END 0x403e0000u
#endif
#ifndef FUN_FLASH_CRYPT_MASK
#define FUN_FLASH_CRYPT_MASK (7u<<18)
#define FUN_FLASH_SECURE_MASK (1u<<20)
#endif
#ifndef FUN_FLASH_EXTRA_SAVE
#define FUN_FLASH_EXTRA_SAVE 0x10u
#endif
#ifndef FUN_FLASH_CLOCK_VALUE
#define FUN_FLASH_CLOCK_VALUE ((15u<<16)|(7u<<8)|15u)
#endif
#ifndef FUN_FLASH_CS_DISABLE_MASK
#define FUN_FLASH_CS_DISABLE_MASK 2u
#endif
#ifndef FUN_FLASH_CACHE_ENABLE_MASK
#define FUN_FLASH_CACHE_ENABLE_MASK 1u
#endif
#ifndef FUN_FLASH_ADDR_MSB
#define FUN_FLASH_ADDR_MSB 0
#endif
#ifndef FUN_FLASH_USER_CS_MASK
#define FUN_FLASH_USER_CS_MASK 0xc0u
#endif
#endif

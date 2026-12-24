/*
 * SPDX-FileCopyrightText: 2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 *                    ESP32-C2 Linker Script Memory Layout
 * This file describes the memory layout (memory blocks) by virtual memory addresses.
 * This linker script is passed through the C preprocessor to include configuration options.
 * Please use preprocessor features sparingly!
 * Restrict to simple macros with numeric values, and/or #if/#endif blocks.
 */
/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Generated conservative numeric SRAM facts. No SDK build dependency. */
#ifndef FUN_BOOT_MEMORY_H
#define FUN_BOOT_MEMORY_H
#include "../fun_boot_image.h"
#if defined(ESP32FUN_ESP32)
#define FUN_BOOT_TARGET_CHIP_ID 0u
static const uint8_t fun_boot_target_memory_id[16]={0x1d,0x04,0x0d,0xef,0x9d,0x3e,0xa3,0xe1,0x99,0x9f,0x1c,0xee,0xd9,0x00,0x20,0xdd};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40090000u,0x40090000u,0x10000u,FUN_BOOT_EXECUTE},
    {0x3ffb0000u,0x3ffb0000u,0x2a200u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x40080400u,0xfc00u},
    {0x3fff0000u,0x4000u},
    {0x3fff4000u,0x2000u},
};
#elif defined(ESP32FUN_ESP32S2)
#define FUN_BOOT_TARGET_CHIP_ID 2u
static const uint8_t fun_boot_target_memory_id[16]={0xcc,0xe2,0x1e,0x62,0xdb,0x18,0x13,0xb5,0xc7,0xbf,0x1f,0x6a,0x90,0xf2,0xb3,0x6c};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40028000u,0x3ffb8000u,0x18000u,FUN_BOOT_EXECUTE},
    {0x3ffd0000u,0x3ffd0000u,0x8000u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x3ffda000u,0xb000u},
    {0x3ffe5000u,0x3b00u},
    {0x3ffe8b00u,0x2000u},
};
#elif defined(ESP32FUN_ESP32S3)
#define FUN_BOOT_TARGET_CHIP_ID 9u
static const uint8_t fun_boot_target_memory_id[16]={0xcc,0x96,0x45,0x4f,0x0f,0x69,0xa7,0xd3,0xd7,0xef,0xf6,0xcf,0x50,0x32,0x87,0xcd};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40380000u,0x3fc90000u,0x30000u,FUN_BOOT_EXECUTE},
    {0x3fcc0000u,0x3fcc0000u,0x16700u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x3fcd8700u,0xa000u},
    {0x3fce2700u,0x5000u},
    {0x3fce7700u,0x2000u},
};
#elif defined(ESP32FUN_ESP32C2)
#define FUN_BOOT_TARGET_CHIP_ID 12u
static const uint8_t fun_boot_target_memory_id[16]={0x11,0x8d,0x6b,0xe6,0x78,0x94,0x7c,0x09,0x83,0xa4,0xc6,0x81,0xff,0x6a,0x0f,0x90};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40380000u,0x3fca0000u,0x20000u,FUN_BOOT_EXECUTE},
    {0x3fcc0000u,0x3fcc0000u,0xab70u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x3fcccb70u,0x9000u},
    {0x3fcd5b70u,0x5000u},
    {0x3fcdab70u,0x2000u},
};
#elif defined(ESP32FUN_ESP32C3)
#define FUN_BOOT_TARGET_CHIP_ID 5u
static const uint8_t fun_boot_target_memory_id[16]={0x16,0x41,0x13,0xd7,0xd3,0xd7,0x6f,0x82,0xdd,0xa8,0xb3,0x48,0x55,0xfd,0x4f,0x3f};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40380000u,0x3fc80000u,0x38000u,FUN_BOOT_EXECUTE},
    {0x3fcb8000u,0x3fcb8000u,0x12710u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x3fccc710u,0x9000u},
    {0x3fcd5710u,0x5000u},
    {0x3fcda710u,0x2000u},
};
#elif defined(ESP32FUN_ESP32C6)
#define FUN_BOOT_TARGET_CHIP_ID 13u
static const uint8_t fun_boot_target_memory_id[16]={0x03,0x53,0x10,0xa5,0xc1,0xb9,0x94,0x52,0x68,0x26,0x01,0xdb,0x09,0x7a,0x4f,0x7e};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40800000u,0x40800000u,0x40000u,FUN_BOOT_EXECUTE},
    {0x40840000u,0x40840000u,0x2a110u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x4086c110u,0x9500u},
    {0x40875610u,0x5000u},
    {0x4087a610u,0x2000u},
};
#elif defined(ESP32FUN_ESP32H2)
#define FUN_BOOT_TARGET_CHIP_ID 16u
static const uint8_t fun_boot_target_memory_id[16]={0xa2,0xb4,0xe0,0x0c,0x42,0x0e,0x65,0xff,0x33,0xd9,0xb7,0x62,0x4f,0x58,0x88,0x21};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40800000u,0x40800000u,0x28000u,FUN_BOOT_EXECUTE},
    {0x40828000u,0x40828000u,0x12ad0u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x4083cad0u,0x9500u},
    {0x40845fd0u,0x5000u},
    {0x4084afd0u,0x2000u},
};
#elif defined(ESP32FUN_ESP32P4)
#define FUN_BOOT_TARGET_CHIP_ID 18u
static const uint8_t fun_boot_target_memory_id[16]={0x29,0x86,0xd4,0xea,0xdd,0x44,0x8b,0xc0,0xf3,0x2e,0x94,0x00,0x8f,0xc5,0x92,0x86};
static const fun_boot_region fun_boot_target_regions[]={
    {0x4ff00000u,0x4ff00000u,0x18000u,FUN_BOOT_EXECUTE},
    {0x4ff18000u,0x4ff18000u,0x10bd0u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x4ff2abd0u,0x9000u},
    {0x4ff33bd0u,0x5000u},
    {0x4ff38bd0u,0x2000u},
};
#elif defined(ESP32FUN_ESP32C5)
#define FUN_BOOT_TARGET_CHIP_ID 23u
static const uint8_t fun_boot_target_memory_id[16]={0xa0,0x67,0x4f,0x29,0x88,0xc9,0x77,0x9c,0xbe,0x36,0x64,0xf4,0xcc,0x3a,0x22,0xfb};
static const fun_boot_region fun_boot_target_regions[]={
    {0x40820000u,0x40820000u,0x20000u,FUN_BOOT_EXECUTE},
    {0x40840000u,0x40840000u,0xc000u,FUN_BOOT_DATA}};
static const fun_boot_exclusion fun_boot_target_exclusions[]={
    {0x40810000u,0x9000u},
    {0x40819000u,0x5000u},
    {0x4081e000u,0x2000u},
};
#else
#error "Missing protected boot memory profile"
#endif
static inline fun_boot_image_policy fun_boot_target_policy(const fun_boot_key *keys,unsigned count,
    uint32_t slot_bytes,uint64_t minimum_version,uint64_t maximum_version,uint32_t input_hz,uint32_t timeout_us)
{
    fun_boot_image_policy p={FUN_BOOT_TARGET_CHIP_ID,slot_bytes,minimum_version,maximum_version,
        FUN_TIMER_GROUPS-1u,input_hz,timeout_us,{0},
        fun_boot_target_regions,2,fun_boot_target_exclusions,3,keys,count};
    for(unsigned i=0;i<16;++i)p.memory_id[i]=fun_boot_target_memory_id[i];
    return p;
}
#endif

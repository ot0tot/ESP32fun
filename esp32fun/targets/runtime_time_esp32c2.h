/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned esp32c2 time facts; no SDK build dependency. */
#ifndef FUN_RUNTIME_TIME_ESP32C2_H
#define FUN_RUNTIME_TIME_ESP32C2_H
#include <stdint.h>
#define FUN_TIME_BASE 0x6001f000u
#define FUN_TIME_CONFIG 0x6001f000u
#define FUN_TIME_LOW 0x6001f004u
#define FUN_TIME_HIGH 0x6001f008u
#define FUN_TIME_UPDATE 0x6001f00cu
#define FUN_TIME_ALARM_LOW 0x6001f010u
#define FUN_TIME_ALARM_HIGH 0x6001f014u
#define FUN_TIME_LOAD_LOW 0x6001f018u
#define FUN_TIME_LOAD_HIGH 0x6001f01cu
#define FUN_TIME_LOAD 0x6001f020u
#define FUN_TIME_INT_ENABLE 0x6001f070u
#define FUN_TIME_INT_RAW 0x6001f074u
#define FUN_TIME_INT_CLEAR 0x6001f07cu
#define FUN_TIME_WDT_CONFIG 0x6001f048u
#define FUN_TIME_REGISTER_CLOCK 0x6001f0fcu
#define FUN_TIME_ALARM_ENABLE 0x400u
#define FUN_TIME_INCREASE 0x40000000u
#define FUN_TIME_ENABLE 0x80000000u
#define FUN_TIME_LATCH 0x80000000u
#define FUN_TIME_DIVIDER_RESET 0x1000u
#define FUN_TIME_DIVIDER_SHIFT 0xdu
#define FUN_TIME_REGISTER_CLOCK_MASK 0xc0000000u
#define FUN_TIME_COUNTER_BITS 0x36u
#define FUN_TIME_BUSY_INTERRUPTS 0x3u
#define FUN_TIME_COUNTER_MASK ((UINT64_C(1)<<FUN_TIME_COUNTER_BITS)-1u)
#define FUN_TIME_XTAL_HZ_PRIMARY 0x18cba80u
#define FUN_TIME_XTAL_HZ_SECONDARY 0x2625a00u
#define FUN_TIME_CLOCK 0x600c0010u
#define FUN_TIME_RESET 0x600c0018u
#define FUN_TIME_CLOCK_MASK 0x2000u
#define FUN_TIME_RESET_MASK 0x2000u
#define FUN_TIME_XTAL 0x200u
#endif

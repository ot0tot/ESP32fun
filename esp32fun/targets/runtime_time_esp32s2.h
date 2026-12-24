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
 * SPDX-FileCopyrightText: 2017-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned esp32s2 time facts; see docs/runtime/time-gpio-xtensa-registers.json. */
#ifndef FUN_RUNTIME_TIME_ESP32S2_H
#define FUN_RUNTIME_TIME_ESP32S2_H
#include <stdint.h>
#define FUN_TIME_BASE 0x3f41f000u
#define FUN_TIME_CONFIG 0x3f41f000u
#define FUN_TIME_OTHER_CONFIG 0x3f41f024u
#define FUN_TIME_LACT_CONFIG 0x3f41f070u
#define FUN_TIME_LOW 0x3f41f004u
#define FUN_TIME_HIGH 0x3f41f008u
#define FUN_TIME_UPDATE 0x3f41f00cu
#define FUN_TIME_ALARM_LOW 0x3f41f010u
#define FUN_TIME_ALARM_HIGH 0x3f41f014u
#define FUN_TIME_LOAD_LOW 0x3f41f018u
#define FUN_TIME_LOAD_HIGH 0x3f41f01cu
#define FUN_TIME_LOAD 0x3f41f020u
#define FUN_TIME_INT_ENABLE 0x3f41f098u
#define FUN_TIME_INT_RAW 0x3f41f09cu
#define FUN_TIME_INT_CLEAR 0x3f41f0a4u
#define FUN_TIME_WDT_CONFIG 0x3f41f048u
#define FUN_TIME_REGISTER_CLOCK 0x3f41f0fcu
#define FUN_TIME_XTAL 0x200u
#define FUN_TIME_ALARM_ENABLE 0x400u
#define FUN_TIME_INCREASE 0x40000000u
#define FUN_TIME_ENABLE 0x80000000u
#define FUN_TIME_LATCH 0x80000000u
#define FUN_TIME_CONFIG_FIXED 0x800u
#define FUN_TIME_CLOCK 0x3f4c0040u
#define FUN_TIME_RESET 0x3f4c0048u
#define FUN_TIME_CLOCK_MASK 0x2000u
#define FUN_TIME_DIVIDER_SHIFT 0xdu
#define FUN_TIME_DIVIDER_RESET 0x0u
#define FUN_TIME_REGISTER_CLOCK_MASK 0x80000000u
#define FUN_TIME_COUNTER_BITS 0x40u
#define FUN_TIME_BUSY_INTERRUPTS 0xfu
#define FUN_TIME_XTAL_HZ_PRIMARY 0x2625a00u
#define FUN_TIME_XTAL_HZ_SECONDARY 0x2625a00u
#define FUN_TIME_COUNTER_MASK UINT64_MAX
#endif

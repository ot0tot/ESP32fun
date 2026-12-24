/**
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32c5 timer-group facts; no SDK dependency.
 * From ESP-IDF 880a203ae603d08a94d06aa01e0d6761958e5e9e:
 * register/soc/timer_group_reg.h, pcr_reg.h and reg_base.h. TG0 layout
 * matches C6; the PCR clock registers moved and the crystal is 48 MHz. */
#ifndef FUN_RUNTIME_TIME_ESP32C5_H
#define FUN_RUNTIME_TIME_ESP32C5_H
#include <stdint.h>
#define FUN_TIME_BASE 0x60008000u
#define FUN_TIME_CONFIG 0x60008000u
#define FUN_TIME_LOW 0x60008004u
#define FUN_TIME_HIGH 0x60008008u
#define FUN_TIME_UPDATE 0x6000800cu
#define FUN_TIME_ALARM_LOW 0x60008010u
#define FUN_TIME_ALARM_HIGH 0x60008014u
#define FUN_TIME_LOAD_LOW 0x60008018u
#define FUN_TIME_LOAD_HIGH 0x6000801cu
#define FUN_TIME_LOAD 0x60008020u
#define FUN_TIME_INT_ENABLE 0x60008070u
#define FUN_TIME_INT_RAW 0x60008074u
#define FUN_TIME_INT_CLEAR 0x6000807cu
#define FUN_TIME_WDT_CONFIG 0x60008048u
#define FUN_TIME_REGISTER_CLOCK 0x600080fcu
#define FUN_TIME_ALARM_ENABLE 0x400u
#define FUN_TIME_INCREASE 0x40000000u
#define FUN_TIME_ENABLE 0x80000000u
#define FUN_TIME_LATCH 0x80000000u
#define FUN_TIME_DIVIDER_RESET 0x1000u
#define FUN_TIME_DIVIDER_SHIFT 0xdu
#define FUN_TIME_REGISTER_CLOCK_MASK 0x80000000u   /* CLK_EN only on C5 */
#define FUN_TIME_COUNTER_BITS 0x36u
#define FUN_TIME_BUSY_INTERRUPTS 0x3u
#define FUN_TIME_COUNTER_MASK ((UINT64_C(1)<<FUN_TIME_COUNTER_BITS)-1u)
#define FUN_TIME_XTAL_HZ_PRIMARY 48000000u
#define FUN_TIME_XTAL_HZ_SECONDARY 48000000u
#define FUN_TIME_CLOCK 0x60096054u                 /* PCR_TIMERGROUP0_CONF */
#define FUN_TIME_RESET 0x60096054u
#define FUN_TIME_CLOCK_MASK 0x1u
#define FUN_TIME_RESET_MASK 0x2u
#define FUN_TIME_FUNCTION_CLOCK 0x60096058u        /* PCR_TIMERGROUP0_TIMER_CLK_CONF */
#define FUN_TIME_FUNCTION_CLOCK_MASK 0x700000u
#define FUN_TIME_FUNCTION_CLOCK_VALUE 0x400000u    /* EN, source 0 = XTAL */
#define FUN_TIME_REGISTER_ISOLATE_MASK 0x10000000u /* ETM_EN */
#define FUN_TIME_XTAL 0x0u
#endif

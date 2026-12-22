/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32p4 timer-group facts; no SDK dependency.
 * From ESP-IDF c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74 (v5.3.1):
 * soc/esp32p4 timer_group_reg.h, hp_sys_clkrst_reg.h, reg_base.h and
 * hal/esp32p4 timer_ll.h. TG0 has two timers; T1 and the WDT are checked as
 * foreign owners. Clocks: APB gate SOC_CLK_CTRL2 bit 21, reset HP_RST_EN1
 * bit 6, T0 function clock PERI_CLK_CTRL20 (source 23:22 = XTAL 0, enable 24). */
#ifndef FUN_RUNTIME_TIME_ESP32P4_H
#define FUN_RUNTIME_TIME_ESP32P4_H
#include <stdint.h>
#define FUN_TIME_BASE 0x500c2000u
#define FUN_TIME_CONFIG 0x500c2000u
#define FUN_TIME_LOW 0x500c2004u
#define FUN_TIME_HIGH 0x500c2008u
#define FUN_TIME_UPDATE 0x500c200cu
#define FUN_TIME_ALARM_LOW 0x500c2010u
#define FUN_TIME_ALARM_HIGH 0x500c2014u
#define FUN_TIME_LOAD_LOW 0x500c2018u
#define FUN_TIME_LOAD_HIGH 0x500c201cu
#define FUN_TIME_LOAD 0x500c2020u
#define FUN_TIME_OTHER_CONFIG 0x500c2024u          /* TIMG_T1CONFIG_REG */
#define FUN_TIME_INT_ENABLE 0x500c2070u
#define FUN_TIME_INT_RAW 0x500c2074u
#define FUN_TIME_INT_CLEAR 0x500c207cu
#define FUN_TIME_WDT_CONFIG 0x500c2048u
#define FUN_TIME_REGISTER_CLOCK 0x500c20fcu
#define FUN_TIME_ALARM_ENABLE 0x400u
#define FUN_TIME_INCREASE 0x40000000u
#define FUN_TIME_ENABLE 0x80000000u
#define FUN_TIME_LATCH 0x80000000u
#define FUN_TIME_DIVIDER_RESET 0x1000u
#define FUN_TIME_DIVIDER_SHIFT 0xdu
#define FUN_TIME_REGISTER_CLOCK_MASK 0x80000000u   /* TIMG_CLK_EN */
#define FUN_TIME_COUNTER_BITS 0x36u
#define FUN_TIME_BUSY_INTERRUPTS 0x7u              /* T0, T1, WDT */
#define FUN_TIME_COUNTER_MASK ((UINT64_C(1)<<FUN_TIME_COUNTER_BITS)-1u)
#define FUN_TIME_XTAL_HZ_PRIMARY 40000000u
#define FUN_TIME_XTAL_HZ_SECONDARY 40000000u
#define FUN_TIME_CLOCK 0x500e601cu                 /* HP_SYS_CLKRST_SOC_CLK_CTRL2 */
#define FUN_TIME_CLOCK_MASK 0x200000u              /* TIMERGRP0_APB_CLK_EN */
#define FUN_TIME_RESET 0x500e60c4u                 /* HP_SYS_CLKRST_HP_RST_EN1 */
#define FUN_TIME_RESET_MASK 0x40u                  /* RST_EN_TIMERGRP0 */
#define FUN_TIME_FUNCTION_CLOCK 0x500e6094u        /* HP_SYS_CLKRST_PERI_CLK_CTRL20 */
#define FUN_TIME_FUNCTION_CLOCK_MASK 0x1c00000u
#define FUN_TIME_FUNCTION_CLOCK_VALUE 0x1000000u   /* T0 EN, source 0 = XTAL */
#define FUN_TIME_REGISTER_ISOLATE_MASK 0x10000000u /* TIMG_ETM_EN */
#define FUN_TIME_XTAL 0x0u
#endif

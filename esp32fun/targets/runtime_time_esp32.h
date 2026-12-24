/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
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
 * SPDX-FileCopyrightText: 2015-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Soc capabilities file, describing the following chip attributes:
 * - Peripheral or feature supported or not
 * - Number of resources (peripheral, channel, etc.)
 * - Maximum / Minimum value of HW, including: buffer/fifo size, length of transaction, frequency
 *   supported, etc.
 *
 * For boolean definitions:
 * - if true: `#define MODULE_[SUBMODULE_]SUPPORT_FEATURE 1`.
 *   (`#define` blank string causes error when checking by `#if x`)
 * - if false: not define anything at all.
 *   (`#ifdef x` is true even when `#define 0` is defined before.)
 *
 * The code depending on this file uses these boolean definitions as `#if x` or `#if !x`.
 * (`#ifdef/ifndef x` is not compatible with `#define x 0`. Though we don't suggest to use `#define
 * x 0`, it's still a risk.)
 *
 * ECO & exceptions:
 * For ECO-ed booleans, `#define x "Not determined"` for them. This will cause error when used by
 * `#if x` and `#if !x`, making these missing definitions more obvious.
 *
 * These defines are parsed and imported as kconfig variables via the script
 * `tools/gen_soc_caps_kconfig/gen_soc_caps_kconfig.py`
 *
 * If this file is changed the script will automatically run the script
 * and generate the kconfig variables as part of the pre-commit hooks.
 *
 * It can also be run manually. For more information, see `${IDF_PATH}/tools/gen_soc_caps_kconfig/README.md`
 */
/*
 * SPDX-FileCopyrightText: 2021-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

// Attention: Timer Group has 3 independent functions: General Purpose Timer, Watchdog Timer and Clock calibration.
//            This Low Level driver only serve the General Purpose Timer function.
/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2010-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Classic TIMG/APB facts; see docs/runtime/time-esp32-registers.json. */
#ifndef FUN_RUNTIME_TIME_ESP32_H
#define FUN_RUNTIME_TIME_ESP32_H
#include <stdint.h>
#define FUN_TIME_BASE 0x3ff5f000u
#define FUN_TIME_CONFIG 0x3ff5f000u
#define FUN_TIME_OTHER_CONFIG 0x3ff5f024u
#define FUN_TIME_LACT_CONFIG 0x3ff5f070u
#define FUN_TIME_LOW 0x3ff5f004u
#define FUN_TIME_HIGH 0x3ff5f008u
#define FUN_TIME_UPDATE 0x3ff5f00cu
#define FUN_TIME_ALARM_LOW 0x3ff5f010u
#define FUN_TIME_ALARM_HIGH 0x3ff5f014u
#define FUN_TIME_LOAD_LOW 0x3ff5f018u
#define FUN_TIME_LOAD_HIGH 0x3ff5f01cu
#define FUN_TIME_LOAD 0x3ff5f020u
#define FUN_TIME_INT_ENABLE 0x3ff5f098u
#define FUN_TIME_INT_RAW 0x3ff5f09cu
#define FUN_TIME_INT_CLEAR 0x3ff5f0a4u
#define FUN_TIME_WDT_CONFIG 0x3ff5f048u
#define FUN_TIME_REGISTER_CLOCK 0x3ff5f0fcu
#define FUN_TIME_ALARM_ENABLE 0x400u
#define FUN_TIME_INCREASE 0x40000000u
#define FUN_TIME_ENABLE 0x80000000u
#define FUN_TIME_CONFIG_FIXED 0x800u
#define FUN_TIME_LATCH 0x80000000u
#define FUN_TIME_XTAL 0x0u
#define FUN_TIME_CLOCK 0x3ff000c0u
#define FUN_TIME_RESET 0x3ff000c4u
#define FUN_TIME_CLOCK_MASK 0x2000u
#define FUN_TIME_RESET_MASK 0x2000u
#define FUN_TIME_DIVIDER_SHIFT 0xdu
#define FUN_TIME_DIVIDER_RESET 0x0u
#define FUN_TIME_REGISTER_CLOCK_MASK 0x80000000u
#define FUN_TIME_COUNTER_BITS 0x40u
#define FUN_TIME_BUSY_INTERRUPTS 0xfu
#define FUN_TIME_COUNTER_MASK UINT64_MAX
#define FUN_TIME_APB_CLOCK 0x1u
#define FUN_TIME_XTAL_HZ_PRIMARY 0x2625a00u
#define FUN_TIME_XTAL_HZ_SECONDARY 0x18cba80u
#define FUN_TIME_CPU_CLOCK 0x3ff48070u
#define FUN_TIME_CPU_PERIOD 0x3ff0003cu
#define FUN_TIME_XTAL_STORE 0x3ff480b0u
#define FUN_TIME_APB_DIVIDER 0x3ff66000u
#define FUN_TIME_OTHER_CORE_CLOCK 0x3ff00030u
#define FUN_TIME_APB_PRE_READ 0x3ff40078u
#define FUN_TIME_CPU_SOURCE_SHIFT 0x1bu
#define FUN_TIME_CPU_SOURCE_MASK 0x18000000u
#define FUN_TIME_CPU_PERIOD_MASK 0x3u
#define FUN_TIME_APB_DIVIDER_MASK 0x3ffu
#define FUN_TIME_XTAL_ROM_LOG_MASK 0x10001u
#define FUN_TIME_OTHER_CORE_MASK 0x1u
#define FUN_TIME_APB_PLL_HZ 0x4c4b400u
/* Exact timer input only: zero refuses unsupported sources, inconsistent
 * crystal declarations, fractional-MHz APB and the unusable divider-one case.
 * RTC bit 0 disables ROM logs; it is not part of the crystal frequency. */
static inline uint32_t fun_time_esp32_apb_input_hz(uint32_t clock,uint32_t period,
                                                uint32_t stored,uint32_t divider,
                                                uint32_t crystal_hz)
{
    if(crystal_hz!=24000000u && crystal_hz!=26000000u && crystal_hz!=40000000u)return 0;
    if((stored&65535u)==(stored>>16) && stored && stored!=UINT32_MAX){
        uint32_t mhz=(stored&65535u)&~(FUN_TIME_XTAL_ROM_LOG_MASK&65535u);
        if(mhz!=crystal_hz/1000000u)return 0;
    }
    unsigned source=(clock&FUN_TIME_CPU_SOURCE_MASK)>>FUN_TIME_CPU_SOURCE_SHIFT;
    if(source==1u)return (period&FUN_TIME_CPU_PERIOD_MASK)<3u ? FUN_TIME_APB_PLL_HZ:0;
    if(source)return 0;
    uint32_t divisor=(divider&FUN_TIME_APB_DIVIDER_MASK)+1u;
    if(crystal_hz%(divisor*1000000u))return 0;
    uint32_t hz=crystal_hz/divisor;
    return hz>=2000000u ? hz:0;
}
#endif

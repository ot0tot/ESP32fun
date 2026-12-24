/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* C5 modem private-FE DAC clock/reset subset, adapted from SDK6.0.2
 * modem_clock_hal.c and modem_syscon_ll.h at commit
 * 7101770dc6db2667b3c477cc31365dd1acd6db4e. Full Apache license:
 * ../../../licenses/Apache-2.0.txt. This diagnostic changes only DAC
 * clock-enable bit21 and DAC reset bit11; it does not establish PBUS or RF. */
#ifndef FUN_MODERN_C5_FE_DAC_CLOCK_H
#define FUN_MODERN_C5_FE_DAC_CLOCK_H
#include "c5_baseband.h"
static inline void fun_modern_c5_fe_dac_clock_enable(void)
{
    fun_modern_c5_update(0x600a9c14u,0,1u<<21);
    fun_modern_c5_update(0x600a9c10u,1u<<11,0);
}
#endif

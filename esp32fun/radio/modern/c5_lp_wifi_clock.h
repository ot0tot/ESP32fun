/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Exact named C5 native LP Wi-Fi power clock subset: WIFIPWR ICG map6,
 * select RC_SLOW/div0, and enable WIFIPWR clock. Inputs: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt. No PMU voltage or
 * retention settings and no captured register-word replay. */
#ifndef FUN_MODERN_C5_LP_WIFI_CLOCK_H
#define FUN_MODERN_C5_LP_WIFI_CLOCK_H
#include "c5_baseband.h"
static inline void fun_modern_c5_lp_wifi_clock_enable(void)
{
    fun_modern_c5_update(0x600af020u,15u<<16,6u<<16);
    fun_modern_c5_update(0x600af00cu,15u,0);
    fun_modern_c5_update(0x600af00cu,0,1u);
    fun_modern_c5_update(0x600af00cu,0xfff0u,0);
    fun_modern_c5_update(0x600af018u,0,1u);
}
/* WIFI_CLOCK_DEPS includes MODEM_CLOCK_COEXIST in SDK modem_clock.c, even
 * with BLE absent. Configure the named active/modem map before the PMU update. */
static inline void fun_modern_c5_coex_clock_enable(void)
{
    fun_modern_c5_update(0x600af020u,15u<<20,6u<<20);
    fun_modern_c5_update(0x600af018u,0,2u);
}
#endif

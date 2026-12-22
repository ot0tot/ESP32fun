/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Named C5 MODEM_APB/WIFI/FE ICG maps from modem_clock_hal/ll and the
 * pinned esp-phy C5 clock enable path. Source inputs: docs/radio-sources.json.
 * Permit modem(state1) and active(state2) clocks, preserving every unrelated
 * field. Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef FUN_MODERN_C5_MODEM_CLOCK_MAP_H
#define FUN_MODERN_C5_MODEM_CLOCK_MAP_H
#include "c5_baseband.h"
static inline void fun_modern_c5_modem_clock_map_enable(void)
{
    const uint32_t modem_apb_mask=15u<<28,wifi_mask=15u<<20,fe_mask=15u<<12;
    const uint32_t modem_and_active=6u;
    fun_modern_c5_update(0x600a9c0cu,modem_apb_mask|wifi_mask|fe_mask,
        (modem_and_active<<28)|(modem_and_active<<20)|(modem_and_active<<12));
}
#endif

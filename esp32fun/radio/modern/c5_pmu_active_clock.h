/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/* Exact C5 rtc_clk_modem_clock_domain_active_state_icg_map_preinit PMU
 * code/trigger subset. Relevant clock maps must already allow ACTIVE(code2).
 * Full license: ../../../licenses/Apache-2.0.txt. Exact pinned SDK sources:
 * docs/radio-sources.json. Trigger registers are write-one commands, never
 * captured/replayed as register state. No voltage/retention/sleep tables. */
#ifndef FUN_MODERN_C5_PMU_ACTIVE_CLOCK_H
#define FUN_MODERN_C5_PMU_ACTIVE_CLOCK_H
#include "c5_baseband.h"
static inline void fun_modern_c5_pmu_clock_update(void)
{
    FUN_MODERN_WRITE32(0x600b00dcu,1u<<31);
    FUN_MODERN_WRITE32(0x600b00d0u,1u<<28);
}
static inline void fun_modern_c5_pmu_active_clock_enable(void)
{
    fun_modern_c5_update(0x600b000cu,3u<<30,2u<<30);
    fun_modern_c5_pmu_clock_update();
}
#endif

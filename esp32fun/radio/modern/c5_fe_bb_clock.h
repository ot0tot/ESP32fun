/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of pinned production phy_init.o:phy_open_fe_bb_clk.
 * Full license: ../../../licenses/Apache-2.0.txt. Exact archive/object
 * input and independent native-stage readbacks: docs/radio-sources.json.
 * Only this narrow three-write primitive is adapted; no radio archive or
 * ROM controller is called. Modem clocks must already be enabled. */
#ifndef FUN_MODERN_C5_FE_BB_CLOCK_H
#define FUN_MODERN_C5_FE_BB_CLOCK_H
#include "c5_baseband.h"
static inline void fun_modern_c5_fe_bb_clock_open(void)
{
    FUN_MODERN_WRITE32(0x600a0400u,0x1e7u);
    fun_modern_c5_update(0x600a0800u,0,3u);
    FUN_MODERN_WRITE32(0x600a7c80u,0xffffffffu);
}
#endif

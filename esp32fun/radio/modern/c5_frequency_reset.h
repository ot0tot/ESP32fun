/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Exact source reconstruction of production phy_hw_freq.o:
 * phy_freq_module_resetn. Separate clear/set reset-release edges at600a001c;
 * no frequency-table replay or whole ROM controller. Full license:
 * ../../../licenses/Apache-2.0.txt. Inputs: docs/radio-sources.json. */
#ifndef FUN_MODERN_C5_FREQUENCY_RESET_H
#define FUN_MODERN_C5_FREQUENCY_RESET_H
#include "c5_baseband.h"
static inline void fun_modern_c5_frequency_module_release(void)
{
    fun_modern_c5_update(0x600a001cu,0x40000000u,0);
    fun_modern_c5_update(0x600a001cu,0,0x40000000u);
}
#endif

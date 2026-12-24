/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of production phy_reg.o:phy_mac_enable_bb.
 * Full license: ../../../licenses/Apache-2.0.txt. Exact input hash:
 * docs/radio-sources.json. Separate source control, not a complete receiver. */
#ifndef FUN_MODERN_C5_MAC_BB_CLOCK_H
#define FUN_MODERN_C5_MAC_BB_CLOCK_H
#include "c5_baseband.h"
static inline int fun_modern_c5_mac_bb_clock_enable(unsigned enable)
{
    if(enable>1u)return FUN_MODERN_INVALID;
    fun_modern_c5_update(0x600a9c18u,0,0x10000000u);
    fun_modern_c5_update(0x600a9c18u,2u,0);
    fun_modern_c5_update(0x600a9c18u,2u,enable<<1);
    return 0;
}
/* Production phy_set_rxclk_en: two RX clock override bits share the PBUS
 * status/control register. Preserve other controls; no TX clock enable. */
static inline int fun_modern_c5_rx_clock_enable(unsigned enable)
{
    if(enable>1u)return FUN_MODERN_INVALID;
    fun_modern_c5_update(0x600a0890u,0xc000u,enable?0xc000u:0);
    return (FUN_MODERN_READ32(0x600a0890u)&0xc000u)==(enable?0xc000u:0)?0:-4;
}
#endif

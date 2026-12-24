/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from S3 clk_tree_ll.h and rtc_clk.c CPU80 transition. Changes:
 * only accept an already-running480MHz native-USB PLL; no PLL programming,
 * no high-speed voltage changes, explicit finite readbacks, source diagnostic.
 * Preserve input notices/hashes in docs/radio-sources.json. Full license:
 * ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_S3_CLOCK80_H
#define FUN_S3_CLOCK80_H
#include "phy_power.h"
#ifdef ESP32FUN_ESP32S3
static inline int fun_s3_clock80(void)
{
    uint32_t period=FX_READ(0x600c0010u),clock=FX_READ(0x600c0060u);
    unsigned source=(clock>>10)&3u;
    if(!(period&4u)||source>1u||(source==1u&&(period&3u)))return -2;
    /* CPU40->80 uses four active LDO slaves. No analog voltage register or
     * USB PLL divider changes; only digital mux/period and LDO slave count. */
    fun_xtensa_update(0x600081fcu,0x3fu<<13,3u<<13);
    fun_xtensa_update(0x600c0010u,3u,0);
    fun_xtensa_update(0x600c0060u,0x3ffu,0);
    fun_xtensa_update(0x600c0060u,3u<<10,1u<<10);
    fun_rom_set_cpu_mhz(80);
    return (FX_READ(0x600c0010u)&7u)==4u &&
           (FX_READ(0x600c0060u)&0xfffu)==0x400u ? 0 : -3;
}
#endif
#endif

/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from C3 clk_tree_ll.h. Diagnostic only: use the already enabled
 * native-USB 480MHz PLL; no analog PLL change or high-frequency mode.
 * Saved mux/period and ROM delay calibration are restored explicitly.
 * Exact source hash/header: docs/radio-sources.json. Full license:
 * ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_LEGACY_C3_CLOCK80_H
#define FUN_LEGACY_C3_CLOCK80_H
#include "analog.h"
typedef struct {uint32_t period,clock,mhz;unsigned active;} legacy_c3_clock_state;
static inline int legacy_c3_clock80(legacy_c3_clock_state *state)
{
    if(!state || state->active)return -2;
    uint32_t period=LEGACY_READ(0x600c0008u),clock=LEGACY_READ(0x600c0058u);
    unsigned source=(clock>>10)&3u;
    if(!(period&4u) || source>1 || (source==1 && (period&3u)))return -2;
    state->period=period;state->clock=clock;state->mhz=fun_cpu_mhz();state->active=1;
    LEGACY_WRITE(0x600c0008u,period&~3u);
    LEGACY_WRITE(0x600c0058u,clock&~0x3ffu);
    LEGACY_WRITE(0x600c0058u,(clock&~0xfffu)|0x400u);
    fun_rom_set_cpu_mhz(80);
    return (LEGACY_READ(0x600c0008u)&7u)==4u &&
           (LEGACY_READ(0x600c0058u)&0xfffu)==0x400u ? 0 : -3;
}
static inline int legacy_c3_clock_restore(legacy_c3_clock_state *state)
{
    if(!state || !state->active)return -2;
    LEGACY_WRITE(0x600c0058u,state->clock);
    LEGACY_WRITE(0x600c0008u,state->period);
    fun_rom_set_cpu_mhz(state->mhz);state->active=0;
    return LEGACY_READ(0x600c0058u)==state->clock && LEGACY_READ(0x600c0008u)==state->period ? 0 : -3;
}
#endif

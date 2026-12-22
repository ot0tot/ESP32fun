/*
 * SPDX-FileCopyrightText: 2023-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Narrow source adaptation of rtc_clk_cpu_freq_to_pll_240_mhz and the PCR
 * clock-tree helpers. 80MHz CPU,40MHz AHB/APB, using the existing source-owned
 * 480MHz PLL. No voltage tables, SDK calls or ROM radio controller.
 * Preserve this notice; inputs: docs/radio-sources.json. Full license:
 * ../../../licenses/Apache-2.0.txt. Caller restores CPU before its PLL. */
#ifndef FUN_MODERN_C5_CPU_CLOCK_H
#define FUN_MODERN_C5_CPU_CLOCK_H
#include "c5_eco2.h"
typedef struct {
    uint32_t root,cpu,ahb,apb,old_mhz;
    unsigned active;
} fun_modern_c5_cpu_clock_state;
static inline int fun_modern_c5_cpu_clock_commit(unsigned budget)
{
    FUN_MODERN_WRITE32(0x60096144u,1u);
    while(budget--)if(!(FUN_MODERN_READ32(0x60096144u)&1u))return 0;
    return FUN_MODERN_TIMEOUT;
}
static inline int fun_modern_c5_cpu_clock_start(fun_modern_c5_cpu_clock_state *s,
    unsigned old_mhz,unsigned budget,void (*set_mhz)(uint32_t))
{
    if(!s||s->active||!old_mhz||!budget||!set_mhz)return FUN_MODERN_INVALID;
    uint32_t root=FUN_MODERN_READ32(0x60096110u);unsigned source=(root>>16)&3u;
    /* C5v1.0/1.1 root ICG erratum: never cross PLL_F160M<->PLL_F240M. */
    if(source!=0u&&source!=3u)return FUN_MODERN_INVALID;
    if(!(FUN_MODERN_READ32(0x60096128u)&1u))return FUN_MODERN_INVALID;
    s->root=root;s->cpu=FUN_MODERN_READ32(0x60096118u);
    s->ahb=FUN_MODERN_READ32(0x6009611cu);s->apb=FUN_MODERN_READ32(0x60096120u);
    s->old_mhz=old_mhz;s->active=1;
    fun_modern_c5_update(0x60096118u,255u,2u); /* 240/3=80MHz */
    fun_modern_c5_update(0x6009611cu,255u,5u); /* 240/6=40MHz */
    fun_modern_c5_update(0x60096120u,0xff00u,0); /* APB=AHB */
    fun_modern_c5_update(0x60096110u,0x30000u,0x30000u);
    int r=fun_modern_c5_cpu_clock_commit(budget);if(r)return r;
    if(((FUN_MODERN_READ32(0x60096110u)>>16)&3u)!=3u||
       (FUN_MODERN_READ32(0x60096118u)&255u)!=2u||
       (FUN_MODERN_READ32(0x6009611cu)&255u)!=5u||
       (FUN_MODERN_READ32(0x60096120u)&0xff00u))return -4;
    set_mhz(80u);return 0;
}
static inline int fun_modern_c5_cpu_clock_restore(fun_modern_c5_cpu_clock_state *s,
    unsigned budget,void (*set_mhz)(uint32_t))
{
    if(!s||!s->active||!budget||!set_mhz)return FUN_MODERN_INVALID;
    fun_modern_c5_update(0x60096118u,255u,s->cpu&255u);
    fun_modern_c5_update(0x6009611cu,255u,s->ahb&255u);
    fun_modern_c5_update(0x60096120u,0xff00u,s->apb&0xff00u);
    fun_modern_c5_update(0x60096110u,0x30000u,s->root&0x30000u);
    int r=fun_modern_c5_cpu_clock_commit(budget);if(r)return r;
    if(((FUN_MODERN_READ32(0x60096110u)^s->root)&0x30000u)||
       ((FUN_MODERN_READ32(0x60096118u)^s->cpu)&255u)||
       ((FUN_MODERN_READ32(0x6009611cu)^s->ahb)&255u)||
       ((FUN_MODERN_READ32(0x60096120u)^s->apb)&0xff00u))return -4;
    set_mhz(s->old_mhz);s->active=0;return 0;
}
#endif

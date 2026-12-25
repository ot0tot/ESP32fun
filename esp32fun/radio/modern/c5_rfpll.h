/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Reviewed source adaptation of production C5 phy_i2c/phy_rfpll primitives.
 * See docs/radio-sources.json for object hashes and the parent license. Configuration
 * values below are named library defaults, not captured board calibration.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C5_RFPLL_H
#define FUN_MODERN_C5_RFPLL_H
#include "c5_eco2.h"

/* Only writable configuration registers are saved. In particular, status
 * registers63:b/c are never treated as writable saved state. */
static const uint8_t fun_modern_c5_rfpll_saved[][2]={
    {0x63,0},{0x63,1},{0x63,2},{0x63,3},{0x63,4},{0x63,5},{0x63,6},{0x63,7},{0x63,8},
    {0x63,0xe},{0x63,0xf},{0x63,0x11},{0x63,0x12},{0x63,0x13},{0x63,0x14},
    {0x63,0x15},{0x63,0x17},{0x63,0x18},{0x63,0x19},{0x63,0x1a},{0x63,0x1b},
    {0x6a,0},{0x6a,1},{0x61,7},{0x61,8},{0x66,4},{0x68,0},{0x68,7}
};
typedef struct {
    uint32_t saved_adc,word,early_clock[3];
    uint8_t saved[sizeof(fun_modern_c5_rfpll_saved)/sizeof(fun_modern_c5_rfpll_saved[0])];
    uint8_t active,code,status,attempts,failed_block,failed_reg,actual,expected;
} fun_modern_c5_rfpll_state;

static inline int fun_modern_c5_rfpll_write(fun_modern_phy_bus *bus,fun_modern_c5_rfpll_state *state,
    unsigned block,unsigned reg,uint8_t value,uint8_t mask,unsigned budget)
{
    int result=fun_modern_phy_write(bus,block,reg,value,budget);
    if(result)return result;
    uint8_t actual;
    result=fun_modern_phy_read(bus,block,reg,&actual,budget);
    if(result)return result;
    if((actual&mask)!=(value&mask)) {
        state->failed_block=(uint8_t)block;state->failed_reg=(uint8_t)reg;
        state->actual=actual;state->expected=value;return -4;
    }
    return 0;
}

/* Basic oscillator/ADC-divider/bias and RFPLL configuration. The RC/filter
 * stage must run first. This deliberately omits PA, TX-power and MAC setup. */
static inline int fun_modern_c5_rfpll_init(fun_modern_phy_bus *bus,
    fun_modern_c5_rfpll_state *state,unsigned budget)
{
    if(!bus || !state || state->active ||
       bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_CRATE_030])return FUN_MODERN_INVALID;
    for(unsigned n=0;n<sizeof(state->saved);++n) {
        int result=fun_modern_phy_read(bus,fun_modern_c5_rfpll_saved[n][0],
            fun_modern_c5_rfpll_saved[n][1],&state->saved[n],budget);
        if(result)return result;
    }
    state->saved_adc=FUN_MODERN_READ32(0x600a0448u);state->active=1;
    state->early_clock[0]=FUN_MODERN_READ32(0x600b0158u);
    state->early_clock[1]=FUN_MODERN_READ32(0x60096088u);
    state->early_clock[2]=FUN_MODERN_READ32(0x6009614cu);
    /* Ordered early phy_rf_init prerequisites, before analog defaults. */
    fun_modern_c5_update(0x600b0158u,0,0x00800000u);
    fun_modern_c5_update(0x60096088u,0,4u);
    fun_modern_c5_update(0x6009614cu,255u,10u);
    /* phy_bbpll_recal has two distinct digital calibration edges. */
    fun_modern_c5_update(0x600af818u,12u,8u);
    fun_modern_c5_update(0x600af818u,12u,4u);
    int result;
#define C5_PLL_FIELD(block,reg,msb,lsb,value) do { \
    result=fun_modern_c5_eco2_write_checked(bus,block,reg,msb,lsb,value,budget); \
    if(result)return result; \
} while(0)
    C5_PLL_FIELD(0x61,8,4,4,0);
    C5_PLL_FIELD(0x61,7,5,5,1);
    C5_PLL_FIELD(0x66,4,4,4,0);
    fun_modern_c5_update(0x600a0448u,8u,0);
    fun_modern_c5_update(0x600a0448u,4u,0);
    C5_PLL_FIELD(0x66,4,2,2,1);
    fun_modern_c5_update(0x600a0448u,2u,0);
    fun_modern_c5_update(0x600a0448u,1u,0);
    /* Production phy_bias_reg_set. */
    C5_PLL_FIELD(0x6a,0,3,0,15);
    C5_PLL_FIELD(0x6a,1,7,4,7);
    C5_PLL_FIELD(0x6a,0,7,4,9);
    C5_PLL_FIELD(0x6a,1,3,0,15);
    /* RFPLL subset of production phy_i2c_init1. Repeated filter/PA writes
     * from that routine are not replayed; fresh RC filters are already set. */
    static const uint8_t defaults[][2]={
        {0x0f,0x3f},{1,0xab},{0x13,0x90},{6,0xe0},{0x15,0x98},
        {0x11,0x0c},{0x14,0x0a},{0,0xdb},{0x0e,0},{8,0x61},{7,0},
        {0x1a,0x11},{0x19,0x48},{0x12,0},{0x18,0xdd}
    };
    for(unsigned n=0;n<sizeof(defaults)/sizeof(defaults[0]);++n) {
        result=fun_modern_c5_rfpll_write(bus,state,0x63,defaults[n][0],defaults[n][1],
            defaults[n][0]?255u:254u,budget);
        if(result)return result;
    }
#undef C5_PLL_FIELD
    return 0;
}

/* 2.4GHz-only bring-up coordinate: explicit48MHz reference, no offset or
 * extended tuning claim. code/status are calibration observables, not a
 * proven lock bit or evidence of an actual RF carrier. */
static inline int fun_modern_c5_rfpll_tune(fun_modern_phy_bus *bus,
    fun_modern_c5_rfpll_state *state,unsigned mhz,unsigned budget)
{
    if(!bus || !state || !state->active || mhz<2402u || mhz>2484u ||
       bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_CRATE_030])return FUN_MODERN_INVALID;
    int result=fun_modern_c5_pll_word(mhz,48u,0,&state->word);
    if(result)return result;
    result=fun_modern_c5_write_sdm(bus,state->word,budget);if(result)return result;
    for(unsigned n=0;n<4;++n) {
        uint8_t actual=0,expected=(uint8_t)(state->word>>(8u*(3u-n)));
        result=fun_modern_phy_read(bus,0x63,2u+n,&actual,budget);if(result)return result;
        if(actual!=expected) {
            state->failed_block=0x63;state->failed_reg=(uint8_t)(2u+n);
            state->actual=actual;state->expected=expected;return -4;
        }
    }
#define C5_PLL_FIELD(block,reg,msb,lsb,value) do { \
    result=fun_modern_phy_write_field(bus,block,reg,msb,lsb,value,budget); \
    if(result)return result; \
} while(0)
    C5_PLL_FIELD(0x63,0x15,4,0,mhz<=2439u?30u:16u);
    C5_PLL_FIELD(0x6a,0,7,4,9);
    result=fun_modern_phy_write(bus,0x63,7,mhz==2402u?128u:0u,budget);if(result)return result;
    uint8_t initial=(uint8_t)(127+((int)mhz-2400)/-3);
    result=fun_modern_phy_write(bus,0x63,0x1b,initial,budget);if(result)return result;
    C5_PLL_FIELD(0x63,0x17,7,4,15);
    C5_PLL_FIELD(0x63,0,0,0,0);C5_PLL_FIELD(0x63,0,0,0,1);
    C5_PLL_FIELD(0x63,0x13,1,1,0);C5_PLL_FIELD(0x63,0x13,0,0,0);
    FUN_MODERN_DELAY_US(5);
    C5_PLL_FIELD(0x63,0x13,0,0,1);
    C5_PLL_FIELD(0x68,0,5,5,1);C5_PLL_FIELD(0x68,7,3,2,2);
    C5_PLL_FIELD(0x68,0,6,6,1);C5_PLL_FIELD(0x68,0,6,6,0);
    FUN_MODERN_DELAY_US(305);
    /* Preserve the vendor's bounded ten-attempt TM7 centering heuristic.
     * Exiting it is not interpreted as independent physical PLL lock. */
    unsigned tm7=1,tm7_ok=0;
    state->attempts=0;
    do {
        C5_PLL_FIELD(0x63,0x0f,7,7,tm7);
        C5_PLL_FIELD(0x63,0,0,0,0);C5_PLL_FIELD(0x63,0,0,0,1);
        FUN_MODERN_DELAY_US(20);
        result=fun_modern_phy_read(bus,0x63,0x0b,&state->code,budget);if(result)return result;
        ++state->attempts;
        if((uint8_t)(state->code-125u)>5u){tm7_ok=1;break;}
        tm7=!tm7;
    } while(state->attempts<10u);
    result=fun_modern_phy_read(bus,0x63,0x0c,&state->status,budget);
    if(result)return result;
    if(!tm7_ok)return -4;
#undef C5_PLL_FIELD
    return 0;
}

static inline int fun_modern_c5_rfpll_restore(fun_modern_phy_bus *bus,
    fun_modern_c5_rfpll_state *state,unsigned budget)
{
    if(!bus || !state || !state->active)return FUN_MODERN_INVALID;
    for(unsigned n=sizeof(state->saved);n;--n) {
        int result=fun_modern_phy_write(bus,fun_modern_c5_rfpll_saved[n-1][0],
            fun_modern_c5_rfpll_saved[n-1][1],state->saved[n-1],budget);
        if(result)return result;
    }
    FUN_MODERN_WRITE32(0x600a0448u,state->saved_adc);
    FUN_MODERN_WRITE32(0x6009614cu,state->early_clock[2]);
    FUN_MODERN_WRITE32(0x60096088u,state->early_clock[1]);
    FUN_MODERN_WRITE32(0x600b0158u,state->early_clock[0]);
    if(((FUN_MODERN_READ32(0x6009614cu)^state->early_clock[2])&255u) ||
       ((FUN_MODERN_READ32(0x60096088u)^state->early_clock[1])&4u) ||
       ((FUN_MODERN_READ32(0x600b0158u)^state->early_clock[0])&0x00800000u))return -4;
    state->active=0;
    return 0;
}
#endif

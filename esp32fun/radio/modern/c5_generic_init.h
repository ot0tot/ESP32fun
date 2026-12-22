/* SPDX-License-Identifier: Apache-2.0 */
/* Original Espressif PHY library notice:
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 *
 * These binary libraries are provided under the same license as the parent
 * esp-idf project - the Apache License 2.0 as provided in the file LICENSE.
 * (The license text refers to this as "Object" form.)
 *
 * Source adaptation of production phy_i2c_init1 and early register_chipv7_phy
 * fields. All entries below are named generic register defaults; RC values
 * come from this execution's source calibration. No board-calibration image,
 * vendor archive, opaque context, or whole ROM PHY/controller is used.
 * See docs/radio-sources.json; complete license: licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C5_GENERIC_INIT_H
#define FUN_MODERN_C5_GENERIC_INIT_H
#include "c5_eco2.h"

typedef struct {
    uint32_t host_saved,frequency_saved;
    uint8_t undo[90][3]; /* block, register, original; includes duplicate writes */
    uint8_t count,active,initialized,failed_block,failed_reg,expected,actual;
} fun_modern_c5_generic_state;

/* Keep normal routing owned until ALL dependent analog/PBUS restoration is
 * finished. A per-transaction helper quite correctly restores its saved host;
 * on a cold chip that saved value is zero, unlike SDK's persistent19c10. */
static inline int fun_modern_c5_generic_save_write(fun_modern_phy_bus *bus,
    fun_modern_c5_generic_state *s,unsigned block,unsigned reg,uint8_t value,
    uint8_t mask,unsigned budget)
{
    if(!s||!s->active||s->count>=90u)return FUN_MODERN_INVALID;
    uint8_t original=0;int r=fun_modern_phy_read(bus,block,reg,&original,budget);if(r)return r;
    s->undo[s->count][0]=(uint8_t)block;s->undo[s->count][1]=(uint8_t)reg;
    s->undo[s->count++][2]=original; /* own rollback before issuing the write */
    s->failed_block=(uint8_t)block;s->failed_reg=(uint8_t)reg;s->expected=value;
    r=fun_modern_phy_write(bus,block,reg,value,budget);if(r)return r;
    r=fun_modern_phy_read(bus,block,reg,&s->actual,budget);if(r)return r;
    return (s->actual&mask)==(value&mask)?0:-4;
}
static inline int fun_modern_c5_generic_begin(fun_modern_phy_bus *bus,
    fun_modern_c5_generic_state *s,unsigned budget)
{
    if(!bus||!s||s->active||!budget||bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_CRATE_030])return FUN_MODERN_INVALID;
    int r=fun_modern_phy_recover_idle(bus,budget);if(r)return r;
    s->host_saved=FUN_MODERN_READ32(0x600af820u);
    s->frequency_saved=FUN_MODERN_READ32(0x600a001cu);
    s->active=1;s->count=s->initialized=0;
    FUN_MODERN_WRITE32(0x600af820u,(s->host_saved&0xfffe000fu)|0x19c10u);
    if((FUN_MODERN_READ32(0x600af820u)&0x1fff0u)!=0x19c10u)return -4;
    /* Exact early6d configuration, preserve the upper three bits. */
    static const uint8_t regs[2]={6,4};
    for(unsigned n=0;n<2u;++n){
        uint8_t old=0;r=fun_modern_phy_read(bus,0x6d,regs[n],&old,budget);if(r)return r;
        r=fun_modern_c5_generic_save_write(bus,s,0x6d,regs[n],(uint8_t)((old&0xe0u)|0x1cu),0x1fu,budget);if(r)return r;
    }
    /* Native frequency-module reset and disable-hardware-set-frequency edge.
     * Native reads two observables but does not spin on them in this build. */
    fun_modern_c5_update(0x600a001cu,0x40000000u,0);
    fun_modern_c5_update(0x600a001cu,0,0x40000000u);
    (void)FUN_MODERN_READ32(0x600ad800u);(void)FUN_MODERN_READ32(0x600a0030u);
    fun_modern_c5_update(0x600a001cu,0,0x20000000u);FUN_MODERN_DELAY_US(2);
    /* The native disable helper does not check whether bit29 remains latched.
     * Its persistent readable semantics are unqualified; record it, but only
     * assert the independently proven reset-release bit30 here. PBUS mirror
     * mutation remains the separate, strict functional acceptance criterion. */
    return (FUN_MODERN_READ32(0x600a001cu)&0x40000000u)?0:-4;
}
/* Dynamic field IDs replace only documented phy_param scalar fields, never
 * the proprietary context structure. AUX410/412/416's static defaults are0. */
enum {C5_INIT_FILTER_I=256,C5_INIT_FILTER_Q,C5_INIT_RX_I_CLAMP,C5_INIT_RX_Q_CLAMP,
      C5_INIT_RX_I,C5_INIT_RX_Q,C5_INIT_LOW_I,C5_INIT_LOW_Q,C5_INIT_HIGH_I,C5_INIT_HIGH_Q};
static const uint16_t fun_modern_c5_generic_rows[44][6]={
    {0x6b,2,0x72,0x6a,0,0xff},{0x6b,3,0xaa,0x6a,1,0x7f},
    {0x6b,14,0x55,0x67,3,0x44},{0x6b,7,0xff,0x67,3,0x44},
    {0x6b,10,8,0x67,2,3},{0x6b,12,0x55,0x67,1,0x6f},
    {0x6b,15,0x81,0x67,5,0x6b},{0x6b,9,0,0x67,29,0xc2},
    {0x6b,5,0x33,0x67,6,C5_INIT_FILTER_I},{0x6b,6,0x30,0x67,8,C5_INIT_RX_I_CLAMP},
    {0x6b,13,0x57,0x67,10,C5_INIT_FILTER_I},{0x6b,8,0xfd,0x67,12,C5_INIT_RX_I},
    {0x6b,4,0xac,0x67,7,C5_INIT_FILTER_Q},{0x6e,5,0x40,0x67,9,C5_INIT_RX_Q_CLAMP},
    {0x6e,7,0x63,0x67,11,C5_INIT_FILTER_Q},{0x6e,8,0x73,0x67,13,C5_INIT_RX_Q},
    {0x6e,9,0x0c,0x67,14,C5_INIT_HIGH_I},{0x6e,13,0x22,0x67,16,C5_INIT_HIGH_I},
    {0x6e,1,0x71,0x67,18,C5_INIT_LOW_I},{0x6e,16,0x63,0x67,20,C5_INIT_LOW_I},
    {0x6e,17,0x73,0x67,15,C5_INIT_HIGH_Q},{0x6e,4,0x47,0x67,17,C5_INIT_HIGH_Q},
    {0x6e,12,0,0x67,19,C5_INIT_LOW_Q},{0x6e,15,0x47,0x67,21,C5_INIT_LOW_Q},
    {0x6e,18,0x44,0x6a,3,15},{0x6e,19,0x63,0x67,3,0x44},
    {0x6e,20,0x73,0x67,3,0x44},{0x63,15,0x3f,0x67,3,0x44},
    {0x63,1,0xab,0x67,3,0x44},{0x63,19,0x90,0x67,3,0x44},
    {0x63,6,0xe0,0x67,3,0x44},{0x63,21,0x98,0x67,3,0x44},
    {0x63,17,0x0c,0x67,3,0x44},{0x63,20,10,0x67,3,0x44},
    {0x63,0,0xdb,0x67,3,0x44},{0x63,14,0,0x67,3,0x44},
    {0x63,8,0x61,0x67,3,0x44},{0x63,7,0,0x67,3,0x44},
    {0x6e,10,0,0x67,3,0x44},{0x6e,11,0,0x67,3,0x44},
    {0x63,26,0x11,0x67,3,0x44},{0x63,25,0x48,0x67,3,0x44},
    {0x63,18,0,0x67,3,0x44},{0x63,24,0xdd,0x67,3,0x44}
};
static inline uint8_t fun_modern_c5_generic_value(unsigned code,const fun_modern_c5_eco2_state *rc)
{
    switch(code){
    case C5_INIT_FILTER_I:return rc->filter_i;case C5_INIT_FILTER_Q:return rc->filter_q;
    case C5_INIT_RX_I_CLAMP:return (uint8_t)fun_modern_c5_clamp(rc->rx_filter_i,10,50);
    case C5_INIT_RX_Q_CLAMP:return (uint8_t)fun_modern_c5_clamp(rc->rx_filter_q,10,60);
    case C5_INIT_RX_I:return rc->rx_filter_i;case C5_INIT_RX_Q:return rc->rx_filter_q;
    case C5_INIT_LOW_I:return rc->tx_low_i;case C5_INIT_LOW_Q:return rc->tx_low_q;
    case C5_INIT_HIGH_I:return rc->tx_high_i;case C5_INIT_HIGH_Q:return rc->tx_high_q;
    default:return (uint8_t)code;
    }
}
static inline int fun_modern_c5_generic_defaults(fun_modern_phy_bus *bus,
    fun_modern_c5_generic_state *s,const fun_modern_c5_eco2_state *rc,unsigned budget)
{
    if(!bus||!s||!s->active||s->initialized||s->count!=2u||!rc||!rc->calibrated||!budget)return FUN_MODERN_INVALID;
    /* Native paired masters execute each row together; serialize the same
     * logical targets through the source bounded bus in row/column order. */
    for(unsigned n=0;n<44u;++n)for(unsigned column=0;column<6u;column+=3u){
        const uint16_t *p=&fun_modern_c5_generic_rows[n][column];
        int r=fun_modern_c5_generic_save_write(bus,s,p[0],p[1],fun_modern_c5_generic_value(p[2],rc),
            p[0]==0x63u&&p[1]==0u?254u:255u,budget);if(r)return r;
    }
    s->initialized=1;return 0;
}
/* Retryable rollback. If a command is still busy, retain ownership, clocks,
 * and saved routing; the caller can wait for/recover idle and retry cleanup. */
static inline int fun_modern_c5_generic_restore(fun_modern_phy_bus *bus,
    fun_modern_c5_generic_state *s,unsigned budget)
{
    if(!bus||!s||!s->active||!budget)return FUN_MODERN_INVALID;
    int r=fun_modern_phy_recover_idle(bus,budget);if(r)return r;
    while(s->count){
        const uint8_t *p=s->undo[s->count-1u];r=fun_modern_phy_write(bus,p[0],p[1],p[2],budget);if(r)return r;
        uint8_t actual=0;r=fun_modern_phy_read(bus,p[0],p[1],&actual,budget);if(r)return r;
        uint8_t mask=p[0]==0x63u&&p[1]==0u?254u:255u;
        if((actual&mask)!=(p[2]&mask))return -4;
        --s->count;
    }
    FUN_MODERN_WRITE32(0x600a001cu,s->frequency_saved);s->initialized=0;return 0;
}
static inline int fun_modern_c5_generic_release(fun_modern_phy_bus *bus,
    fun_modern_c5_generic_state *s,unsigned budget)
{
    if(!bus||!s||!s->active||s->count||!budget)return FUN_MODERN_INVALID;
    int r=fun_modern_phy_recover_idle(bus,budget);if(r)return r;
    FUN_MODERN_WRITE32(0x600af820u,s->host_saved);
    if(FUN_MODERN_READ32(0x600af820u)!=s->host_saved)return -4;
    s->active=0;return 0;
}
#endif

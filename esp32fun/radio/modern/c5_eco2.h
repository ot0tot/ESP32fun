/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source adaptation of individually inspected PHY primitives. Reference and
 * captured-ROM hashes are recorded in docs/radio-sources.json. The permanent ECO2 ROM
 * ABI differs from both preproduction MMIO and the newer1080-byte library.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C5_ECO2_H
#define FUN_MODERN_C5_ECO2_H
#include "analog.h"

#ifndef FUN_MODERN_DELAY_US
#error "Define FUN_MODERN_DELAY_US before including c5_eco2.h"
#endif

/* This state is owned by source; it is never installed into the ROM's global
 * context pointer. Calibration is measured anew on the current powered chip. */
typedef struct {
    uint32_t saved[15];
    uint8_t rc_raw, filter_i, filter_q, rx_filter_i, rx_filter_q;
    uint8_t tx_high_i, tx_high_q, tx_low_i, tx_low_q;
    uint8_t powered, calibrated;
} fun_modern_c5_eco2_state;
static const uintptr_t fun_modern_c5_eco2_power_registers[]={
    /* Dependency order: restore this list backwards, keeping APB/analog
     * clocks alive until dependent register restoration has completed. */
    0x600af020u,0x600af01cu,0x600af024u,0x600af018u,0x600a9c14u,
    0x600a9c18u,0x600b0158u,0x600b00ccu,0x600af824u,0x600af828u,
    0x600af82cu,0x600a0400u,0x600a0800u,0x600a7c80u,0x600af818u
};
#define FUN_MODERN_C5_POWER_REGISTERS 15u

static inline void fun_modern_c5_update(uintptr_t address, uint32_t clear, uint32_t set)
{
    FUN_MODERN_WRITE32(address,(FUN_MODERN_READ32(address)&~clear)|set);
}

/* Actual ECO2 open_i2c_xpd/clock-divider/FE-clock primitives, expressed as
 * ordered volatile source accesses. The two power pulse edges must remain
 * separate even when adjacent read/write values look reducible. */
static inline int fun_modern_c5_eco2_power_on(fun_modern_phy_bus *bus,
                                             fun_modern_c5_eco2_state *state)
{
    if(!bus || !state || bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_ROM_ECO2] ||
       bus->poisoned || state->powered) return FUN_MODERN_INVALID;
    state->powered=state->calibrated=0;
    for(unsigned n=0;n<FUN_MODERN_C5_POWER_REGISTERS;++n)
        state->saved[n]=FUN_MODERN_READ32(fun_modern_c5_eco2_power_registers[n]);
    /* A bare runtime has not initialized the modem PMU-state clock maps.
     * Production PAC: LP_APB/I2C ICG maps are bits28/24, active state=bit2;
     * force-on bit2 and reset bit2 belong to the analog I2C master. */
    fun_modern_c5_update(0x600af020u,0xff000000u,0x44000000u);
    fun_modern_c5_update(0x600af01cu,0,4u);
    fun_modern_c5_update(0x600af024u,4u,0);
    fun_modern_c5_update(0x600af018u,0,4u);
    fun_modern_c5_update(0x600a9c14u,0,0x404u);
    fun_modern_c5_update(0x600a9c18u,2u,0);
    fun_modern_c5_update(0x600b0158u,0,0xf3000000u);
    fun_modern_c5_update(0x600b00ccu,0,0x10000000u);
    if(!(FUN_MODERN_READ32(0x600b0158u)&0x08000000u)) {
        fun_modern_c5_update(0x600b0158u,0,0x08000000u);
        fun_modern_c5_update(0x600b0158u,0x04000000u,0);
        fun_modern_c5_update(0x600b0158u,0,0x04000000u);
    }
    if(!(FUN_MODERN_READ32(0x600b0158u)&0x04000000u))
        fun_modern_c5_update(0x600b0158u,0,0x04000000u);
    for(uintptr_t divider=0x600af824u;divider<=0x600af82cu;divider+=4u) {
        fun_modern_c5_update(divider,0x000007c0u,0);
        fun_modern_c5_update(divider,0x0000003fu,1u);
    }
    FUN_MODERN_WRITE32(0x600a0400u,0x1e7u);
    fun_modern_c5_update(0x600a0800u,0,3u);
    FUN_MODERN_WRITE32(0x600a7c80u,0xffffffffu);
    fun_modern_c5_update(0x600af818u,0x600u,0x400u);
    fun_modern_c5_update(0x600af818u,0,0x40u);
    state->powered=1;
    return 0;
}

/* Do not remove an active controller's clock on timeout. The caller can
 * recover the bus first and retry. Calibration fields are explicitly invalid
 * once the power/clock state is restored. */
static inline int fun_modern_c5_eco2_stop(fun_modern_phy_bus *bus,
                                         fun_modern_c5_eco2_state *state,
                                         unsigned budget)
{
    if(!bus || !state || !state->powered ||
       bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_ROM_ECO2])return FUN_MODERN_INVALID;
    int result=fun_modern_phy_recover_idle(bus,budget);
    if(result)return result;
    for(unsigned n=FUN_MODERN_C5_POWER_REGISTERS;n;--n)
        FUN_MODERN_WRITE32(fun_modern_c5_eco2_power_registers[n-1],state->saved[n-1]);
    state->powered=state->calibrated=0;
    return 0;
}

static inline int fun_modern_c5_clamp(int value,int low,int high)
{
    return value<low?low:value>high?high:value;
}

/* Stable setup fields provide a live read-after-write check; a bus returning
 * constant zeros cannot pass simply because an independent reader also does.
 * Pulse/start fields are deliberately not checked by this helper. */
static inline int fun_modern_c5_eco2_write_checked(fun_modern_phy_bus *bus,
    unsigned block,unsigned reg,unsigned msb,unsigned lsb,unsigned value,unsigned budget)
{
    int result=fun_modern_phy_write_field(bus,block,reg,msb,lsb,value,budget);
    if(result)return result;
    uint8_t actual=0;
    result=fun_modern_phy_read(bus,block,reg,&actual,budget);
    if(result)return result;
    return ((actual>>lsb)&((1u<<(msb-lsb+1u))-1u))==value?0:-4;
}

/* RC oscillator measurement and the associated I/Q filter-code calculation.
 * Unlike the ROM primitive, all analog polls are bounded. Zero is a valid
 * raw hardware code, not a fabricated timeout reading. */
static inline int fun_modern_c5_eco2_rc_cal(fun_modern_phy_bus *bus,
                                          fun_modern_c5_eco2_state *state,
                                          unsigned budget)
{
    if(!bus || !state || !state->powered ||
       bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_ROM_ECO2])return FUN_MODERN_INVALID;
    state->calibrated=0;
    int result;
#define C5_FIELD(block,reg,msb,lsb,value) do { \
    result=fun_modern_phy_write_field(bus,block,reg,msb,lsb,value,budget); \
    if(result)return result; \
} while(0)
    const uint8_t settings[][5]={{0x6b,0x11,5,4,2},{0x6b,0x0f,7,3,2},
        {0x6b,0x13,5,2,11},{0x61,8,2,2,1}};
    for(unsigned n=0;n<sizeof(settings)/sizeof(settings[0]);++n) {
        result=fun_modern_c5_eco2_write_checked(bus,settings[n][0],settings[n][1],
            settings[n][2],settings[n][3],settings[n][4],budget);
        if(result)return result;
    }
    C5_FIELD(0x6b,0x13,0,0,1);
    C5_FIELD(0x6b,0x13,1,1,0);
    C5_FIELD(0x6b,0x13,1,1,1);
    FUN_MODERN_DELAY_US(100);
    uint8_t raw;
    result=fun_modern_phy_read(bus,0x6b,0x14,&raw,budget);
    if(result)return result;
    C5_FIELD(0x61,8,2,2,0);
    C5_FIELD(0x6b,0x13,0,0,0);
    state->rc_raw=raw&63u;
    int scaled=((int)state->rc_raw*8-52)/14;
    int i=scaled+10,q=scaled*6/5+10;
    state->filter_i=(uint8_t)fun_modern_c5_clamp(i,10,50);
    state->filter_q=(uint8_t)fun_modern_c5_clamp(q,10,50);
    state->rx_filter_i=state->filter_i-2u;
    state->rx_filter_q=state->filter_q-2u;
    state->tx_high_i=state->tx_high_q=63;
    state->tx_low_i=(uint8_t)fun_modern_c5_clamp(i,10,60);
    state->tx_low_q=(uint8_t)fun_modern_c5_clamp(q,10,60);
    state->calibrated=1;
#undef C5_FIELD
    return 0;
}

/* Reproduce the separately inspected ROM filter_dcap_set from fresh RC data.
 * No saved RF trace, linked archive, or ROM helper is used. */
static inline int fun_modern_c5_eco2_filter_init(fun_modern_phy_bus *bus,
                                               const fun_modern_c5_eco2_state *state,
                                               unsigned budget)
{
    if(!bus || !state || !state->calibrated ||
       bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_ROM_ECO2])return FUN_MODERN_INVALID;
    int result;
    const uint8_t fields[][4]={{0x1d,3,2,0},{5,6,6,1},{5,3,3,1},{2,7,5,0}};
    for(unsigned n=0;n<sizeof(fields)/sizeof(fields[0]);++n) {
        result=fun_modern_phy_write_field(bus,0x67,fields[n][0],fields[n][1],fields[n][2],fields[n][3],budget);
        if(result)return result;
    }
    const uint8_t values[]={state->filter_i,state->filter_q,state->rx_filter_i,state->rx_filter_q,
        state->filter_i,state->filter_q,state->rx_filter_i,state->rx_filter_q,
        state->tx_low_i,state->tx_low_q,state->tx_low_i,state->tx_low_q,
        state->tx_high_i,state->tx_high_q,state->tx_high_i,state->tx_high_q};
    for(unsigned n=0;n<sizeof(values);++n) {
        result=fun_modern_phy_write(bus,0x67,6u+n,values[n],budget);
        if(result)return result;
    }
    return 0;
}
#endif

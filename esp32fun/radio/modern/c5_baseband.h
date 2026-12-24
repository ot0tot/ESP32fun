/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source adaptation of the pinned production C5 phy_reg/phy_pbus/phy_pwdet
 * primitives; provenance in docs/radio-sources.json. No register traces, archive code or
 * implicit ROM parameter structure are installed by this implementation.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C5_BASEBAND_H
#define FUN_MODERN_C5_BASEBAND_H
#include "c5_eco2.h"

static const uintptr_t fun_modern_c5_bb_registers[]={
    /* First four are dependency clocks/reset; save before enabling clocks. */
    0x600a9c0cu,0x600a9c08u,0x600a9c14u,0x600a9c10u,
    0x600a0894u,0x600a0444u,0x600a0408u,0x600a040cu,0x600a0438u,
    0x600a0c0cu,0x600a043cu,0x600a0888u,0x600a0c20u,0x600a0870u,
    0x600a0810u,0x600a0814u,0x600a0808u,0x600a0818u,0x6000e000u,
    0x600b1054u,0x600a0c04u,0x600a0c08u,0x600a0434u,
    0x600a7848u,0x600a7400u,0x600a7808u,0x600a78dcu,0x600a78e4u,
    0x600a790cu,0x600a7ca8u,0x600a7980u,0x600a7890u,0x600a7a28u,
    0x600a7cd0u,0x600a7c00u,0x600a9c18u,0x600a743cu,0x600a78a4u,
    0x600a7a2cu,0x600a7428u,0x600a702cu,0x600a7128u,0x600a713cu,
    0x600a7094u,0x600a08bcu,0x600a71b0u,0x600a7034u,0x600a7158u,
    0x600a0c38u,0x600a0c3cu,0x600a7068u,0x600a7018u,0x600a7c44u,
    0x600a7c50u,0x600a711cu,0x600a7030u,0x600a7120u,0x600a7c28u,
    0x600a0884u,0x600a088cu,
    0x600a7044u,0x600a7124u,0x600a8004u,0x600a7104u,0x600a71d8u,0x600a7014u,
    0x600a044cu,0x600a0450u,
    0x600a8070u,0x600a8010u,0x600a8018u,0x600a801cu,0x600a8020u,
    0x600a8028u,0x600a802cu,0x600a8078u,0x600a7048u,0x600a8024u,
    0x600a7058u,0x600a78c8u,0x600a70c4u,
    0x600a0874u,0x600a70a0u,0x600a7064u,0x600a7114u
};
static const uint8_t fun_modern_c5_bb_power_pairs[][2]={
    {7,1},{7,2},{8,1},{8,2},{9,1},{9,2},{10,1},{10,2},{4,1},{4,2},
    {5,1},{6,1},{0,1},{0,2},{1,1},{1,2},{2,1},{3,1},{2,2},{3,2}
};
typedef struct {
    uint32_t saved[sizeof(fun_modern_c5_bb_registers)/sizeof(fun_modern_c5_bb_registers[0])];
    uint16_t pbus[sizeof(fun_modern_c5_bb_power_pairs)/sizeof(fun_modern_c5_bb_power_pairs[0])];
    uint8_t active,verified,failed_unit,failed_path;
    uint16_t expected,actual;
} fun_modern_c5_bb_state;

/* Production PBUS mirror mapping, independently decoded from phy_pbus_rd_addr.
 * There is no generated jump table or external context dependency here. */
static inline int fun_modern_c5_pbus_read(unsigned unit,unsigned path,uint16_t *value)
{
    if(unit>10u || path<1u || path>2u || !value)return FUN_MODERN_INVALID;
    static const uintptr_t addresses[11][2]={
        {0x600a0894u,0x600a0894u},{0x600a0898u,0x600a0898u},
        {0x600a0898u,0x600a089cu},{0x600a089cu,0x600a089cu},
        {0x600a08a0u,0x600a08a0u},{0x600a08a0u,0x600a08a4u},
        {0x600a08a4u,0x600a08a4u},{0x600a08a4u,0x600a08a8u},
        {0x600a08a8u,0x600a08a8u},{0x600a08acu,0x600a08acu},
        {0x600a08acu,0x600a08b0u}
    };
    static const uint8_t shifts[11][2]={{9,0},{18,9},{0,18},{9,0},{18,9},
        {0,18},{9,9},{0,18},{9,0},{18,9},{0,0}};
    *value=(uint16_t)((FUN_MODERN_READ32(addresses[unit][path-1])>>shifts[unit][path-1])&511u);
    return 0;
}
static inline int fun_modern_c5_pbus_force(unsigned unit,unsigned path,unsigned value,unsigned budget)
{
    if(unit>10u || path<1u || path>2u || value>511u)return FUN_MODERN_INVALID;
    while(budget && (FUN_MODERN_READ32(0x600a0890u)&0x80000000u))--budget;
    if(!budget)return FUN_MODERN_TIMEOUT;
    uint32_t command=FUN_MODERN_READ32(0x600a0884u)&0xfffe0001u;
    command|=((value<<6)|(unit<<2)|(path<<15))&0x1fffcu;
    FUN_MODERN_WRITE32(0x600a0884u,command|2u);
    while(budget) {
        --budget;
        if(!(FUN_MODERN_READ32(0x600a0890u)&0x80000000u)) {
            fun_modern_c5_update(0x600a0884u,2u,0);return 0;
        }
    }
    return FUN_MODERN_TIMEOUT;
}

static inline void fun_modern_c5_fe_init_2g(void)
{
    /* Current production offsets; several differ from ECO2 ROM veneers. */
    fun_modern_c5_update(0x600a0894u,0,0x400000u);
    fun_modern_c5_update(0x600a0444u,0x100u,0);
    fun_modern_c5_update(0x600a0408u,0xff000000u,0xb4000000u);
    fun_modern_c5_update(0x600a040cu,0,4);
    fun_modern_c5_update(0x600a0438u,0,0xe0000000u);
    fun_modern_c5_update(0x600a0c0cu,0,0x6000u);
    fun_modern_c5_update(0x600a043cu,0xffffu,0);
    fun_modern_c5_update(0x600a0888u,0x20000000u,0);
    fun_modern_c5_update(0x600a0c20u,255u,0x57u);
    fun_modern_c5_update(0x600a0870u,0xff00u,0x9600u);
    /* Power detector and DAC scale setup; TX clocks/PA remain disabled. */
    FUN_MODERN_WRITE32(0x600a0810u,0x0f0f0fffu);
    FUN_MODERN_WRITE32(0x600a0814u,0x00ff0f64u);
    fun_modern_c5_update(0x600a0808u,0xff0u,0x500u);
    FUN_MODERN_WRITE32(0x600a0818u,0xaaaau);
    fun_modern_c5_update(0x600a0808u,0x700000u,0x200000u);
    fun_modern_c5_update(0x6000e000u,0,0x20000000u);
    fun_modern_c5_update(0x600b1054u,0xe0000000u,0x80000000u);
    fun_modern_c5_update(0x600a0c04u,0xffff00u,0xffff00u);
    fun_modern_c5_update(0x600a0c08u,0,0x06000000u);
    fun_modern_c5_update(0x600a0434u,0x00c00000u,0);
}

/* Production phy_set_rx_gain_table calls phy_agc_max_gain_set after writing
 * its ladder. The initial calibration ceiling is not the final work-mode
 * range. gain is that native setter's argument (last ladder index for the
 * captured 0..83 table), not an RF gain in dB. Preserve the BT range field. */
static inline int fun_modern_c5_rx_gain_limit(unsigned gain)
{
    if(!gain || gain>89u)return FUN_MODERN_INVALID;
    fun_modern_c5_update(0x600a713cu,0x1fc0000u,(gain-1u)<<18);
    fun_modern_c5_update(0x600a7094u,0x1fcu,(gain-1u)<<2);
    fun_modern_c5_update(0x600a702cu,0x7f00u,gain<<8);
    fun_modern_c5_update(0x600a08bcu,0xff0u,gain<<4);
    fun_modern_c5_update(0x600a0444u,0,0x800u);
    return ((FUN_MODERN_READ32(0x600a713cu)>>18)&127u)==gain-1u &&
        ((FUN_MODERN_READ32(0x600a7094u)>>2)&127u)==gain-1u &&
        ((FUN_MODERN_READ32(0x600a702cu)>>8)&127u)==gain &&
        ((FUN_MODERN_READ32(0x600a08bcu)>>4)&255u)==gain?0:-4;
}

static inline void fun_modern_c5_bb_init_2g(unsigned gain)
{
    fun_modern_c5_update(0x600a7848u,0xffffffu,0x0433afu);
    fun_modern_c5_update(0x600a7848u,0x1f000000u,0x17000000u);
    fun_modern_c5_update(0x600a7400u,0,0x6000u);
    fun_modern_c5_update(0x600a7808u,0x3f80u,0x3000u);
    fun_modern_c5_update(0x600a78dcu,0x3f80u,0x100u);
    fun_modern_c5_update(0x600a78e4u,0x400000u,0);
    fun_modern_c5_update(0x600a790cu,0x800u,0);
    fun_modern_c5_update(0x600a7ca8u,0,0x100000u);
    fun_modern_c5_update(0x600a7980u,0x2000000u,0);
    fun_modern_c5_update(0x600a7890u,0x2000000u,0);
    fun_modern_c5_update(0x600a7890u,0,0x1000000u);
    fun_modern_c5_update(0x600a7a28u,0x400000u,0);
    fun_modern_c5_update(0x600a7cd0u,0,0xf000fu);
    fun_modern_c5_update(0x600a7c00u,0,0x200u);
    fun_modern_c5_update(0x600a9c18u,0,0x800u);
    fun_modern_c5_update(0x600a743cu,0xc0u,0);
    fun_modern_c5_update(0x600a743cu,0x100u,0);
    fun_modern_c5_update(0x600a78a4u,0xf000u,0x7000u);
    fun_modern_c5_update(0x600a7a2cu,0x600u,0);
    fun_modern_c5_update(0x600a7428u,0,0x4000u);
    fun_modern_c5_update(0x600a7428u,0x3f00u,0x1400u);
    /* Explicit diagnostic gain ceiling, not a fabricated calibrated value. */
    fun_modern_c5_update(0x600a702cu,0xff000000u,0x32000000u);
    fun_modern_c5_update(0x600a702cu,0,0x800000u);
    fun_modern_c5_update(0x600a702cu,0x800000u,0);
    fun_modern_c5_update(0x600a7128u,0xff000000u,0xd2000000u);
    fun_modern_c5_update(0x600a713cu,0x1fc0000u,((gain-1u)<<18)&0x1fc0000u);
    fun_modern_c5_update(0x600a7094u,0x1fcu,((gain-1u)<<2)&0x1fcu);
    fun_modern_c5_update(0x600a702cu,0x7f00u,gain<<8);
    fun_modern_c5_update(0x600a08bcu,0xff0u,gain<<4);
    fun_modern_c5_update(0x600a08bcu,0xff000u,90u<<12);
    fun_modern_c5_update(0x600a0444u,0,0x800u);
    fun_modern_c5_update(0x600a71b0u,0xfe00000u,0x3c00000u);
    fun_modern_c5_update(0x600a7034u,0x7f000000u,0x0a000000u);
    fun_modern_c5_update(0x600a7158u,127u,13u);
    fun_modern_c5_update(0x600a0c38u,0,0x80000000u);
    fun_modern_c5_update(0x600a0c3cu,511u,50u);
    FUN_MODERN_WRITE32(0x600a7068u,0xff00u);
    fun_modern_c5_update(0x600a7018u,0,0x10800000u);
    fun_modern_c5_update(0x600a7c44u,0,1u);
    fun_modern_c5_update(0x600a7c50u,0,1u);
    fun_modern_c5_update(0x600a711cu,0x17ffu,0);
    fun_modern_c5_update(0x600a7030u,0x3f800u,0x1a000u);
    fun_modern_c5_update(0x600a7120u,0xff00ff00u,0x1e001e00u);
    fun_modern_c5_update(0x600a7c28u,0,2u);
    fun_modern_c5_update(0x600a7c28u,2u,0);
}

/* Complete production bb_agc_reg_update, before rx_11b_opt and BB FSM reset.
 * Generic decoder/AGC constants from phy_reg.o; no per-board calibration. */
static inline void fun_modern_c5_bb_agc_update(void)
{
    FUN_MODERN_WRITE32(0x600a8070u,0x8c7u);
    FUN_MODERN_WRITE32(0x600a78a4u,0x1721fu);
    fun_modern_c5_update(0x600a8004u,0x04000000u,0);
    FUN_MODERN_WRITE32(0x600a8010u,0x852a1u);
    FUN_MODERN_WRITE32(0x600a8018u,0x600030u);
    FUN_MODERN_WRITE32(0x600a801cu,0x10000a0u);
    FUN_MODERN_WRITE32(0x600a8020u,384u);
    FUN_MODERN_WRITE32(0x600a8028u,0xc0403020u);
    FUN_MODERN_WRITE32(0x600a802cu,0x1000080u);
    fun_modern_c5_update(0x600a8078u,0,0x700000u);
    FUN_MODERN_WRITE32(0x600a7044u,0xfe3fe1feu);
    FUN_MODERN_WRITE32(0x600a7048u,0xff7da4f3u);
    FUN_MODERN_WRITE32(0x600a7104u,0x06acc7c8u);
    FUN_MODERN_WRITE32(0x600a7124u,0xb2208553u);
    fun_modern_c5_update(0x600a8024u,0xc00000u,0);
    fun_modern_c5_update(0x600a7058u,0x80000000u,0);
    fun_modern_c5_update(0x600a7a28u,0,0x400000u);
    fun_modern_c5_update(0x600a7a28u,0x3c0000u,0);
    fun_modern_c5_update(0x600a9c18u,0,0x3800u);
    fun_modern_c5_update(0x600a78c8u,0x3f80u,0xf00u);
    fun_modern_c5_update(0x600a70c4u,0,0x08000000u);
}

/* Channel-dependent normal-RX reciprocal and the native enabled11b path.
 * Source formulas from phy_nrx_freq_set, phy_enable_agc, phy_rx_11b_opt(1).
 * Preserve the original Espressif notice above. See docs/radio-sources.json.
 * Caller owns the writable register vector and RFPLL ADC fields. */
static inline int fun_modern_c5_rx_channel_2g(fun_modern_phy_bus *bus,unsigned mhz,unsigned budget)
{
    if(!bus||mhz<2402u||mhz>2484u||!budget)return FUN_MODERN_INVALID;
    int r=fun_modern_phy_write_field(bus,0x66,4,2,2,1,budget);if(r)return r;
    /* phy_adc_rate_set(0), after MAC reset:80MHz normal ADC path. */
    fun_modern_c5_update(0x600a0448u,2u,0);fun_modern_c5_update(0x600a0448u,1u,0);
    uint32_t reciprocal=((0x7fffffffu/mhz)+4u)>>3;
    fun_modern_c5_update(0x600a7848u,0x1f000000u,0x17000000u);
    fun_modern_c5_update(0x600a7848u,0xffffffu,reciprocal);
    /* RX part of phy_set_chan_reg: HT20 digital/filter selection and the
     * normal2.4GHz receive compensation. No TX-cap or power fields. */
    fun_modern_c5_update(0x600a9c18u,12u,0);
    fun_modern_c5_update(0x600a0874u,0x90000u,0);
    fun_modern_c5_update(0x600a0874u,0x60000u,0);
    fun_modern_c5_update(0x600a0874u,0x300000u,0);
    fun_modern_c5_update(0x600a702cu,255u,0xe0u);
    fun_modern_c5_update(0x600a70a0u,0xff000000u,0xe0000000u);
    FUN_MODERN_WRITE32(0x600a7064u,0x1c2e363bu);
    FUN_MODERN_WRITE32(0x600a7114u,0x1c2e363bu);
    /* Late bb_agc_reg_update follows bb_reg_init_new and overrides its
     * calibration-time bit22 clear. This is the named normal RX operation. */
    fun_modern_c5_update(0x600a7a28u,0,0x400000u);
    fun_modern_c5_update(0x600a7a28u,0x3c0000u,0);
    fun_modern_c5_update(0x600a7030u,0x20000000u,0);
    fun_modern_c5_update(0x600a702cu,0,0x800000u);fun_modern_c5_update(0x600a702cu,0x800000u,0);
    fun_modern_c5_update(0x600a7044u,0,0x003f0000u);
    fun_modern_c5_update(0x600a7044u,0x3f00u,0x2100u);
    fun_modern_c5_update(0x600a7124u,0xfc00u,0x8400u);
    fun_modern_c5_update(0x600a7124u,15u,3u);
    fun_modern_c5_update(0x600a8004u,0xf000u,0x9000u);
    fun_modern_c5_update(0x600a7104u,0x1ffu,0x1bcu);
    fun_modern_c5_update(0x600a71d8u,0x3fe00u,0x3cc00u);
    fun_modern_c5_update(0x600a7014u,0xff800000u,0xff000000u);
    /* phy_reg_init_new finishes with phy_rx_pkdet_num_set, after the
     * calibration-only phy_pkdadc_set window installed by bb_init above.
     * The generic analog owner already saves/restores 67:29. */
    r=fun_modern_phy_write_field(bus,0x67,29,4,4,1,budget);if(r)return r;
    fun_modern_c5_update(0x600a0c38u,7u,0);
    fun_modern_c5_update(0x600a0c38u,0,0x20000000u);
    /* Peak-detect DC code, 0x600a0c3c bits 19:9. Native rx_pkdet_dc_cal
     * (end of chip_v7_set_chan) starts at 500 and converged there on this
     * board (0x0063e832); the source left it 0 and no frame left the MAC queue
     * until a native boot had set it (TX bisection, Oct 30). Fixed start
     * value only; the measured loop is not implemented. */
    fun_modern_c5_update(0x600a0c3cu,0xffe00u,500u<<9);
    FUN_MODERN_WRITE32(0x600a7068u,0x808u);
    /* phy_rxevm_reset_mem (phy_rf_init) and phy_bb_dcmem_clr (phy_chip_set_chan):
     * reset-edge pulses for BB memories that hold power-up garbage otherwise. */
    fun_modern_c5_update(0x600a7a34u,0,2u);fun_modern_c5_update(0x600a7a34u,2u,0);
    fun_modern_c5_update(0x600a7c50u,0,0x100u);fun_modern_c5_update(0x600a7c50u,0x100u,0);
    fun_modern_c5_update(0x600a703cu,0,0x100000u);fun_modern_c5_update(0x600a703cu,0x100000u,0);
    /* phy_reg_init_new resets BB FSM after late AGC/11b configuration. */
    fun_modern_c5_update(0x600a7c28u,0,2u);
    fun_modern_c5_update(0x600a7c28u,2u,0);
    return (FUN_MODERN_READ32(0x600a7848u)&0x1fffffffu)==(0x17000000u|reciprocal)&&
        !(FUN_MODERN_READ32(0x600a0448u)&3u)&&!(FUN_MODERN_READ32(0x600a7030u)&0x20000000u)?0:-4;
}
/* Normal2.4GHz branch of phy_pbus_set_rxgain: expose bounded named fields,
 * rather than treating a measured gain-table word as a calibration image. */
static inline int fun_modern_c5_manual_rx_gain(unsigned rf,unsigned bb,unsigned vga,unsigned budget)
{
    if(rf>63u||bb>127u||vga>7u||!budget)return FUN_MODERN_INVALID;
    const unsigned units[3]={4,0,1},paths[3]={1,2,2},values[3]={64u|rf,bb,208u|vga};
    for(unsigned n=0;n<3;n++){
        int r=fun_modern_c5_pbus_force(units[n],paths[n],values[n],budget);if(r)return r;
        uint16_t actual=0;r=fun_modern_c5_pbus_read(units[n],paths[n],&actual);
        if(r)return r;
        if(actual!=values[n])return -4;
    }
    return 0;
}

static inline int fun_modern_c5_bb_start(fun_modern_c5_bb_state *state,unsigned gain,unsigned budget)
{
    if(!state || state->active || !gain || gain>127u)return FUN_MODERN_INVALID;
    for(unsigned n=0;n<4;++n)state->saved[n]=FUN_MODERN_READ32(fun_modern_c5_bb_registers[n]);
    fun_modern_c5_update(0x600a9c0cu,0xfff0f000u,0x44404000u);
    fun_modern_c5_update(0x600a9c08u,0,0x1du);
    fun_modern_c5_update(0x600a9c14u,0,0x18fdffu);
    fun_modern_c5_update(0x600a9c10u,0x7500u,0);
    for(unsigned n=4;n<sizeof(state->saved)/sizeof(state->saved[0]);++n)
        state->saved[n]=FUN_MODERN_READ32(fun_modern_c5_bb_registers[n]);
    for(unsigned n=0;n<sizeof(state->pbus)/sizeof(state->pbus[0]);++n)
        fun_modern_c5_pbus_read(fun_modern_c5_bb_power_pairs[n][0],fun_modern_c5_bb_power_pairs[n][1],&state->pbus[n]);
    state->active=1;state->verified=0;
    fun_modern_c5_fe_init_2g();fun_modern_c5_bb_init_2g(gain);fun_modern_c5_bb_agc_update();
    /* Hold explicit PBUS force mode for this receiver bring-up stage. No TX
     * power fields or PA controls are enabled. DCO=256 is the library's
     * neutral starting point; RX DC/IQ calibration remains a later stage. */
    fun_modern_c5_update(0x600a088cu,0x4000000u,0);
    fun_modern_c5_update(0x600a0884u,0,1u);
    static const uint16_t values[]={8,0,0,0,0,0,0,0,0x47,0x3f,0,0,0xf0,0x7f,0,0xd0,256,256,256,256};
    for(unsigned n=0;n<sizeof(values)/sizeof(values[0]);++n) {
        unsigned unit=fun_modern_c5_bb_power_pairs[n][0],path=fun_modern_c5_bb_power_pairs[n][1];
        int result=fun_modern_c5_pbus_force(unit,path,values[n],budget);
        if(result)return result;
        uint16_t actual;
        fun_modern_c5_pbus_read(unit,path,&actual);
        if(actual!=values[n]) {
            state->failed_unit=(uint8_t)unit;state->failed_path=(uint8_t)path;
            state->expected=values[n];state->actual=actual;return -4;
        }
        ++state->verified;
    }
    return 0;
}
static inline int fun_modern_c5_bb_restore(fun_modern_c5_bb_state *state,unsigned budget)
{
    if(!state || !state->active)return FUN_MODERN_INVALID;
    int first_err=0;
    /* Re-enter PBUS force mode in case the caller already switched to work mode. */
    fun_modern_c5_update(0x600a088cu,0x4000000u,0);
    fun_modern_c5_update(0x600a0884u,0,1u);
    for(unsigned n=sizeof(state->pbus)/sizeof(state->pbus[0]);n;--n) {
        int result=fun_modern_c5_pbus_force(fun_modern_c5_bb_power_pairs[n-1][0],
            fun_modern_c5_bb_power_pairs[n-1][1],state->pbus[n-1],budget);
        if(result && !first_err)first_err=result;
    }
    for(unsigned n=sizeof(state->saved)/sizeof(state->saved[0]);n;--n) {
        uintptr_t address=fun_modern_c5_bb_registers[n-1];
        /* PBUS request/BB FSM trigger bits must not be replayed on restore. */
        uint32_t value=state->saved[n-1];
        if(address==0x600a0884u || address==0x600a7c28u)value&=~2u;
        if(address==0x600a0450u)value&=~3u;
        FUN_MODERN_WRITE32(address,value);
    }
    state->active=0;return first_err;
}
#endif

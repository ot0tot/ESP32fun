/*
 * SPDX-FileCopyrightText: 2023-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/* Source C5 BBPLL clock prerequisite from SDK6.0.2 named C helpers. No CPU
 * clock mux/divider changes, runtime, ROM radio controller or archive calls.
 * PMU immediate registers are write-one COMMANDS, never saved/replayed.
 * Source inputs/provenance: docs/radio-sources.json. Complete license:
 * ../../../licenses/Apache-2.0.txt. Hardware calibration-done is observable;
 * it does not independently measure480MHz or prove packet reception. */
#ifndef FUN_MODERN_C5_BBPLL_CLOCK_H
#define FUN_MODERN_C5_BBPLL_CLOCK_H
#include "c5_eco2.h"
typedef struct {
    uint32_t pmu_before,pmu_after,control_before,control_after,cpu_root,i2c_clock_before;
    uint8_t saved[5],expected[5],active,changed,matching,lock_observable,i2c_clock_owned;
    unsigned polls,failed_reg;
} fun_modern_c5_bbpll_clock_state;
static const uint8_t fun_modern_c5_bbpll_regs[5]={2,3,5,6,9};
static inline int fun_modern_c5_bbpll_clock_start(fun_modern_phy_bus *bus,
    fun_modern_c5_bbpll_clock_state *s,unsigned budget)
{
    if(!bus||!s||s->active||!budget||bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_CRATE_030])return FUN_MODERN_INVALID;
    int r=fun_modern_phy_recover_idle(bus,budget);if(r)return r;
    s->pmu_before=FUN_MODERN_READ32(0x600b0198u);s->cpu_root=FUN_MODERN_READ32(0x60096110u);
    s->control_before=FUN_MODERN_READ32(0x600af818u);s->i2c_clock_before=FUN_MODERN_READ32(0x600a9c04u);
    s->active=1;s->changed=s->matching=s->i2c_clock_owned=0;s->polls=0;
    /* Native clk_ll_bbpll_enable. Power first, then open global digital gate.
     * Explicit commands cannot replay unrelated write-one PMU bits. */
    FUN_MODERN_WRITE32(0x600b00ccu,0x70000000u);
    FUN_MODERN_WRITE32(0x600b00ccu,0x02000000u);
    for(unsigned n=0;n<budget;n++){
        s->pmu_after=FUN_MODERN_READ32(0x600b0198u);
        if((s->pmu_after&0x72000000u)==0x72000000u)break;
        FUN_MODERN_DELAY_US(1);
    }
    if((s->pmu_after&0x72000000u)!=0x72000000u)return -4;
    for(unsigned n=0;n<5;n++){r=fun_modern_phy_read(bus,0x66,fun_modern_c5_bbpll_regs[n],&s->saved[n],budget);if(r)return r;}
    s->expected[0]=0x51;s->expected[1]=10;s->expected[2]=(s->saved[2]&0x88u)|0x11u;
    s->expected[3]=(s->saved[3]&15u)|0x70u;s->expected[4]=(s->saved[4]&0xfcu)|3u;
    s->matching=1;for(unsigned n=0;n<5;n++)if(s->saved[n]!=s->expected[n])s->matching=0;
    if(!s->matching||!(s->control_before&0x01000000u)){
        /* Refuse to disturb a CPU already running from this PLL. Full source
         * reconfiguration is safe only from XTAL/RC; never assume ROM state. */
        if(((s->cpu_root>>16)&3u)>=2u)return -5;
        s->changed=1;fun_modern_c5_update(0x600af818u,4u,0);fun_modern_c5_update(0x600af818u,0,8u);
        for(unsigned n=0;n<5;n++){
            s->failed_reg=fun_modern_c5_bbpll_regs[n];
            r=fun_modern_phy_write(bus,0x66,fun_modern_c5_bbpll_regs[n],s->expected[n],budget);if(r)return r;
            uint8_t actual=0;r=fun_modern_phy_read(bus,0x66,fun_modern_c5_bbpll_regs[n],&actual,budget);if(r)return r;
            if(actual!=s->expected[n])return -4;
        }
        while(s->polls<budget){++s->polls;if(FUN_MODERN_READ32(0x600af818u)&0x01000000u)break;FUN_MODERN_DELAY_US(1);}
        if(!(FUN_MODERN_READ32(0x600af818u)&0x01000000u))return FUN_MODERN_TIMEOUT;
        FUN_MODERN_DELAY_US(10);
        fun_modern_c5_update(0x600af818u,8u,0);fun_modern_c5_update(0x600af818u,0,4u);
    }
    s->control_after=FUN_MODERN_READ32(0x600af818u);
    r=fun_modern_phy_read(bus,0x66,8,&s->lock_observable,budget);if(r)return r;
    /* SDK regi2c_ctrl_ll_master_configure_clock: select160MHz only after
     * the supplying PLL is ready and the source master transaction is idle.
     * Own the selector before writing so a failed readback can roll back. */
    s->i2c_clock_owned=1;fun_modern_c5_update(0x600a9c04u,0,0x1000u);
    if(!(FUN_MODERN_READ32(0x600a9c04u)&0x1000u))return -4;
    return 0;
}
static inline int fun_modern_c5_bbpll_clock_restore(fun_modern_phy_bus *bus,
    fun_modern_c5_bbpll_clock_state *s,unsigned budget)
{
    if(!bus||!s||!s->active||!budget)return FUN_MODERN_INVALID;
    int r=fun_modern_phy_recover_idle(bus,budget);if(r)return r;
    /* Return the master to its previous source before changing PLL settings.
     * The caller has already stopped all dependent PHY/PBUS transactions. */
    if(s->i2c_clock_owned){
        fun_modern_c5_update(0x600a9c04u,0x1000u,s->i2c_clock_before&0x1000u);
        if((FUN_MODERN_READ32(0x600a9c04u)^s->i2c_clock_before)&0x1000u)return -4;
        s->i2c_clock_owned=0;
    }
    if(s->changed){
        /* CPU source was never changed; original USB-enable bit is preserved. */
        for(unsigned n=5;n;n--){
            r=fun_modern_phy_write(bus,0x66,fun_modern_c5_bbpll_regs[n-1],s->saved[n-1],budget);if(r)return r;
            uint8_t actual=0;r=fun_modern_phy_read(bus,0x66,fun_modern_c5_bbpll_regs[n-1],&actual,budget);if(r)return r;
            if(actual!=s->saved[n-1])return -4;
        }
        /* Preserve live read-only CAL_DONE and unrelated analog controls. */
        fun_modern_c5_update(0x600af818u,12u,s->control_before&12u);
    }
    const unsigned statebits[4]={25,28,29,30},highbits[4]={25,28,29,30},lowbits[4]={0,3,4,5};
    for(unsigned n=0;n<4;n++)FUN_MODERN_WRITE32(0x600b00ccu,1u<<((s->pmu_before&(1u<<statebits[n]))?highbits[n]:lowbits[n]));
    unsigned n=0;
    while(n<budget&&(FUN_MODERN_READ32(0x600b0198u)&0x72000000u)!=(s->pmu_before&0x72000000u)){++n;FUN_MODERN_DELAY_US(1);}
    if(n==budget)return -4;
    s->active=0;return 0;
}
#endif

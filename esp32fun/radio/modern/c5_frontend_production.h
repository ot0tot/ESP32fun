/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Explicit production-RAM-map control, separate from old-ROM-map tests.
 * Source inputs: pinned libphy.a SHA256
 * dbf33c418c8d408d4005c849d12a1432deea82e2e5e57de3c8ddf914d104fffb,
 * phy_pbus.o52a6e0f50d7b7aa3bcc3c321f91acceb11c275f30219ea366e9677b324f061c5,
 * phy_reg.o8c759a24f4b471220174b0920eec21ace8e27e3cac2654794a2f51b26b7968c9.
 * Full license: ../../../licenses/Apache-2.0.txt. No archive, opaque PHY
 * context, ROM controller or captured instruction replay is linked/called.
 * These register behaviors still require physical qualification. */
#ifndef FUN_MODERN_C5_FRONTEND_PRODUCTION_H
#define FUN_MODERN_C5_FRONTEND_PRODUCTION_H
#include "c5_baseband.h"
#include "c5_fe_dac_clock.h"
#include "c5_fe_bb_clock.h"
#include "c5_mac_bb_clock.h"
#include "c5_wifi_mac_clock.h"
#include "c5_frequency_reset.h"
#include "c5_modem_clock_map.h"
#include "c5_pmu_active_clock.h"
#include "c5_lp_wifi_clock.h"
#ifndef FUN_MODERN_C5_PRODUCTION_PREPARE_PBUS
#define FUN_MODERN_C5_PRODUCTION_PREPARE_PBUS(budget) 0
#endif
#ifndef FUN_MODERN_C5_PRODUCTION_PHASE
#define FUN_MODERN_C5_PRODUCTION_PHASE(phase) ((void)0)
#endif
#ifndef FUN_MODERN_C5_PRODUCTION_DEFER_BB
#define FUN_MODERN_C5_PRODUCTION_DEFER_BB 0
#endif
#ifndef FUN_MODERN_C5_PRODUCTION_COEX_CLOCK
#define FUN_MODERN_C5_PRODUCTION_COEX_CLOCK 0
#endif
#ifndef FUN_MODERN_C5_PRODUCTION_FORCE_REPORT
#define FUN_MODERN_C5_PRODUCTION_FORCE_REPORT(unit,path,state,result) ((void)0)
#endif
typedef struct {
    uint32_t saved[sizeof(fun_modern_c5_bb_registers)/sizeof(fun_modern_c5_bb_registers[0])];
    uint32_t request,status,mirror_before,mirror_after,setup_clock,setup_request,setup_mode,setup_failed,setup_dac_clock,setup_dac_reset,setup_bb_control,frequency_saved,setup_frequency,setup_clock_map,pmu_saved,setup_pmu_code,lp_saved[3],setup_lp[3];
    uint32_t fe_clock_saved[3],setup_fe_clock[3];
    uint16_t dco_before,expected,actual;uint8_t active,dco_dirty,stage,fe_clock_active,frequency_active,pmu_active,lp_active;
} fun_modern_c5_production_fe_state;
static inline int fun_modern_c5_production_pbus_idle(unsigned budget)
{while(budget--)if(!(FUN_MODERN_READ32(0x600a0890u)&0x80000000u))return 0;return FUN_MODERN_TIMEOUT;}
static inline int fun_modern_c5_production_pbus_force_checked(unsigned unit,unsigned path,unsigned value,
    unsigned budget,fun_modern_c5_production_fe_state *state)
{
    if(!state||!state->active||!budget||unit>10u||path<1u||path>2u||value>511u)return FUN_MODERN_INVALID;
    int result=fun_modern_c5_production_pbus_idle(budget);if(result)return result;
    uint16_t before;fun_modern_c5_pbus_read(unit,path,&before);state->mirror_before=before;state->expected=(uint16_t)value;
    if(unit==2u&&path==1u&&value==256u)FUN_MODERN_C5_PRODUCTION_PHASE(72);
    uint32_t command=(FUN_MODERN_READ32(0x600a0884u)&0xfffe0001u)|((value<<6)|(unit<<2)|(path<<15));
    FUN_MODERN_WRITE32(0x600a0884u,command|2u);FUN_MODERN_DELAY_US(5);state->request=FUN_MODERN_READ32(0x600a0884u);
    result=fun_modern_c5_production_pbus_idle(budget);state->status=FUN_MODERN_READ32(0x600a0890u);if(result)return result;
    fun_modern_c5_update(0x600a0884u,2u,0);fun_modern_c5_pbus_read(unit,path,&state->actual);state->mirror_after=state->actual;
    if(unit==2u&&path==1u&&value==256u)FUN_MODERN_C5_PRODUCTION_PHASE(73);
    result=state->actual==value?0:-4;FUN_MODERN_C5_PRODUCTION_FORCE_REPORT(unit,path,state,result);return result;
}
static inline int fun_modern_c5_production_fe_start_profile(fun_modern_c5_production_fe_state *state,unsigned budget,int dac_clock,int fe_clock,int bb_clock,int wifi_clock,int freq_reset,int clock_map,int active_clock,int lp_clock)
{
    if(!state||state->active||!budget)return FUN_MODERN_INVALID;
    int result=fun_modern_c5_production_pbus_idle(budget);if(result)return result;
    for(unsigned n=0;n<4;++n)state->saved[n]=FUN_MODERN_READ32(fun_modern_c5_bb_registers[n]);
    fun_modern_c5_update(0x600a9c0cu,0xfff0f000u,0x44404000u);fun_modern_c5_update(0x600a9c08u,0,0x1du);
    fun_modern_c5_update(0x600a9c14u,0,0x18fdffu);fun_modern_c5_update(0x600a9c10u,0x7500u,0);
    for(unsigned n=4;n<sizeof(state->saved)/sizeof(state->saved[0]);++n)state->saved[n]=FUN_MODERN_READ32(fun_modern_c5_bb_registers[n]);
    state->active=1;state->dco_dirty=0;state->stage=1;
    if(clock_map)fun_modern_c5_modem_clock_map_enable();
    state->lp_active=(uint8_t)!!lp_clock;
    if(lp_clock){state->lp_saved[0]=FUN_MODERN_READ32(0x600af020u);state->lp_saved[1]=FUN_MODERN_READ32(0x600af00cu);state->lp_saved[2]=FUN_MODERN_READ32(0x600af018u);fun_modern_c5_lp_wifi_clock_enable();}
    if(lp_clock&&FUN_MODERN_C5_PRODUCTION_COEX_CLOCK)fun_modern_c5_coex_clock_enable();
    state->pmu_active=(uint8_t)!!active_clock;
    if(active_clock){state->pmu_saved=FUN_MODERN_READ32(0x600b000cu);fun_modern_c5_pmu_active_clock_enable();}
    if(dac_clock)fun_modern_c5_fe_dac_clock_enable();
    if(wifi_clock)fun_modern_c5_wifi_mac_clock_enable();
    state->frequency_active=(uint8_t)!!freq_reset;
    if(freq_reset){state->frequency_saved=FUN_MODERN_READ32(0x600a001cu);fun_modern_c5_frequency_module_release();}
    state->fe_clock_active=(uint8_t)!!fe_clock;
    if(fe_clock){
        state->fe_clock_saved[0]=FUN_MODERN_READ32(0x600a0400u);
        state->fe_clock_saved[1]=FUN_MODERN_READ32(0x600a0800u);
        state->fe_clock_saved[2]=FUN_MODERN_READ32(0x600a7c80u);
        fun_modern_c5_fe_bb_clock_open();
    }
    fun_modern_c5_fe_init_2g();
    /* Native phy_rf_init first initializes frequency/PBUS and calibrates VCO;
     * phy_bb_init follows it. Keep BB/AGC diagnostic overrides out of that
     * first-force interval. Legacy profiles retain their original order. */
    if(!FUN_MODERN_C5_PRODUCTION_DEFER_BB)fun_modern_c5_bb_init_2g(50);
    if(bb_clock)fun_modern_c5_mac_bb_clock_enable(1);
    result=FUN_MODERN_C5_PRODUCTION_PREPARE_PBUS(budget);if(result)return result;
    state->stage=2;FUN_MODERN_C5_PRODUCTION_PHASE(70);
    fun_modern_c5_update(0x600a088cu,0x04000000u,0);fun_modern_c5_update(0x600a0884u,0,1u);
    FUN_MODERN_C5_PRODUCTION_PHASE(71);
    fun_modern_c5_pbus_read(2,1,&state->dco_before);
    state->setup_clock=FUN_MODERN_READ32(0x600a9c08u);state->setup_request=FUN_MODERN_READ32(0x600a0884u);state->setup_mode=FUN_MODERN_READ32(0x600a088cu);
    state->setup_failed=(!(state->setup_request&1u)?2u:0u)|((state->setup_mode&0x04000000u)?4u:0u);
    state->setup_dac_clock=FUN_MODERN_READ32(0x600a9c14u);
    state->setup_dac_reset=FUN_MODERN_READ32(0x600a9c10u);
    if(dac_clock)state->setup_failed|=(!(state->setup_dac_clock&(1u<<21))?8u:0u)|((state->setup_dac_reset&(1u<<11))?16u:0u);
    state->setup_fe_clock[0]=FUN_MODERN_READ32(0x600a0400u);
    state->setup_fe_clock[1]=FUN_MODERN_READ32(0x600a0800u);
    state->setup_fe_clock[2]=FUN_MODERN_READ32(0x600a7c80u);
    if(fe_clock)state->setup_failed|=((state->setup_fe_clock[0]&0x1e7u)!=0x1e7u?32u:0u)|
        ((state->setup_fe_clock[1]&3u)!=3u?64u:0u)|((state->setup_fe_clock[2]&0x07ffffffu)!=0x07ffffffu?128u:0u);
    state->setup_bb_control=FUN_MODERN_READ32(0x600a9c18u);
    if(bb_clock&&((state->setup_bb_control&0x10000002u)!=0x10000002u))state->setup_failed|=256u;
    if(wifi_clock&&!(state->setup_dac_clock&(1u<<9)))state->setup_failed|=512u;
    state->setup_frequency=FUN_MODERN_READ32(0x600a001cu);
    if(freq_reset&&!(state->setup_frequency&0x40000000u))state->setup_failed|=1024u;
    state->setup_clock_map=FUN_MODERN_READ32(0x600a9c0cu);
    if(clock_map&&((state->setup_clock_map&0xf0f0f000u)!=0x60606000u))state->setup_failed|=2048u;
    state->setup_pmu_code=FUN_MODERN_READ32(0x600b000cu);
    if(active_clock&&(state->setup_pmu_code>>30)!=2u)state->setup_failed|=4096u;
    state->setup_lp[0]=FUN_MODERN_READ32(0x600af020u);state->setup_lp[1]=FUN_MODERN_READ32(0x600af00cu);state->setup_lp[2]=FUN_MODERN_READ32(0x600af018u);
    if(lp_clock&&((state->setup_lp[0]&0xf0000u)!=0x60000u||(state->setup_lp[1]&0xffffu)!=1u||!(state->setup_lp[2]&1u)))state->setup_failed|=8192u;
    /* Do not assume every bit of the old ROM0400 write constant is latched:
     * this production profile checks its actual writable mode controls. */
    return state->setup_failed?-4:0;
}
/* Keep the previously measured clock profile explicitly available. */
static inline int fun_modern_c5_production_fe_start(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,0,0,0,0,0,0,0,0);}
static inline int fun_modern_c5_production_fe_start_dac(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,0,0,0,0,0,0,0);}
static inline int fun_modern_c5_production_fe_start_local_clock(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,0,0,0,0,0,0);}
static inline int fun_modern_c5_production_fe_start_bb_clock(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,1,0,0,0,0,0);}
static inline int fun_modern_c5_production_fe_start_wifi_clock(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,1,1,0,0,0,0);}
static inline int fun_modern_c5_production_fe_start_frequency_reset(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,1,1,1,0,0,0);}
static inline int fun_modern_c5_production_fe_start_modem_map(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,1,1,1,1,0,0);}
static inline int fun_modern_c5_production_fe_start_active_clock(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,1,1,1,1,1,0);}
static inline int fun_modern_c5_production_fe_start_lp_clock(fun_modern_c5_production_fe_state *state,unsigned budget)
{return fun_modern_c5_production_fe_start_profile(state,budget,1,1,1,1,1,1,1,1);}
static inline int fun_modern_c5_production_fe_dco_probe(fun_modern_c5_production_fe_state *state,unsigned budget)
{
    if(!state||!state->active||!budget)return FUN_MODERN_INVALID;
    state->dco_dirty=1;state->stage=5;int result=fun_modern_c5_production_pbus_force_checked(2,1,256,budget,state);if(result)return result;
    state->stage=6;result=fun_modern_c5_production_pbus_force_checked(2,1,257,budget,state);if(result)return result;
    state->stage=7;result=fun_modern_c5_production_pbus_force_checked(2,1,state->dco_before,budget,state);if(!result)state->dco_dirty=0;return result;
}
static inline int fun_modern_c5_production_fe_stop(fun_modern_c5_production_fe_state *state,unsigned budget)
{
    if(!state||!state->active||!budget)return FUN_MODERN_INVALID;
    int result=fun_modern_c5_production_pbus_idle(budget);if(result)return result;
    if(state->dco_dirty){result=fun_modern_c5_production_pbus_force_checked(2,1,state->dco_before,budget,state);if(result)return result;state->dco_dirty=0;}
    if(state->frequency_active){FUN_MODERN_WRITE32(0x600a001cu,state->frequency_saved);state->frequency_active=0;}
    if(state->fe_clock_active){
        FUN_MODERN_WRITE32(0x600a7c80u,state->fe_clock_saved[2]);
        FUN_MODERN_WRITE32(0x600a0800u,state->fe_clock_saved[1]);
        FUN_MODERN_WRITE32(0x600a0400u,state->fe_clock_saved[0]);state->fe_clock_active=0;
    }
    for(unsigned n=sizeof(state->saved)/sizeof(state->saved[0]);n;--n){uintptr_t address=fun_modern_c5_bb_registers[n-1];uint32_t value=state->saved[n-1];if(address==0x600a0884u||address==0x600a7c28u)value&=~2u;FUN_MODERN_WRITE32(address,value);}
    if(state->lp_active){FUN_MODERN_WRITE32(0x600af018u,state->lp_saved[2]);FUN_MODERN_WRITE32(0x600af00cu,state->lp_saved[1]);FUN_MODERN_WRITE32(0x600af020u,state->lp_saved[0]);state->lp_active=0;}
    if(state->pmu_active){FUN_MODERN_WRITE32(0x600b000cu,state->pmu_saved);fun_modern_c5_pmu_clock_update();state->pmu_active=0;}
    state->active=0;return 0;
}
#endif

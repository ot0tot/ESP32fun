/* SPDX-License-Identifier: Apache-2.0 */
/* C3 behavioral reconstruction of rf_init, bias_dreg_i2c_set, i2c_bbpll_set,
 * phy_get_i2c_data, rom1_phy_i2c_init1, rc_cal and phy_i2c_init2 from licensed
 * libphy.a. Source/object/license inputs are recorded in docs/radio-sources.json.
 * No source opening headers are embedded in those reference ELF objects.
 * Uses the reviewed portable synthesizer helper with C3-owned bus routing.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * This is RF analog/synth startup; baseband, gain and MAC remain separate.
 */
#ifndef FUN_LEGACY_C3_RF_START_H
#define FUN_LEGACY_C3_RF_START_H
#ifdef ESP32FUN_ESP32C3
#include "analog.h"
#include "calibration.h"
#include "power.h"

static inline int legacy_c3_pll_read(unsigned block,unsigned reg,uint8_t *out,unsigned budget)
{ return legacy_c3_transfer(LEGACY_ROUTE_PHY,block,reg,out,0,budget); }
static inline int legacy_c3_pll_write(unsigned block,unsigned reg,uint8_t value,unsigned budget)
{ return legacy_c3_transfer(LEGACY_ROUTE_PHY,block,reg,&value,1,budget); }
static inline int legacy_c3_pll_update(unsigned block,unsigned reg,unsigned msb,unsigned lsb,
                                      unsigned value,unsigned budget)
{
    if(lsb>msb || msb>7 || value>=(1u<<(msb-lsb+1u))) return -2;
    uint8_t byte=0;
    int error=legacy_c3_pll_read(block,reg,&byte,budget);
    if(error) return error;
    unsigned mask=((1u<<(msb-lsb+1u))-1u)<<lsb;
    return legacy_c3_pll_write(block,reg,(uint8_t)((byte&~mask)|(value<<lsb)),budget);
}
#define FXPLL_EXTERNAL_BUS 1
#define FXPLL_READ(b,r,o,n) legacy_c3_pll_read(b,r,o,n)
#define FXPLL_WRITE(b,r,v,n) legacy_c3_pll_write(b,r,v,n)
#define FXPLL_UPDATE(b,r,m,l,v,n) legacy_c3_pll_update(b,r,m,l,v,n)
#define FXPLL_DELAY_US(us) Delay_Us(us)
#include "../xtensa/rfpll.h"

static inline int legacy_c3_analog_defaults(unsigned budget)
{
    static const uint8_t registers[10]={1,2,3,4,5,6,7,8,10,11};
    static const uint8_t values[10]={27,119,8,164,10,8,95,10,116,5};
    static const uint8_t blocks1[10]={0x62,0x62,0x62,0x62,0x62,0x62,0x63,0x64,0x64,0x67};
    static const uint8_t registers1[10]={3,8,10,9,4,0,1,8,4,2};
    static const uint8_t values1[10]={127,0,240,2,63,168,243,145,65,38};
    for(unsigned i=0;i<10;++i) {
        int error=legacy_c3_pll_write(0x6b,registers[i],values[i],budget);
        if(error)return error;
        error=legacy_c3_pll_write(blocks1[i],registers1[i],values1[i],budget);
        if(error)return error;
    }
    uint8_t sar=0;
    int error=legacy_c3_pll_read(0x69,4,&sar,budget);
    if(error)return error;
    if(!(sar&15u)) {
        error=legacy_c3_pll_update(0x69,4,3,0,1400u>>8,budget);
        if(error)return error;
        error=legacy_c3_pll_write(0x69,3,(uint8_t)1400u,budget);
    }
    return error;
}

static inline int legacy_c3_filter_init(const uint8_t coeff[8],unsigned budget)
{
    if(!coeff)return -2;
    for(unsigned i=0;i<8;++i)if(coeff[i]<2u || coeff[i]>63u)return -2;
    static const uint8_t defaults_reg[12]={36,40,37,41,44,48,45,49,52,53,54,55};
    static const uint8_t defaults_val[12]={0x48,0x48,8,8,0x88,0x88,0x88,0x88,0x11,0x11,0,0x55};
    for(unsigned i=0;i<12;++i) {
        int error=legacy_c3_pll_write(0x67,defaults_reg[i],defaults_val[i],budget);
        if(error)return error;
    }
    static const uint8_t starts[8]={4,12,6,14,20,28,22,30};
    static const uint8_t indices[8]={0,1,2,3,4,6,5,7};
    for(unsigned i=0;i<8;++i) {
        unsigned index=indices[i];unsigned a=coeff[index],b=a;
        if(index==5u)a=b=(unsigned)coeff[5]+4u;
        if(index==6u)b=(unsigned)coeff[6]+10u>60u ? 60u : (unsigned)coeff[6]+10u;
        if(index==7u)b=(unsigned)coeff[7]+3u>60u ? 60u : (unsigned)coeff[7]+3u;
        int error=legacy_c3_pll_write(0x67,starts[i],(uint8_t)a,budget);
        if(error)return error;
        error=legacy_c3_pll_write(0x67,starts[i]+1u,(uint8_t)b,budget);
        if(error)return error;
    }
    int error=legacy_c3_pll_write(0x67,56,255,budget);
    if(error)return error;
    error=legacy_c3_pll_update(0x67,2,3,2,1,budget);
    if(error)return error;
    if((error=legacy_c3_pll_write(0x62,0,0xa8,budget)) ||
       (error=legacy_c3_pll_write(0x62,11,0x68,budget))) return error;
    return legacy_c3_pll_write(0x62,2,0x88,budget);
}

typedef struct {
    unsigned stage,rc_code,usb_enabled;
    fun_radio_rfpll_result pll;
} legacy_c3_rf_result;
#ifndef LEGACY_RF_STAGE
#define LEGACY_RF_STAGE(n) ((void)(n))
#endif

static inline int legacy_c3_rf_start(unsigned mhz,legacy_c3_rf_result *out)
{
    if(!out || mhz<2400 || mhz>2500)return -2;
    typedef uintptr_t (*getter)(void);
    /* Silicon-revision gate: these 8 immutable ROM PHY helpers are verified
     * only against ESP32-C3 v0.4 (table 0x3fcdf300). Other revisions return -4
     * rather than jumping into mismatched ROM entries. */
    uintptr_t address=((getter)(uintptr_t)0x400018fcu)();
    if(address!=0x3fcdf300u)return -4;
    const uint32_t *rom=(const uint32_t *)address;
    if(rom[43]!=0x4003c1a6u || rom[45]!=0x4003c272u || rom[127]!=0x400397a6u ||
       rom[117]!=0x4003945cu || rom[124]!=0x4003969au || rom[122]!=0x4003959cu ||
       rom[120]!=0x400394f2u || rom[118]!=0x4003946cu)return -4;
    legacy_c3_rf_result result={0};int error;unsigned budget=10000;
#define LEGACY_STEP(n,expr) do { result.stage=(n);*out=result;LEGACY_RF_STAGE(n); \
    error=(expr);*out=result;if(error){fun_c3_radio_power_off();return error;} } while(0)
    fun_c3_radio_power_off();Delay_Us(10);
    LEGACY_STEP(1,fun_c3_radio_power_on()?0:-5);
    fun_c3_radio_update(0x6000e0c4u,1u<<25,1u<<25);Delay_Us(2);
    for(unsigned i=0;i<2;++i) {
        unsigned remaining=budget;
        if(LEGACY_READ(LEGACY_ANALOG_BASE+4u*i)&LEGACY_ANALOG_BUSY)
            LEGACY_WRITE(LEGACY_ANALOG_BASE+4u*i,0x04000000u);
        LEGACY_STEP(2,legacy_c3_wait(LEGACY_ANALOG_BASE+4u*i,&remaining));
    }
    LEGACY_STEP(3,legacy_c3_pll_write(0x6a,0,0xcc,budget));
    LEGACY_STEP(3,legacy_c3_pll_write(0x6a,1,0x7c,budget));
    result.stage=4;*out=result;LEGACY_RF_STAGE(4);
    ((void(*)(void))(uintptr_t)rom[127])();
    LEGACY_STEP(5,legacy_c3_pll_update(0x66,9,3,2,3,budget));
    LEGACY_STEP(5,legacy_c3_pll_update(0x66,9,5,4,2,budget));
    LEGACY_STEP(5,legacy_c3_pll_update(0x66,10,1,0,1,budget));
    LEGACY_STEP(5,legacy_c3_pll_update(0x66,4,3,2,3,budget));
    uint8_t reg4=0,reg5=0;
    LEGACY_STEP(5,legacy_c3_pll_read(0x66,4,&reg4,budget));
    LEGACY_STEP(5,legacy_c3_pll_read(0x66,5,&reg5,budget));
    /* This C3 has native USB: preserve BBPLL_EN_USB bit7 rather than applying
     * UART-only archive defaults that disable the debug transport. */
    if(!(reg5&128u)){fun_c3_radio_power_off();return -6;}
    fun_c3_radio_update(0x6000e130u,1u<<17,0);
    fun_c3_radio_update(0x6000e130u,1u<<17,1u<<17);
    result.stage=6;*out=result;LEGACY_RF_STAGE(6);
    ((void(*)(void))(uintptr_t)rom[43])();
    result.stage=7;*out=result;LEGACY_RF_STAGE(7);
    ((void(*)(void))(uintptr_t)rom[45])();
    fun_c3_radio_update(0x600c0014u,1u<<10,1u<<10);
    fun_c3_radio_update(0x600c001cu,1u<<10,0);
    fun_c3_radio_update(0x6004005cu,1u<<15,1u<<15);
    fun_c3_radio_update(0x60040058u,1u<<22,1u<<22);
    fun_c3_radio_update(0x6000e058u,255u,64u);
    fun_c3_radio_update(0x6000e060u,0xff00u,0x3800u);
    fun_c3_radio_update(0x60006000u,1u<<26,1u<<26);
    fun_c3_radio_update(0x60006000u,1u<<27,1u<<27);
    fun_c3_radio_update(0x6000e048u,0x1fff0u,0x1fe00u);
    LEGACY_STEP(8,legacy_c3_pll_write(0x66,4,reg4,budget));
    LEGACY_STEP(8,legacy_c3_pll_write(0x66,5,reg5,budget));
    fun_c3_radio_update(0x600060fcu,0xffff0000u,0x1e1e0000u);
    fun_c3_radio_update(0x600060fcu,0xff00u,0xc800u);
    fun_c3_radio_update(0x60006110u,0x300u,0);
    result.stage=9;*out=result;LEGACY_RF_STAGE(9);
    ((void(*)(void))(uintptr_t)rom[117])();
    const uint16_t dco[4]={256,256,256,256};
    ((void(*)(const uint16_t *))(uintptr_t)rom[124])(dco);
    ((void(*)(void))(uintptr_t)rom[122])();
    ((void(*)(void))(uintptr_t)rom[120])();
    ((void(*)(void))(uintptr_t)rom[118])();
    LEGACY_STEP(10,legacy_c3_analog_defaults(budget));
    uint8_t rc=0,coeff[8];
    LEGACY_STEP(11,legacy_c3_rc_measure(0,Delay_Us,&rc));result.rc_code=rc;
    LEGACY_STEP(12,legacy_c3_rc_coefficients(rc,0,coeff));
    LEGACY_STEP(13,legacy_c3_filter_init(coeff,budget));
    LEGACY_STEP(14,fun_radio_rfpll_write_cap(200,budget));
    LEGACY_STEP(15,legacy_c3_pll_update(0x62,2,7,7,0,budget));
    LEGACY_STEP(16,fun_radio_rfpll_program(mhz,40,0,budget,100,&result.pll));
    uint8_t usb=0;
    LEGACY_STEP(17,legacy_c3_pll_read(0x66,5,&usb,budget));
    result.usb_enabled=(usb>>7)&1u;
    result.stage=18;*out=result;LEGACY_RF_STAGE(18);
#undef LEGACY_STEP
    if(!result.usb_enabled){fun_c3_radio_power_off();return -6;}
    return 0;
}
#endif
#endif

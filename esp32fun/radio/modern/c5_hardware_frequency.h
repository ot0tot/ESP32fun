/* SPDX-License-Identifier: Apache-2.0 */
/* Original Espressif PHY library notice:
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 *
 * These binary libraries are provided under the same license as the parent
 * esp-idf project - the Apache License 2.0 as provided in the file LICENSE.
 * (The license text refers to this as "Object" form.)
 *
 * Source adaptation of production phy_chan_freq_hw_init and its18-command
 * packers. All data are source-derived from nominal2.4GHz formulas and this
 * execution's live register/calibration state. No board-calibration image,
 * vendor archive, opaque context, or whole ROM PHY/controller is used.
 * See docs/radio-sources.json; complete license: licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C5_HARDWARE_FREQUENCY_H
#define FUN_MODERN_C5_HARDWARE_FREQUENCY_H
#include "c5_rfpll.h"
typedef struct {
    uint32_t saved[9],selectors[4],control,words,records,commands;
    uint32_t sample_expected,sample[4];
    uint32_t restore_address,restore_expected,restore_actual;
    uint8_t active,failed_block,failed_reg;
} fun_modern_c5_hardware_frequency_state;
static const uintptr_t fun_modern_c5_frequency_regs[]={0x600a001cu,0x600a0020u,0x600a0024u,0x600a0028u,
    0x600a002cu,0x600a0030u,0x600a0034u,0x600a0038u,0x600a003cu};
/* Exactly the native7-bit index:83 is its reserved initialization coordinate,
 * while index37 corresponds to2437MHz. All83 normal2.4GHz records are explicit
 * formula-derived INITIAL values; only selected channel6 gets this run's live
 * VCO code. Other channels have not been physically calibrated/qualified. */
static inline uint32_t fun_modern_c5_frequency_record(unsigned index,unsigned part,
    uint8_t dcap_upper,unsigned live_index,uint8_t live_vco)
{
    unsigned mhz=2400u+index;uint32_t sdm=0;
    (void)fun_modern_c5_pll_word(mhz,48u,0,&sdm);
    if(part==0u)return sdm&0xffffffu;
    if(part==1u){unsigned cap=index==live_index?live_vco:(uint8_t)(127+((int)mhz-2400)/-3);
        unsigned dcap=mhz<=2439u?30u:16u;
        return cap|((uint32_t)(dcap_upper|dcap)<<8)|((mhz==2402u?128u:0u)<<16);}
    return 16u; /* native2.4GHz phy_freq_to_index=0 -> scalar table[0]=16 */
}
static inline void fun_modern_c5_frequency_write(fun_modern_c5_hardware_frequency_state *s,
    unsigned address,uint32_t value,unsigned lanes)
{
    fun_modern_c5_update(0x600a001cu,0x1ff80u,(address&1023u)<<7);
    FUN_MODERN_WRITE32(0x600a002cu,(lanes<<24)|value);
    fun_modern_c5_update(0x600a001cu,0,0x40000u);
    fun_modern_c5_update(0x600a001cu,0x40000u,0);++s->words;
}
static inline uint32_t fun_modern_c5_frequency_read(unsigned address,unsigned mode)
{
    fun_modern_c5_update(0x600a001cu,0x1ff80u,(address&1023u)<<7);
    fun_modern_c5_update(0x600a0030u,3u,mode&3u);
    fun_modern_c5_update(0x600a0020u,0,1u);fun_modern_c5_update(0x600a0020u,1u,0);
    return FUN_MODERN_READ32(0x600a0040u);
}
static inline int fun_modern_c5_hardware_frequency_start(fun_modern_phy_bus *bus,
    fun_modern_c5_hardware_frequency_state *s,const fun_modern_c5_rfpll_state *rf,unsigned mhz,unsigned budget)
{
    if(!bus||!s||s->active||!rf||!rf->active||!budget||mhz!=2437u||
       bus->layout!=&fun_modern_phy_layouts[FUN_MODERN_C5_CRATE_030])return FUN_MODERN_INVALID;
    if(FUN_MODERN_READ32(0x600a0890u)&0x80000000u)return FUN_MODERN_TIMEOUT;
    uint8_t p13=0,p0=0,bias=0,p17=0,p15=0,p18=0,dcap=0;int r;
#define C5_FREQ_READ(block,reg,target) do {s->failed_block=block;s->failed_reg=reg;     r=fun_modern_phy_read(bus,block,reg,&target,budget);if(r)return r;}while(0)
    C5_FREQ_READ(0x63,0x13,p13);C5_FREQ_READ(0x63,0,p0);C5_FREQ_READ(0x6a,0,bias);
    C5_FREQ_READ(0x63,0x17,p17);C5_FREQ_READ(0x63,0x0f,p15);C5_FREQ_READ(0x63,0x18,p18);
    C5_FREQ_READ(0x63,0x15,dcap);
#undef C5_FREQ_READ
    for(unsigned n=0;n<9;n++)s->saved[n]=FUN_MODERN_READ32(fun_modern_c5_frequency_regs[n]);
    s->active=1;s->words=s->records=s->commands=0;
    /* Exact phy_freq_reg_init_new(2,4), never a captured hardware word. */
    fun_modern_c5_update(0x600a001cu,0x20020000u,0);fun_modern_c5_update(0x600a001cu,0,0x10000000u);
    fun_modern_c5_update(0x600a001cu,0x0ff00000u,((4u<<4)|2u)<<20);
    fun_modern_c5_update(0x600a0020u,0xffff0000u,0x03200000u);
    FUN_MODERN_WRITE32(0x600a0024u,0x7f800b6du);FUN_MODERN_WRITE32(0x600a0028u,0xb707ee90u);
    /* Native source field formulas. Three24-bit words separated by3 physical
     * indices; record stride7 and base77 verified against the assembly loop. */
    for(unsigned index=0;index<83u;index++)for(unsigned part=0;part<3u;part++){
        fun_modern_c5_frequency_write(s,77u+7u*index+3u*part,
            fun_modern_c5_frequency_record(index,part,dcap&0xe0u,mhz-2400u,rf->code),7);
        if(part==2u)++s->records;
    }
    static const uint8_t block[18]={0x6a,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x68,0x65,0x65,0xe5,0x68};
    static const uint8_t reg[18]={0,15,5,4,3,27,21,7,23,24,0,0,19,7,2,1,4,0};
    static const uint8_t type_slot[18]={0,1,0x20,0x21,0x22,0x23,0x24,0x25,2,3,0x10,0x11,4,0x12,0x26,0x13,0x14,0x15};
    uint32_t values[18]={0};
    uint8_t v=(bias&15u)|0x90u;values[0]=(uint32_t)v*0x010101u;
    v=p15&0x7fu;values[1]=(uint32_t)v*0x010101u|0x80u; /* ECO2 TM7=1 on2.4GHz */
    v=p17&15u;values[8]=((uint32_t)(v|0x30u)*0x010100u)|(v|0xf0u);
    v=p18&0xefu;values[9]=(uint32_t)v*0x010101u|0x10u;
    values[10]=p0&0xfeu;values[11]=p0|1u;
    v=(p13&0xfcu)|1u;values[12]=(uint32_t)v*0x010101u;
    values[13]=8;values[15]=8;values[16]=13;values[17]=48;
    uint8_t selectors[18];
    for(unsigned n=0;n<18u;n++){
        unsigned type=type_slot[n]>>4,slot=type_slot[n]&15u;
        uint32_t target=(uint32_t)block[n]|((uint32_t)reg[n]<<8);
        selectors[n]=(uint8_t)(slot+(type==0?0:type==1?5:11));
        if(type==0)for(unsigned stage=0;stage<3u;stage++)fun_modern_c5_frequency_write(s,(slot+stage*5u)*3u,
            target|(((values[n]>>(8u*stage))&255u)<<16),7);
        else if(type==1)fun_modern_c5_frequency_write(s,45u+slot*3u,target|((values[n]&255u)<<16),7);
        else fun_modern_c5_frequency_write(s,63u+slot*2u,target,3);
        ++s->commands;
    }
    fun_modern_c5_update(0x600a0030u,0x3ff00u,((unsigned)selectors[0]|((unsigned)selectors[1]<<5))<<8);
    for(unsigned group=0;group<3;group++){
        uint32_t word=0;for(unsigned n=0;n<6u;n++){unsigned index=2u+group*6u+n;if(index<18u)word|=(uint32_t)selectors[index]<<(5u*n);}
        FUN_MODERN_WRITE32(0x600a0034u+4u*group,word);
    }
    s->selectors[0]=FUN_MODERN_READ32(0x600a0030u)&0x3ff00u;
    for(unsigned n=1;n<4;n++)s->selectors[n]=FUN_MODERN_READ32(0x600a0030u+4u*n);
    if(s->selectors[0]!=0x2000u||s->selectors[1]!=0x20f7358bu||s->selectors[2]!=0x0e431462u||s->selectors[3]!=0x00052511u)return -4;
    /* Native read-port outputs are observations until its bank semantics are
     * physically qualified; never equate software write counters with RAM
     * readback. Strict DCO256/257 mirrors remain functional acceptance. */
    s->sample_expected=values[0]&255u;s->sample_expected=(s->sample_expected<<16)|0x6au;
    for(unsigned mode=0;mode<4u;mode++)s->sample[mode]=fun_modern_c5_frequency_read(0,mode);
    fun_modern_c5_update(0x600a0030u,3u,s->saved[5]&3u);
    fun_modern_c5_update(0x600a001cu,0x7fu,83u);
    fun_modern_c5_update(0x600a001cu,0x20000000u,0); /* phy_en_hw_set_freq */
    s->control=FUN_MODERN_READ32(0x600a001cu);
    return (s->control&0x1ff00000u)==0x14200000u?0:-4;
}
static inline int fun_modern_c5_hardware_frequency_restore(fun_modern_c5_hardware_frequency_state *s,unsigned budget)
{
    if(!s||!s->active||!budget)return FUN_MODERN_INVALID;
    if(FUN_MODERN_READ32(0x600a0890u)&0x80000000u)return FUN_MODERN_TIMEOUT;
    /* Disable autonomous updates while source-owned tables are detached. */
    fun_modern_c5_update(0x600a001cu,0,0x20000000u);
    for(unsigned n=9;n;n--){
        uint32_t value=s->saved[n-1u];if(n==1u)value&=~0x60000u;if(n==2u)value&=~1u;
        /*0030 contains live read-port state (bit2 changed after real reads).
         * This stage owns only mode[1:0] and command selectors[17:8]. */
        if(n==6u)fun_modern_c5_update(fun_modern_c5_frequency_regs[n-1u],0x3ff03u,value&0x3ff03u);
        else FUN_MODERN_WRITE32(fun_modern_c5_frequency_regs[n-1u],value);
    }
    /* Sequencer RAM remains cold-source owned until reset; no false RAM restore. */
    for(unsigned n=0;n<9;n++){
        uint32_t value=s->saved[n];if(n==0u)value&=~0x60000u;if(n==1u)value&=~1u;
        uint32_t actual=FUN_MODERN_READ32(fun_modern_c5_frequency_regs[n]);
        uint32_t mask=n==5u?0x3ff03u:0xffffffffu;
        if((actual^value)&mask){s->restore_address=(uint32_t)fun_modern_c5_frequency_regs[n];s->restore_expected=value;s->restore_actual=actual;return -4;}
    }
    s->active=0;return 0;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of ESP32-C3 phy_hw_freq.o: set_chan_freq_hw_init,
 * get_rf_freq_init, freq_get_i2c_data, freq_i2c_write_set, wr_rf_freq_mem,
 * rom1_phy_en_hw_set_freq/ram1_phy_dis_hw_set_freq and set_chan_freq_sw_start.
 * Records are computed from the native formulas and this run's synthesizer
 * calibration; no captured hardware words, phy_param or ROM PHY call.
 * Source references in docs/radio-sources.json. Full license: ../../../licenses/Apache-2.0.txt.
 *
 * Include after the RF PLL helper (../xtensa/rfpll.h with the FXPLL_* bus
 * hooks, as legacy/rf_analog_start.h provides). Crystal is 40 MHz only.
 */
#ifndef FUN_BLE_C3_HW_FREQ_H
#define FUN_BLE_C3_HW_FREQ_H
#include "bb.h"
#ifndef FUN_RADIO_RFPLL_H
#error "Include the RF PLL helper with C3 bus hooks first"
#endif
#define FUN_BLE_C3_HW_FREQ_RECORDS 85u /* 2400..2484 MHz */
#define FUN_BLE_C3_HW_FREQ_COMMANDS 10u
/* MMIO words this stage writes, saved for restore. 0x6000e0c4 is control:
 * [7:0] memory index, [8] software start, [9] memory write, [14:10] command
 * count, [19:16]/[23:20] the two set_chan_freq_hw_init arguments, [24] and
 * [30] set at init, [25] disables hardware set-frequency, [29] cleared. */
static const uintptr_t fun_ble_c3_hw_freq_regs[]={
    0x6000e0c4u,0x6000e164u,0x6000e100u,0x6000e104u,0x6000e108u,
    0x6000e0d8u,0x6000e0dcu,0x6000e0e0u,0x6000e0e4u,0x6000e0e8u,0x6000e0ecu,0x6000e0f0u,0x6000e0f4u,
    0x6000e10cu,0x6000e110u,0x6000e128u,0x6000e12cu,0x6000e0d0u,0x6000e0d4u,0x6000e11cu,0x6000e120u,
    0x6000e124u,0x6000e0c8u,0x6000e0ccu,0x6000e114u,0x6000e118u,0x6003509cu};
#define FUN_BLE_C3_HW_FREQ_SAVED (sizeof(fun_ble_c3_hw_freq_regs)/sizeof(fun_ble_c3_hw_freq_regs[0]))
typedef struct {
    uint32_t saved[FUN_BLE_C3_HW_FREQ_SAVED],control,words,records,commands;
    uint16_t cap_2400,cap_2464;int16_t cap_delta;
    uint8_t cap_bias,pll_cap_ctrl,sdm_ctrl,active,stage;
    fun_radio_rfpll_result pll[3];
} fun_ble_c3_hw_freq_state;
/* The 10 analog writes the block issues on every retune (freq_get_i2c_data).
 * slot: bit4 set = byte (slot&7) of the selected frequency record; otherwise
 * slot>>2 picks one of four constant words (0c8/0cc/114/118), slot&3 its byte.
 * Two banks (a/b) differ only in block 0x67 register 3. */
typedef struct {
    uint8_t host[10],block[10],reg[10],slot_a[10],slot_b[10],data_a[10],data_b[10],wait[10];
} fun_ble_c3_hw_freq_commands;
static inline void fun_ble_c3_hw_freq_command_table(fun_ble_c3_hw_freq_commands *c,
    uint8_t pll_cap_ctrl,uint8_t sdm_ctrl)
{
    static const uint8_t block[10]={0x63,0x62,0x62,0x63,0x63,0x63,0x63,0x63,0x62,0x67};
    static const uint8_t reg[10]={0,1,2,0,3,5,4,0,11,3};
    static const uint8_t slot_a[10]={15,16,17,0,22,20,21,1,2,4};
    static const uint8_t slot_b[10]={15,16,17,0,22,20,21,1,2,3};
    for(unsigned i=0;i<10u;++i){
        c->host[i]=1;c->block[i]=block[i];c->reg[i]=reg[i];
        c->slot_a[i]=slot_a[i];c->slot_b[i]=slot_b[i];c->data_a[i]=c->data_b[i]=0;c->wait[i]=i==0u;
    }
    /* SDM write enable: 0x63 reg0 bit4 low, the three SDM bytes, then high. */
    c->data_a[3]=c->data_b[3]=(uint8_t)(sdm_ctrl&0xefu);
    c->data_a[7]=c->data_b[7]=(uint8_t)(sdm_ctrl|0x10u);
    c->data_a[8]=c->data_b[8]=pll_cap_ctrl;
    c->data_a[9]=0xf4u;c->data_b[9]=0xf0u;
}
static inline void fun_ble_c3_hw_freq_field(uintptr_t address,unsigned shift,uint32_t mask,uint32_t value)
{ fun_ble_c3_update(address,~(mask<<shift),(value&mask)<<shift); }
/* freq_i2c_write_set, loop for loop. Returns the number of commands. */
static inline unsigned fun_ble_c3_hw_freq_write_commands(const fun_ble_c3_hw_freq_commands *c,unsigned n)
{
    if(n>FUN_BLE_C3_HW_FREQ_COMMANDS)return 0;
    fun_ble_c3_hw_freq_field(0x6000e0c4u,10u,31u,n);
    uint32_t wait=0;for(unsigned i=0;i<n;++i)if(c->wait[i]==1u)wait+=1u<<i;
    FUN_BLE_C3_WRITE32(0x6000e164u,wait);
    for(unsigned i=0;i<n;++i)
        fun_ble_c3_hw_freq_field(0x6000e100u+4u*(i>>3>1u?2u:i>>3),(i*4u)&28u,15u,c->host[i]);
    static const uint16_t pairs[9]={0xd8,0xdc,0xe0,0xe4,0xe8,0xec,0xf0,0xf4,0x10c};
    for(unsigned i=0;i<n;++i){
        unsigned k=i>>1;uintptr_t address=0x6000e000u+(k>8u?0x110u:pairs[k]);
        fun_ble_c3_hw_freq_field(address,(i*16u)&16u,0xffffu,((uint32_t)c->reg[i]<<8)|c->block[i]);
    }
    for(unsigned i=0;i<n;++i){
        fun_ble_c3_hw_freq_field(0x6000e128u,i,1u,(c->slot_a[i]>>4)&1u);
        fun_ble_c3_hw_freq_field(0x6000e12cu,i,1u,(c->slot_b[i]>>4)&1u);
        unsigned shift=(i*4u)&28u,group=i>>3;
        if(group==0u){fun_ble_c3_hw_freq_field(0x6000e0d0u,shift,15u,c->slot_a[i]);fun_ble_c3_hw_freq_field(0x6000e11cu,shift,15u,c->slot_b[i]);}
        else if(group==1u){fun_ble_c3_hw_freq_field(0x6000e0d4u,shift,15u,c->slot_a[i]);fun_ble_c3_hw_freq_field(0x6000e120u,shift,15u,c->slot_b[i]);}
        else{fun_ble_c3_hw_freq_field(0x6000e124u,shift,15u,c->slot_a[i]);fun_ble_c3_hw_freq_field(0x6000e124u,shift+16u,15u,c->slot_b[i]);}
    }
    static const uint16_t constants[4]={0xc8,0xcc,0x114,0x118};
    for(unsigned i=0;i<n;++i){
        /* Record slots (bit4) give slot>>2 >= 4 and write no constant. */
        if((c->slot_a[i]>>2)<4u)fun_ble_c3_hw_freq_field(0x6000e000u+constants[c->slot_a[i]>>2],(c->slot_a[i]&3u)*8u,255u,c->data_a[i]);
        if((c->slot_b[i]>>2)<4u)fun_ble_c3_hw_freq_field(0x6000e000u+constants[c->slot_b[i]>>2],(c->slot_b[i]&3u)*8u,255u,c->data_b[i]);
    }
    return n;
}
/* get_rf_freq_init record for 2400+index MHz: word0 = capacitor interpolated
 * linearly from the 2400 and 2464 MHz calibrations (rom_get_data_sat to
 * 0..511) with 0x62 reg2 control bits; word1 = the three SDM bytes. */
static inline int fun_ble_c3_hw_freq_record(unsigned index,uint16_t cap_2400,int16_t delta,
    uint8_t cap_bias,uint32_t word[3])
{
    uint8_t sdm[3];
    if(index>=FUN_BLE_C3_HW_FREQ_RECORDS || !word ||
       fun_radio_rfpll_sdm(2400u+index,40u,0,sdm))return -2;
    int cap=(int16_t)((int32_t)index*delta/64+cap_2400);
    if(cap>511)cap=511;
    if(cap<0)cap=0;
    uint8_t high=(uint8_t)(((cap>>8)<<4)|cap_bias|0x80u);
    word[0]=((uint32_t)high<<8)|(uint8_t)cap;
    word[1]=((uint32_t)sdm[0]<<16)|((uint32_t)sdm[1]<<8)|sdm[2];
    word[2]=0;return 0;
}
static inline void fun_ble_c3_hw_freq_write_record(fun_ble_c3_hw_freq_state *s,unsigned index,const uint32_t word[3])
{
    for(unsigned k=0;k<3u;++k){
        fun_ble_c3_update(0x6000e0c4u,0xffffff00u,(3u*index+k)&255u);
        FUN_BLE_C3_WRITE32(0x6000e148u,word[k]);
        fun_ble_c3_update(0x6000e0c4u,0xffffffffu,0x200u);
        fun_ble_c3_update(0x6000e0c4u,0xfffffdffu,0);++s->words;
    }
}
static inline int fun_ble_c3_hw_freq_wait(unsigned budget)
{
    while(budget--)if(!(FUN_BLE_C3_READ32(0x6000e168u)&0x80000000u))return 0;
    return -1;
}
/* rom1_phy_en_hw_set_freq / ram1_phy_dis_hw_set_freq. bb_init also toggles bit25. */
static inline void fun_ble_c3_hw_freq_enable(void){fun_ble_c3_update(0x6000e0c4u,0xfdffffffu,0);}
static inline void fun_ble_c3_hw_freq_disable(void){fun_ble_c3_update(0x6000e0c4u,0xffffffffu,0x2000000u);FXPLL_DELAY_US(2);}
/* set_chan_freq_hw_init(2,4), as native rf_init ends. The caller has run the
 * RF analog start (legacy_c3_rf_start) and owns the analog bus. On failure the
 * stage stays active so the caller can restore the saved words. */
/* A calibration that does not complete (-1) is retried twice. Run this after
 * the 80 MHz CPU clock switch: at the 20 MHz boot clock some builds failed
 * the 2400 MHz calibration on every boot,
 * while after the switch every tested layout passes. */
static inline int fun_ble_c3_hw_freq_program(unsigned mhz,unsigned budget,fun_radio_rfpll_result *out)
{
    int r=-1;
    for(unsigned attempt=0;attempt<3u && r==-1;++attempt){
        /* Retry from the stage-1 starting capacitor (200), not the one the
         * failed calibration left behind. */
        if(attempt){FXPLL_DELAY_US(100);if(fun_radio_rfpll_write_cap(200u,budget))return -1;}
        r=fun_radio_rfpll_program(mhz,40u,0,budget,100u,out);
    }
    return r;
}
static inline int fun_ble_c3_hw_freq_start(fun_ble_c3_hw_freq_state *s,unsigned budget)
{
    if(!s || s->active || budget<2u)return -2;
    if(fun_ble_c3_hw_freq_wait(budget))return -1;
    for(unsigned n=0;n<FUN_BLE_C3_HW_FREQ_SAVED;++n)s->saved[n]=FUN_BLE_C3_READ32(fun_ble_c3_hw_freq_regs[n]);
    s->active=1;s->words=s->records=s->commands=0;
    int r;uint8_t value=0;
#define HWF_STEP(n,expression) do{s->stage=(n);r=(expression);if(r)return r;}while(0)
    /* get_rf_freq_init */
    HWF_STEP(1,fun_radio_rfpll_write_cap(200u,budget));
    HWF_STEP(1,FXPLL_UPDATE(0x62,2,7,7,0,budget));
    HWF_STEP(2,fun_ble_c3_hw_freq_program(2437u,budget,&s->pll[0]));
    HWF_STEP(3,FXPLL_READ(0x62,6,&value,budget));s->cap_bias=value&15u;
    HWF_STEP(3,FXPLL_UPDATE(0x62,2,3,0,s->cap_bias,budget));
    HWF_STEP(3,FXPLL_UPDATE(0x62,2,7,7,1,budget));
    HWF_STEP(4,fun_ble_c3_hw_freq_program(2400u,budget,&s->pll[1]));
    HWF_STEP(4,fun_radio_rfpll_read_cap(&s->cap_2400,budget));
    HWF_STEP(5,fun_ble_c3_hw_freq_program(2464u,budget,&s->pll[2]));
    HWF_STEP(5,fun_radio_rfpll_read_cap(&s->cap_2464,budget));
    s->cap_delta=(int16_t)((int16_t)s->cap_2464-(int16_t)s->cap_2400);
    for(unsigned index=0;index<FUN_BLE_C3_HW_FREQ_RECORDS;++index){
        uint32_t word[3];
        HWF_STEP(6,fun_ble_c3_hw_freq_record(index,s->cap_2400,s->cap_delta,s->cap_bias,word));
        fun_ble_c3_hw_freq_write_record(s,index,word);++s->records;
    }
    /* freq_get_i2c_data. Native also calls rom_set_txcap_reg(phy_param+0x158,6)
     * here; that TX matching-cap table is board init data and is not set. */
    HWF_STEP(7,FXPLL_UPDATE(0x62,11,6,6,1,budget));
    HWF_STEP(7,FXPLL_READ(0x62,11,&s->pll_cap_ctrl,budget));
    HWF_STEP(7,FXPLL_READ(0x63,0,&s->sdm_ctrl,budget));
#undef HWF_STEP
    fun_ble_c3_hw_freq_commands table;
    fun_ble_c3_hw_freq_command_table(&table,s->pll_cap_ctrl,s->sdm_ctrl);
    s->stage=8;s->commands=fun_ble_c3_hw_freq_write_commands(&table,FUN_BLE_C3_HW_FREQ_COMMANDS);
    fun_ble_c3_update(0x6003509cu,0xffffu,0x0c800000u);
    fun_ble_c3_hw_freq_field(0x6000e0c4u,16u,15u,2u);
    fun_ble_c3_hw_freq_field(0x6000e0c4u,20u,15u,4u);
    fun_ble_c3_update(0x6000e0c4u,0xffffffffu,0x01000000u);
    fun_ble_c3_update(0x6000e0c4u,0xffffffffu,0x40000000u);
    fun_ble_c3_update(0x6000e0c4u,0xdfffffffu,0);
    s->control=FUN_BLE_C3_READ32(0x6000e0c4u);s->stage=9;
    return (s->control&0x61ff7c00u)==0x41422800u?0:-4;
}
/* set_chan_freq_sw_start with a zero frequency offset (correct_rfpll_offset
 * then changes nothing). index = MHz - 2400. Returns the capacitor read
 * back, or a negative error if the block never reports the channel. */
static inline int fun_ble_c3_hw_freq_sw_start(unsigned index,unsigned budget)
{
    if(index>=FUN_BLE_C3_HW_FREQ_RECORDS || budget<2u)return -2;
    fun_ble_c3_update(0x6000e0c4u,0xfffffeffu,0);
    fun_ble_c3_hw_freq_field(0x6000e150u,20u,255u,index);
    fun_ble_c3_update(0x6000e0c4u,0xffffff00u,(index*2u)&255u);
    int matched=0;
    for(unsigned attempt=0;attempt<3u && !matched;++attempt){
        if(fun_ble_c3_hw_freq_wait(budget))return -1;
        fun_ble_c3_update(0x6000e0c4u,0xffffffffu,0x100u);
        fun_ble_c3_update(0x6000e0c4u,0xfffffeffu,0);
        FXPLL_DELAY_US(1);
        if(fun_ble_c3_hw_freq_wait(budget))return -1;
        matched=((FUN_BLE_C3_READ32(0x6000e170u)>>17)&127u)==index;
    }
    uint16_t cap=0;
    int r=fun_radio_rfpll_read_cap(&cap,budget);
    if(r)return r;
    return matched?(int)cap:-3;
}
/* Disable hardware set-frequency, then put back every saved word except the
 * strobes and read-only status bit31. The record memory has no readback
 * here and stays source-owned until reset. */
static inline int fun_ble_c3_hw_freq_restore(fun_ble_c3_hw_freq_state *s,unsigned budget)
{
    if(!s || !s->active)return -2;
    if(fun_ble_c3_hw_freq_wait(budget))return -1;
    fun_ble_c3_hw_freq_disable();
    for(unsigned n=FUN_BLE_C3_HW_FREQ_SAVED;n;--n){
        uint32_t value=s->saved[n-1u];
        if(n==1u)value=(value&~0x80000300u)|0x2000000u;
        FUN_BLE_C3_WRITE32(fun_ble_c3_hw_freq_regs[n-1u],value);
    }
    if(!(s->saved[0]&0x2000000u))fun_ble_c3_hw_freq_enable();
    s->active=0;return 0;
}
#endif

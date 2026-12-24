/* SPDX-License-Identifier: Apache-2.0 */
/* Original Espressif PHY library notice:
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 *
 * These binary libraries are provided under the same license as the parent
 * esp-idf project - the Apache License 2.0 as provided in the file LICENSE.
 * (The license text refers to this as "Object" form.)
 *
 * Source adaptation of phy_i2c_master_cmd_mem_init, phy_get_xtal_freq and the
 * normal2.4GHz paths in phy_set_pbus_mem_2g/phy_write_pbus_mem. Explicit generic
 * peripheral commands, not CPU opcodes or captured per-board calibration.
 * See docs/radio-sources.json. Complete license: licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C5_COMMAND_MEMORY_H
#define FUN_MODERN_C5_COMMAND_MEMORY_H
#include "c5_generic_init.h"

typedef struct {
    uint32_t command_saved[62],ranges_saved[6],control_saved,data_saved,tick_saved;
    unsigned active,commands_written,program_words,ranges_verified,failed_index;
    uint32_t expected,actual;
} fun_modern_c5_command_memory_state;
/* [slot] = logical analog block, register, generic/fresh-RC value. The48MHz
 * crystal scalar selects66:3=10 and66:5=18 in the pinned native implementation. */
static const uint16_t fun_modern_c5_analog_commands[62][3]={
    {0x66,3,10},{0x66,5,18},{0x6b,2,0x72},{0x6b,3,0xaa},
    {0x6b,4,0xac},{0x6b,5,0x33},{0x6b,6,0x30},{0x6b,7,0xff},
    {0x6b,8,0xfd},{0x6b,9,0},{0x6b,10,8},{0x6b,12,0x55},
    {0x6b,13,0x57},{0x6b,14,0x55},{0x6b,15,0x81},{0x6e,1,0x71},
    {0x6e,4,0x47},{0x6e,5,0x40},{0x6e,7,0x63},{0x6e,8,0x73},
    {0x6e,9,12},{0x6e,10,0},{0x6e,11,0},{0x6e,12,0},
    {0x6e,13,0x22},{0x6e,15,0x47},{0x6e,16,0x63},{0x6e,17,3},
    {0x6e,19,0x63},{0x6e,20,0x73},{0x6e,18,0x44},{0x63,6,0xe0},
    {0x63,8,0x61},{0x63,15,0x3f},{0x63,18,0},{0x63,20,10},
    {0x63,25,0x48},{0x63,26,0x11},{0x63,17,12},{0x6a,1,0x7f},
    {0x6a,3,15},{0x67,1,0x6f},{0x67,2,3},{0x67,3,0x44},
    {0x67,5,0x6b},{0x67,6,C5_INIT_FILTER_I},{0x67,8,C5_INIT_RX_I_CLAMP},
    {0x67,10,C5_INIT_FILTER_I},{0x67,12,C5_INIT_RX_I},{0x67,7,C5_INIT_FILTER_Q},
    {0x67,9,C5_INIT_RX_Q_CLAMP},{0x67,11,C5_INIT_FILTER_Q},{0x67,13,C5_INIT_RX_Q},
    {0x67,14,C5_INIT_HIGH_I},{0x67,16,C5_INIT_HIGH_I},{0x67,18,C5_INIT_LOW_I},
    {0x67,20,C5_INIT_LOW_I},{0x67,15,C5_INIT_HIGH_Q},{0x67,17,C5_INIT_HIGH_Q},
    {0x67,19,C5_INIT_LOW_Q},{0x67,21,C5_INIT_LOW_Q},{0x67,29,0xc2}
};
static inline uint32_t fun_modern_c5_analog_command_word(unsigned slot,const fun_modern_c5_eco2_state *rc)
{
    const uint16_t *p=fun_modern_c5_analog_commands[slot];
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)fun_modern_c5_generic_value(p[2],rc)<<16);
}
/* Normal HT20 source program. These named literal vectors are the native
 * board-independent PBUS operations, not a flash/RAM image. HT40,5GHz and
 * optional11p groups6/7 are deliberately left unimplemented/preserved. */
static const uint32_t fun_modern_c5_seq_rxon[]={0x4481ffu,0x487fffu,0x05e1ffu,0x0801ffu,0x1401ffu,0x19a1ffu,0xf50000u,0xf60000u};
static const uint32_t fun_modern_c5_seq_rxoff[]={0x4401ffu,0x4801ffu,0x0401ffu,0x1805ffu};
static const uint32_t fun_modern_c5_seq_txon[]={0x5507ffu,0x6581ffu,0x0803ffu,0x1701ffu,0x0651ffu,0xf00000u,0xf10000u,0xf20000u};
static const uint32_t fun_modern_c5_seq_txoff[]={0x4401ffu,0x5801ffu,0x5401ffu,0x0401ffu,0x1401ffu};
static const uint32_t fun_modern_c5_seq_paon[]={0x6781ffu,0x4501ffu,0xf30000u};
static const uint32_t fun_modern_c5_seq_paoff[]={0x0401ffu,0x6401ffu};
static inline int fun_modern_c5_command_memory_start(fun_modern_c5_command_memory_state *s,
    const fun_modern_c5_eco2_state *rc,unsigned budget)
{
    if(!s||s->active||!rc||!rc->calibrated||!budget)return FUN_MODERN_INVALID;
    /* Only a cold source owner may initialize sequencer RAM. This project
     * never starts a MAC or SDK controller; do not use to hijack a live radio. */
    unsigned polls=budget;
    if(fun_modern_phy_wait(0x600af800u,&polls)||fun_modern_phy_wait(0x600af804u,&polls))return FUN_MODERN_TIMEOUT;
    if(FUN_MODERN_READ32(0x600a0890u)&0x80000000u)return FUN_MODERN_TIMEOUT;
    s->tick_saved=FUN_MODERN_READ32(0x600af028u);s->control_saved=FUN_MODERN_READ32(0x600a0844u);s->data_saved=FUN_MODERN_READ32(0x600a0848u);
    for(unsigned n=0;n<62u;n++)s->command_saved[n]=FUN_MODERN_READ32(0x600afc00u+4u*n);
    for(unsigned n=0;n<6u;n++)s->ranges_saved[n]=FUN_MODERN_READ32(0x600a0854u+4u*n);
    s->active=1;s->commands_written=s->program_words=s->ranges_verified=0;
    /* phy_get_xtal_freq(48): MODEM_LPCON_TICK_CONF, not the similarly
     * numbered analog-master divider at600af828. Preserve unrelated bits. */
    fun_modern_c5_update(0x600af028u,63u,47u);
    if((FUN_MODERN_READ32(0x600af028u)&63u)!=47u)return -4;
    for(unsigned n=0;n<62u;n++){
        s->failed_index=n;s->expected=fun_modern_c5_analog_command_word(n,rc);
        FUN_MODERN_WRITE32(0x600afc00u+4u*n,s->expected);++s->commands_written;
        s->actual=FUN_MODERN_READ32(0x600afc00u+4u*n);
        if((s->actual&0xffffffu)!=s->expected)return -4;
    }
    static const uint32_t *const vectors[]={fun_modern_c5_seq_rxon,fun_modern_c5_seq_rxoff,
        fun_modern_c5_seq_txon,fun_modern_c5_seq_txoff,fun_modern_c5_seq_paon,fun_modern_c5_seq_paoff};
    static const uint8_t counts[]={8,4,8,5,3,2};
    for(unsigned bank=0;bank<2u;bank++){
        unsigned index=bank?59u:0u;
        for(unsigned group=0;group<6u;group++){
            unsigned first=index,last=index+counts[group]-1u,shift=(group&1u)*16u;
            uintptr_t range=0x600a0854u+bank*12u+(group/2u)*4u;
            uint32_t mask=0xffffu<<shift,value=((last<<8)|first)<<shift;
            fun_modern_c5_update(range,mask,value);
            s->failed_index=62u+bank*6u+group;s->expected=value;s->actual=FUN_MODERN_READ32(range)&mask;
            if(s->actual!=value)return -4;
            ++s->ranges_verified;
            for(unsigned n=0;n<counts[group];n++){
                uint32_t operation=vectors[group][n];
                /* Bank1 RX/TX bring-up differs in the native2.4GHz branch. */
                if(bank&&group==0u&&n==2u)operation=0x05e3ffu;
                if(bank&&group==0u&&n==5u)operation=0xf80000u;
                if(bank&&group==2u&&n==2u)operation=0x0801ffu;
                if(bank&&group==2u&&n==4u)operation=0x0653ffu;
                if(bank&&group==4u&&n==2u)operation=0xf70000u;
                FUN_MODERN_WRITE32(0x600a0848u,operation);
                FUN_MODERN_WRITE32(0x600a0844u,(s->control_saved&0xffe807ffu)|0x100000u|(index++<<11));
                ++s->program_words;
            }
        }
    }
    return 0;
}
/* Direct command memory is checked and restored. The write-port-only PBUS
 * RAM entries stay source-owned until digital reset/power-down; this restores
 * their range/control registers, never claims to restore unreadable contents. */
static inline int fun_modern_c5_command_memory_restore(fun_modern_c5_command_memory_state *s,unsigned budget)
{
    if(!s||!s->active||!budget)return FUN_MODERN_INVALID;
    if(FUN_MODERN_READ32(0x600a0890u)&0x80000000u)return FUN_MODERN_TIMEOUT;
    for(unsigned n=62;n;n--){
        FUN_MODERN_WRITE32(0x600afc00u+4u*(n-1u),s->command_saved[n-1u]);
        if((FUN_MODERN_READ32(0x600afc00u+4u*(n-1u))&0xffffffu)!=(s->command_saved[n-1u]&0xffffffu))return -4;
    }
    for(unsigned n=6;n;n--)FUN_MODERN_WRITE32(0x600a0854u+4u*(n-1u),s->ranges_saved[n-1u]);
    FUN_MODERN_WRITE32(0x600a0848u,s->data_saved);
    FUN_MODERN_WRITE32(0x600a0844u,s->control_saved&~0x100000u); /* never replay a saved write command */
    fun_modern_c5_update(0x600af028u,63u,s->tick_saved&63u);
    for(unsigned n=0;n<6;n++)if(FUN_MODERN_READ32(0x600a0854u+4u*n)!=s->ranges_saved[n])return -4;
    if(FUN_MODERN_READ32(0x600a0844u)!=(s->control_saved&~0x100000u)||((FUN_MODERN_READ32(0x600af028u)^s->tick_saved)&63u))return -4;
    s->active=0;return 0;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Source adaptation of production C5 libpp MAC/DMA register semantics.
 * Full input hashes and adapted functions: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM MAC controller or captured machine code is linked/called.
 * Production-reference behavior; physical C5/ECO2 MAC acceptance is pending.
 */
#ifndef FUN_MODERN_C5_MAC_TX_H
#define FUN_MODERN_C5_MAC_TX_H
#include "mac_registers.h"
/* Native hal_mac_get_txq_complete uses descending120-byte report banks,
 * distinct from descending16-byte control banks. Only raw extraction is
 * established; native queue-state meaning is not invented as TX success. */
typedef struct {
    uint32_t end_flags,completion,pmd;
    uint8_t ack,block_ack,error,state,match,retries;
} fun_c5_mac_tx_report;
static inline int fun_c5_mac_tx_read_report(unsigned queue,fun_c5_mac_tx_report *out)
{
    if(queue>2u||!out)return FUN_C5_MAC_INVALID;
    unsigned displacement=queue*0x78u;
    uint32_t flags=FUN_C5_MAC_READ(0x600a550cu-displacement);
    uint32_t completion=FUN_C5_MAC_READ(0x600a5514u-displacement);
    uint32_t pmd=FUN_C5_MAC_READ(0x600a5518u-displacement);
    out->end_flags=flags;out->completion=completion;out->pmd=pmd;
    out->ack=0;out->block_ack=(flags>>21)&1u; /* ack set by the poll */
    out->error=completion&255u;out->match=(completion>>8)&15u;
    out->state=(completion>>12)&15u;out->retries=(pmd>>16)&255u;return 0;
}
static inline int fun_c5_mac_tx_disable(unsigned queue)
{
    if(queue>2u)return FUN_C5_MAC_INVALID;
    fun_c5_mac_update(0x600a4d6cu-queue*16u,0xc0000000u,0);return 0;
}
/* Native unaggregated CCK entry format: first8 bytes are an entry header,
 * first low14 bits are air length (includes generated4-byte FCS). Native
 * dbg_dump_tx_link calls descriptor length "mpdu_len+entry". C3's raw-layout
 * submit controls must not be substituted for this inspected C5 path. */
static inline int fun_c5_mac_cck_prepare(fun_c5_mac_descriptor *d,fun_c5_mac_arena arena,
    uint32_t physical_buffer,uint8_t *storage,unsigned capacity,const uint8_t *frame,unsigned bytes)
{
    if(!d||((uintptr_t)d&3u)||!storage||!frame||bytes<24u||bytes>2300u||capacity>16383u||capacity<bytes+12u||
       !fun_c5_mac_address(arena,physical_buffer,capacity))return FUN_C5_MAC_INVALID;
    /* Caller owns an idle descriptor: publish ownership only after bytes. */
    d->flags=capacity;d->buffer=physical_buffer;d->next=0;FUN_C5_MAC_FENCE();
    unsigned air=bytes+4u;
    /* Move before writing prefix; caller input may alias this owned buffer. */
    if((uintptr_t)(storage+8u)>(uintptr_t)frame && (uintptr_t)(storage+8u)-(uintptr_t)frame<bytes){
        for(unsigned i=bytes;i--;)storage[8u+i]=frame[i];
    }else for(unsigned i=0;i<bytes;++i)storage[8u+i]=frame[i];
    for(unsigned i=0;i<8u;++i)storage[i]=0;
    storage[0]=(uint8_t)air;storage[1]=(uint8_t)(air>>8);
    for(unsigned i=0;i<4u;++i)storage[8u+bytes+i]=0;
    FUN_C5_MAC_FENCE();d->flags=capacity|((bytes+12u)<<14)|0xc0000000u;FUN_C5_MAC_FENCE();return 0;
}
/* TX half of native hal_mac_init: release the per-queue TX stop requests in
 * 0x600a4ca8 bits23:16 (pm_get_tx_blocks_retention_mask() is empty here). The
 * RX-only probe never calls this; the adapter, which owns TX, does. Without it
 * no queue starts and every CCK submit times out. */
static inline void fun_c5_mac_tx_resume(void)
{ fun_c5_mac_update(0x600a4ca8u,0x00ff0000u,0); }
typedef struct {
    uint32_t power_word; /* explicit native per-rate PHY output, not a dBm claim */
    uint16_t timeout_field,cw; /* cw is the selected0..1023 slots, not an exponent */
    uint8_t rate,aifs,pti,request_ack;
} fun_c5_mac_cck_config;
typedef struct {
    uint32_t descriptor,started_us,timeout_us;
    uint8_t queue,active,faulted;
} fun_c5_mac_cck_state;
/* Source implementation of ordinary one-frame mac_tx_set_plcp0/1/len/
 * duration/txop_q, EDCA/PTI and txq_enable. PHY clocks, calibrated TX gain,
 * PA/frontend routing and source MAC defaults are caller prerequisites.
 * The high-address segment must already be verified against current silicon.
 * These are native control-field semantics, not yet OTA-qualified on C5. */
static inline int fun_c5_mac_cck_submit(fun_c5_mac_cck_state *state,fun_c5_mac_arena arena,
    unsigned queue,uint32_t descriptor,const fun_c5_mac_descriptor *d,const uint8_t *storage,
    const fun_c5_mac_cck_config *config,uint32_t now_us,uint32_t timeout_us)
{
    if(!state||!d||!storage||!config||queue>2u||state->active||state->faulted||
       !fun_c5_mac_address(arena,descriptor,12)||!timeout_us||timeout_us>0x7fffffffu||
       config->rate>15u||config->rate==4u||config->aifs>15u||config->cw>1023u||config->pti>15u||
       config->timeout_field>4095u||config->request_ack>1u)return FUN_C5_MAC_INVALID;
    uint32_t flags=d->flags;unsigned air=(unsigned)storage[0]|((unsigned)storage[1]<<8);
    if((flags&0xf0000000u)!=0xc0000000u||d->next||air<28u||air>2304u||
       fun_c5_mac_length(flags)!=air+8u||fun_c5_mac_capacity(flags)<air+8u||
       !fun_c5_mac_address(arena,d->buffer,fun_c5_mac_capacity(flags))||
       (config->request_ack&&(storage[12]&1u)))return FUN_C5_MAC_INVALID;
    for(unsigned i=2;i<8u;++i)if(storage[i])return FUN_C5_MAC_INVALID;
    if((FUN_C5_MAC_READ(FUN_C5_MAC_RX_SEGMENT)&0xfff00000u)!=(descriptor&0xfff00000u))return FUN_C5_MAC_BUSY;
    uint32_t control=0x600a4d6cu-queue*16u,offset=queue*0x78u;
    if(FUN_C5_MAC_READ(control)&0xc0000000u)return FUN_C5_MAC_BUSY;
    FUN_C5_MAC_WRITE(0x600a4cb4u,1u<<queue); /* native type2 completion W1C */
    uint32_t edca=config->timeout_field|((uint32_t)config->cw<<12)|
        ((uint32_t)config->aifs<<24)|((uint32_t)config->pti<<28);
    FUN_C5_MAC_WRITE(control-4u,edca);
    /* Native final txop_q clears bit22 for ordinary unfragmented entry format. */
    FUN_C5_MAC_WRITE(control,(descriptor&0xfffffu)|0x00200000u|((uint32_t)config->request_ack<<24));
    FUN_C5_MAC_WRITE(0x600a54b0u-offset,air|((uint32_t)config->rate<<12));
    FUN_C5_MAC_WRITE(0x600a54d8u-offset,config->power_word);
    /* Response (ACK/CTS) rate per native mac_tx_get_rts_rate: CCK 1M -> 1M,
     * 2/5.5/11 -> 2M (short preamble -> 5), OFDM 6/9 -> 6M (0xb),
     * 12/18 -> 12M (0xa), 24-54 -> 24M (0x9). Codes: 0-3 long CCK, 5-7 short
     * CCK, 8-15 legacy OFDM (0xb 6, 0xf 9, 0xa 12, 0xe 18, 0x9 24, 0xd 36,
     * 0x8 48, 0xc 54 Mbps). */
    static const uint8_t response_rate[16]={0,1,1,1,0,5,5,5,9,9,10,11,9,9,10,11};
    unsigned rts_rate=response_rate[config->rate];
    FUN_C5_MAC_WRITE(0x600a54e8u-offset,0x01400004u|(rts_rate<<6));
    uint32_t duration=(uint32_t)storage[10]|((uint32_t)storage[11]<<8);
    FUN_C5_MAC_WRITE(0x600a54ecu-offset,duration|(duration<<16));
    /* Source native PTI stages, all four per-frame priorities explicit. */
    uint32_t pti=config->pti;
    fun_c5_mac_update(0x600a54b8u-offset,0xfffffff0u,(pti<<4)|(pti<<8)|(pti<<12)|(pti<<16));
    *state=(fun_c5_mac_cck_state){descriptor,now_us,timeout_us,(uint8_t)queue,1,0};
    FUN_C5_MAC_FENCE();fun_c5_mac_update(control,0,0xc0000000u);return 0;
}
/* Returns1 only for this source-owned queue's engine completion. ACK/BA are
 * separate raw native report bits. Timeout poisons the context and retains
 * DMA ownership until caller quiesces/resets the MAC and PHY. */
static inline int fun_c5_mac_cck_poll(fun_c5_mac_cck_state *state,uint32_t now_us,
    fun_c5_mac_tx_report *report)
{
    if(!state||!report||state->queue>2u||state->faulted)return FUN_C5_MAC_INVALID;
    if(!state->active)return 0;
    unsigned queue=state->queue;
    if(FUN_C5_MAC_READ(0x600a4cb8u)&(1u<<queue)){
        fun_c5_mac_tx_read_report(queue,report);FUN_C5_MAC_WRITE(0x600a4cb4u,1u<<queue);
        fun_c5_mac_tx_disable(queue);
        /* Per-frame ACK: the MAC's own ACK flag (end flags bit20; completion
         * C[15:12]=4 with bit28), as native lmacProcessTxComplete decides.
         * It needs the RX gain ladder (cold/main.c): with a flat table the
         * PHY decoded ACKs after the MAC response window on channels 1/3
         * (C[15:12]=5, C[11:8]=2). The statistics counters (0x600a437c
         * WDEVRX_ACK_INT_CNT, 0x600a439c) count foreign and late ACKs and are
         * not a per-frame witness. */
        report->ack=(report->end_flags>>20)&1u;state->active=0;return 1;
    }
    if((uint32_t)(now_us-state->started_us)>=state->timeout_us){
        fun_c5_mac_tx_disable(queue);state->active=0;state->faulted=1;return FUN_C5_MAC_TIMEOUT;
    }
    return 0;
}
#endif

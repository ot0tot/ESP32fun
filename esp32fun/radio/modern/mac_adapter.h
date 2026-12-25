/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Source adaptation of production C5 libpp MAC/DMA register semantics.
 * Full input hashes and adapted functions: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM MAC controller or captured machine code is linked/called.
 * Production-reference behavior; physical C5/ECO2 MAC acceptance is pending.
 */
#ifndef FUN_MODERN_C5_MAC_ADAPTER_H
#define FUN_MODERN_C5_MAC_ADAPTER_H
#include "mac_rx_defaults.h"
#include "mac_rx.h"
#include "mac_tx.h"
#ifndef FUN_C5_MAC_PHYSICAL
#define FUN_C5_MAC_PHYSICAL(pointer) ((uint32_t)(uintptr_t)(pointer))
#endif
#ifndef FUN_C5_MAC_BUFFER_BYTES
#define FUN_C5_MAC_BUFFER_BYTES 2432u
#endif
/* Receive ring depth, a power of two. One descriptor is always the unconsumed
 * live tail, so the DMA has DESCRIPTORS-1 buffers ahead of the reader; a frame
 * that lands in the tail is an overrun (poison reason 2). 4 is the depth the
 * diagnostic images were qualified with; deeper rings absorb longer bursts. */
#ifndef FUN_C5_MAC_RX_DESCRIPTORS
#define FUN_C5_MAC_RX_DESCRIPTORS 4u
#endif
#define FUN_C5_MAC_RX_MASK (FUN_C5_MAC_RX_DESCRIPTORS-1u)
/* 0: a tail-first completion poisons (reason 2). N: re-attach a fresh ring up
 * to N times per start instead. */
_Static_assert(FUN_C5_MAC_RX_DESCRIPTORS>=4u&&FUN_C5_MAC_RX_DESCRIPTORS<=64u&&
    !(FUN_C5_MAC_RX_DESCRIPTORS&FUN_C5_MAC_RX_MASK),"RX ring depth must be a power of two, 4..64");
typedef struct {
    fun_c5_mac_descriptor rx[FUN_C5_MAC_RX_DESCRIPTORS],tx;
    _Alignas(4) uint8_t rx_bytes[FUN_C5_MAC_RX_DESCRIPTORS][FUN_C5_MAC_BUFFER_BYTES+4u];
    _Alignas(4) uint8_t tx_bytes[FUN_C5_MAC_BUFFER_BYTES];
    fun_c5_mac_arena arena;
    fun_c5_mac_cck_state tx_state;
    void (*delay_us)(unsigned);
    uint32_t received,rejected,sent,filter_misc;
    unsigned polls;
    uint8_t active,poisoned,head,tail,borrowed,fcs,rearmed;
    /* First poisoning cause: 1 guard,2 tail EOF (ring overrun),3 completion,
     * 4 recycle timeout,5 TX timeout/fault,6 stop failure. */
    uint8_t poison_reason;
} fun_c5_mac_adapter;
static inline void fun_c5_mac_adapter_guard(uint8_t *buffer)
{
    static const uint8_t guard[4]={0xef,0xbe,0xad,0xde};
    for(unsigned i=0;i<4u;++i){buffer[i]=guard[i];buffer[FUN_C5_MAC_BUFFER_BYTES+i]=guard[i];}
}
static inline int fun_c5_mac_adapter_guard_valid(const uint8_t *buffer)
{
    static const uint8_t guard[4]={0xef,0xbe,0xad,0xde};
    for(unsigned i=0;i<4u;++i)if(buffer[FUN_C5_MAC_BUFFER_BYTES+i]!=guard[i])return 0;
    return 1;
}
/* Stop leaves PHY power/clock ownership with the enclosing source radio
 * lifecycle. A failed quiesce poisons state: never free/reuse buffers then. */
static inline int fun_c5_mac_adapter_stop(fun_c5_mac_adapter *state)
{
    if(!state||!state->delay_us||!state->polls)return FUN_C5_MAC_INVALID;
    for(unsigned queue=0;queue<3u;++queue)fun_c5_mac_tx_disable(queue);
    int result=fun_c5_mac_quiesce(state->polls,state->delay_us);
    state->active=0;if(result){if(!state->poison_reason)state->poison_reason=6;state->poisoned=1;}return result;
}
/* Caller zero-initializes state once, reserves arena in SRAM, and first
 * establishes source PHY clocks/PLL/frontend. No cold PHY or ROM controller
 * is called here. FCS policy is explicit and needs a native receive witness. */
static inline int fun_c5_mac_adapter_start(fun_c5_mac_adapter *state,fun_c5_mac_arena arena,
    enum fun_c5_mac_fcs_mode fcs,unsigned polls,void (*delay_us)(unsigned))
{
    if(!state||state->active||state->poisoned||!polls||!delay_us||
       (fcs!=FUN_C5_MAC_FCS_STRIPPED&&fcs!=FUN_C5_MAC_FCS_PRESERVED))return FUN_C5_MAC_INVALID;
    for(unsigned i=0;i<FUN_C5_MAC_RX_DESCRIPTORS;++i)if(!fun_c5_mac_address(arena,FUN_C5_MAC_PHYSICAL(state->rx+i),12)||
       !fun_c5_mac_address(arena,FUN_C5_MAC_PHYSICAL(state->rx_bytes[i]),FUN_C5_MAC_BUFFER_BYTES+4u))return FUN_C5_MAC_INVALID;
    if(!fun_c5_mac_address(arena,FUN_C5_MAC_PHYSICAL(&state->tx),12)||
       !fun_c5_mac_address(arena,FUN_C5_MAC_PHYSICAL(state->tx_bytes),FUN_C5_MAC_BUFFER_BYTES))return FUN_C5_MAC_INVALID;
    state->arena=arena;state->delay_us=delay_us;state->polls=polls;
    int result=fun_c5_mac_reset(polls);if(result)return result;
    result=fun_c5_mac_rx_pipeline_defaults(0);if(result)return result;
    fun_c5_mac_sniffer_defaults();fun_c5_mac_crypto_raw_bypass();
    for(unsigned i=0;i<FUN_C5_MAC_RX_DESCRIPTORS;++i){
        fun_c5_mac_adapter_guard(state->rx_bytes[i]);
        result=fun_c5_mac_descriptor_init(state->rx+i,arena,FUN_C5_MAC_PHYSICAL(state->rx_bytes[i]),
            FUN_C5_MAC_BUFFER_BYTES,i<FUN_C5_MAC_RX_MASK?FUN_C5_MAC_PHYSICAL(state->rx+i+1u):0);
        if(result)return result;
    }
    result=fun_c5_mac_rx_attach(arena,FUN_C5_MAC_PHYSICAL(state->rx),polls);
    if(result)return result;
    fun_c5_mac_tx_resume();
    state->tx_state=(fun_c5_mac_cck_state){0};state->head=0;state->tail=FUN_C5_MAC_RX_MASK;state->borrowed=0;
    state->fcs=(uint8_t)fcs;state->filter_misc=FUN_C5_MAC_READ(0x600a4098u);state->active=1;return 0;
}
/* Recycle completed span only after observing EOF at its last descriptor.
 * At most DESCRIPTORS-1 nodes, retaining the unconsumed live tail. Oversized chained
 * frames are discarded, not truncated or exposed as successful packets. */
static inline int fun_c5_mac_adapter_recycle(fun_c5_mac_adapter *state,unsigned count)
{
    if(!state||!state->active||state->poisoned||!count||count>FUN_C5_MAC_RX_MASK)return FUN_C5_MAC_INVALID;
    unsigned first=state->head,last=(first+count-1u)&FUN_C5_MAC_RX_MASK;
    for(unsigned n=0;n<count;++n){
        unsigned i=(first+n)&FUN_C5_MAC_RX_MASK;
        if(i==state->tail)return FUN_C5_MAC_INVALID;
        if(!fun_c5_mac_adapter_guard_valid(state->rx_bytes[i])){
            if(!state->poison_reason)state->poison_reason=1;
            state->poisoned=1;fun_c5_mac_adapter_stop(state);return FUN_C5_MAC_RX_INTEGRITY;
        }
    }
    for(unsigned n=0;n<count;++n){
        unsigned i=(first+n)&FUN_C5_MAC_RX_MASK;fun_c5_mac_descriptor *d=state->rx+i;
        fun_c5_mac_adapter_guard(state->rx_bytes[i]);d->flags=FUN_C5_MAC_BUFFER_BYTES;
        d->next=n+1u<count?FUN_C5_MAC_PHYSICAL(state->rx+((i+1u)&FUN_C5_MAC_RX_MASK)):0;
        FUN_C5_MAC_FENCE();d->flags=FUN_C5_MAC_OWNER|FUN_C5_MAC_BUFFER_BYTES|(FUN_C5_MAC_BUFFER_BYTES<<14);
    }
    FUN_C5_MAC_FENCE();state->rx[state->tail].next=FUN_C5_MAC_PHYSICAL(state->rx+first);FUN_C5_MAC_FENCE();
    fun_c5_mac_update(FUN_C5_MAC_RX_CONTROL,0,1u);
    unsigned budget=state->polls;
    while(budget--)if(!(FUN_C5_MAC_READ(FUN_C5_MAC_RX_CONTROL)&1u)){
        state->head=(last+1u)&FUN_C5_MAC_RX_MASK;state->tail=(uint8_t)last;state->borrowed=0;return 0;
    }
    if(!state->poison_reason)state->poison_reason=4;
    state->poisoned=1;fun_c5_mac_adapter_stop(state);return FUN_C5_MAC_TIMEOUT;
}
static inline int fun_c5_mac_adapter_release(fun_c5_mac_adapter *state)
{
    if(!state||!state->active||state->poisoned||!state->borrowed)return FUN_C5_MAC_INVALID;
    return fun_c5_mac_adapter_recycle(state,1);
}
/* 0: waiting,1: native-qualified unprotected frame,2: UNTRUSTED CCMP
 * candidate, negative: rejected/fault. Successful output borrows a DMA buffer
 * until release. Nonzero native status never yields a plaintext packet. */
static inline int fun_c5_mac_adapter_receive(fun_c5_mac_adapter *state,fun_c5_mac_receive_packet *packet)
{
    if(!state||!packet||!state->active||state->poisoned)return FUN_C5_MAC_INVALID;
    if(state->borrowed)return FUN_C5_MAC_BUSY;
    for(unsigned count=1;count<=FUN_C5_MAC_RX_MASK;++count){
        unsigned index=(state->head+count-1u)&FUN_C5_MAC_RX_MASK;if(index==state->tail)break;
        uint32_t flags=state->rx[index].flags;FUN_C5_MAC_FENCE();
        if(flags&FUN_C5_MAC_OWNER)break;
        if(!(flags&FUN_C5_MAC_EOF))continue;
        if(!fun_c5_mac_adapter_guard_valid(state->rx_bytes[index])){
            if(!state->poison_reason)state->poison_reason=1;
            state->poisoned=1;fun_c5_mac_adapter_stop(state);return FUN_C5_MAC_RX_INTEGRITY;
        }
        if(count>1u){++state->rejected;int result=fun_c5_mac_adapter_recycle(state,count);return result?result:FUN_C5_MAC_RX_INTEGRITY;}
        unsigned used;int result=fun_c5_mac_completed(state->rx+index,&used);
        if(result){if(!state->poison_reason)state->poison_reason=3;state->poisoned=1;fun_c5_mac_adapter_stop(state);return result;}
#ifdef FUN_RADIO_CSI_OBSERVE
        state->filter_misc=FUN_C5_MAC_READ(0x600a4098u);
        FUN_RADIO_CSI_OBSERVE(FUN_CSI_C5,state->rx_bytes[index],used,0);
#endif
        result=fun_c5_mac_receive_view(state->rx_bytes[index],used,state->filter_misc,(enum fun_c5_mac_fcs_mode)state->fcs,packet);
        if(result>0){++state->received;state->borrowed=1;return result;}
        ++state->rejected;int recycled=fun_c5_mac_adapter_recycle(state,1);return recycled?recycled:result;
    }
    FUN_C5_MAC_FENCE();
    if(state->rx[state->tail].flags&FUN_C5_MAC_EOF){
        if(!state->poison_reason)state->poison_reason=2;
        state->poisoned=1;fun_c5_mac_adapter_stop(state);return FUN_C5_MAC_RX_INTEGRITY;
    }
    return 0;
}
static inline int fun_c5_mac_adapter_send(fun_c5_mac_adapter *state,const uint8_t *frame,unsigned bytes,
    const fun_c5_mac_cck_config *config,uint32_t now_us,uint32_t timeout_us)
{
    if(!state||!state->active||state->poisoned||!config)return FUN_C5_MAC_INVALID;
    if(state->tx_state.active||state->tx_state.faulted)return FUN_C5_MAC_BUSY;
    int result=fun_c5_mac_cck_prepare(&state->tx,state->arena,FUN_C5_MAC_PHYSICAL(state->tx_bytes),
        state->tx_bytes,FUN_C5_MAC_BUFFER_BYTES,frame,bytes);if(result)return result;
    return fun_c5_mac_cck_submit(&state->tx_state,state->arena,0,FUN_C5_MAC_PHYSICAL(&state->tx),
        &state->tx,state->tx_bytes,config,now_us,timeout_us);
}
static inline int fun_c5_mac_adapter_tx_poll(fun_c5_mac_adapter *state,uint32_t now_us,fun_c5_mac_tx_report *report)
{
    if(!state||!state->active||state->poisoned)return FUN_C5_MAC_INVALID;
    int result=fun_c5_mac_cck_poll(&state->tx_state,now_us,report);
    if(result==1)++state->sent;
    if(result<0){if(!state->poison_reason)state->poison_reason=5;state->poisoned=1;fun_c5_mac_adapter_stop(state);}return result;
}
#endif

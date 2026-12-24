/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Source adaptation of production C5 libpp MAC/DMA register semantics.
 * Full input hashes and adapted functions: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM MAC controller or captured machine code is linked/called.
 * Production-reference behavior; physical C5/ECO2 MAC acceptance is pending.
 */
#ifndef FUN_MODERN_C5_MAC_REGISTERS_H
#define FUN_MODERN_C5_MAC_REGISTERS_H
#include "mac_dma.h"
#ifndef FUN_C5_MAC_READ
#define FUN_C5_MAC_READ(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
#ifndef FUN_C5_MAC_WRITE
#define FUN_C5_MAC_WRITE(address,value) do { \
    *(volatile uint32_t *)(uintptr_t)(address)=(uint32_t)(value); FUN_C5_MAC_FENCE(); \
} while(0)
#endif
#define FUN_C5_MAC_BASE 0x600a4000u
#define FUN_C5_MAC_RX_CONTROL 0x600a4080u
#define FUN_C5_MAC_RX_BASE 0x600a4084u
#define FUN_C5_MAC_RX_NEXT 0x600a4088u
#define FUN_C5_MAC_RX_LAST 0x600a408cu
#define FUN_C5_MAC_RX_END 0x600a40a8u
#define FUN_C5_MAC_RX_SEGMENT 0x600a4c70u
#define FUN_C5_MAC_IRQ_ENABLE 0x600a4c40u
#define FUN_C5_MAC_IRQ_STATUS 0x600a4c48u
#define FUN_C5_MAC_IRQ_CLEAR 0x600a4c4cu
static inline void fun_c5_mac_update(uint32_t address,uint32_t clear,uint32_t set)
{ uint32_t old=FUN_C5_MAC_READ(address);FUN_C5_MAC_WRITE(address,(old&~clear)|set); }
/* Native hal_init waits forever here; source stage always has a finite poll
 * budget. This resets MAC only; caller first owns/enables the PHY/MAC clocks. */
static inline int fun_c5_mac_reset(unsigned polls)
{
    if(!polls)return FUN_C5_MAC_INVALID;
    fun_c5_mac_update(0x600a4ddcu,0,2u);
    while(polls--)if(FUN_C5_MAC_READ(0x600a4ddcu)&1u){
        FUN_C5_MAC_WRITE(FUN_C5_MAC_IRQ_ENABLE,0);
        FUN_C5_MAC_WRITE(FUN_C5_MAC_IRQ_CLEAR,0xffffffffu);return 0;
    }
    return FUN_C5_MAC_TIMEOUT;
}
static inline void fun_c5_mac_rx_stop(void)
{ fun_c5_mac_update(FUN_C5_MAC_RX_CONTROL,0x80000000u,0); }
static inline uint32_t fun_c5_mac_rx_last_address(void)
{ return (FUN_C5_MAC_READ(FUN_C5_MAC_RX_SEGMENT)&0xfff00000u)|
         (FUN_C5_MAC_READ(FUN_C5_MAC_RX_LAST)&0x000fffffu); }
/* Attach only after source PHY and full MAC filter/timing setup. This helper
 * deliberately does not invent missing high-segment initialization. Native
 * get_last_dscr supplies the exact segment mapping checked here. */
static inline int fun_c5_mac_rx_attach(fun_c5_mac_arena arena,uint32_t descriptor,unsigned polls)
{
    if(!polls||!fun_c5_mac_address(arena,descriptor,12))return FUN_C5_MAC_INVALID;
    if((FUN_C5_MAC_READ(FUN_C5_MAC_RX_SEGMENT)&0xfff00000u)!=(descriptor&0xfff00000u))
        return FUN_C5_MAC_BUSY;
    fun_c5_mac_rx_stop();fun_c5_mac_update(0x600a407cu,255u,0);
    /* hal_mac_init reverses hal_mac_deinit's persistent stop request.
     * Resume RX only; retain every TX queue block/retention field. */
    fun_c5_mac_update(0x600a4ca8u,0x1000u,0);
    /* Fresh list: native mac_rxbuf_init writes the base, then hal_mac_rx_enable
     * sets bit31 only. Bit0 is wDev_AppendRxBlocks' append reload: it follows
     * the old last descriptor's next pointer, which after any earlier list
     * (or reset) is stale, so every frame was dropped before DMA. */
    FUN_C5_MAC_WRITE(FUN_C5_MAC_RX_BASE,descriptor);FUN_C5_MAC_FENCE();
    fun_c5_mac_update(FUN_C5_MAC_RX_CONTROL,1u,0x80000000u);
    if((FUN_C5_MAC_READ(FUN_C5_MAC_RX_CONTROL)&0x80000001u)!=0x80000000u)return FUN_C5_MAC_TIMEOUT;
    /* wDev_AppendRxBlocks: when the engine has no next descriptor
     * (hal_mac_rx_read_rxdscrnext()==0) native sets the base again with RX
     * enabled. The enable does not always load it on its own, and a next
     * pointer left from an earlier list in this power session is just as
     * wrong, so require exactly the new head. */
    while(polls--){
        if((FUN_C5_MAC_READ(FUN_C5_MAC_RX_NEXT)&0x000fffffu)==(descriptor&0x000fffffu))return 0;
        FUN_C5_MAC_WRITE(FUN_C5_MAC_RX_BASE,descriptor);FUN_C5_MAC_FENCE();
    }
    fun_c5_mac_rx_stop();return FUN_C5_MAC_TIMEOUT;
}
/* MMIO raw status only: clearing this IRQ never means a frame was ACKed. */
static inline uint32_t fun_c5_mac_events(void) { return FUN_C5_MAC_READ(FUN_C5_MAC_IRQ_STATUS); }
static inline void fun_c5_mac_clear_events(uint32_t observed)
{ FUN_C5_MAC_WRITE(FUN_C5_MAC_IRQ_CLEAR,observed); }
/* Native deinit requests stop then waits for bits13..15 to clear. On timeout
 * caller must retain DMA buffers and all clocks until independent recovery. */
static inline int fun_c5_mac_quiesce(unsigned polls,void (*delay_us)(unsigned))
{
    if(!polls||!delay_us)return FUN_C5_MAC_INVALID;
    fun_c5_mac_rx_stop();FUN_C5_MAC_WRITE(FUN_C5_MAC_IRQ_ENABLE,0);
    fun_c5_mac_update(0x600a4ca8u,0,0x00ff1000u);delay_us(20);
    while(polls--)if(!(FUN_C5_MAC_READ(0x600a4ca8u)&0xe000u)){delay_us(5);return 0;}
    return FUN_C5_MAC_TIMEOUT;
}
static inline int fun_c5_mac_set_station(unsigned slot,const uint8_t address[6])
{
    if(slot>2u||!address||(address[0]&1u))return FUN_C5_MAC_INVALID;
    uint32_t low=(uint32_t)address[0]|((uint32_t)address[1]<<8)|
        ((uint32_t)address[2]<<16)|((uint32_t)address[3]<<24);
    uint32_t high=(uint32_t)address[4]|((uint32_t)address[5]<<8)|0x10000u;
    FUN_C5_MAC_WRITE(0x600a405cu+slot*8u,low);FUN_C5_MAC_WRITE(0x600a4060u+slot*8u,high);return 0;
}

/* Native wDev_AppendRxBlocks, bounded source one-buffer recycle. Caller first
 * releases its borrowed frame and retains a live tail. On timeout the link may
 * have reached DMA: retain both descriptors until quiesce/reset, no rollback. */
static inline int fun_c5_mac_rx_append(fun_c5_mac_arena arena,uint32_t tail_address,
    fun_c5_mac_descriptor *tail,uint32_t item_address,fun_c5_mac_descriptor *item,unsigned polls)
{
    if(!tail||!item||tail==item||tail_address==item_address||!polls||
       ((uintptr_t)tail&3u)||((uintptr_t)item&3u)||tail->next||
       !fun_c5_mac_address(arena,tail_address,12)||!fun_c5_mac_address(arena,item_address,12))
       return FUN_C5_MAC_INVALID;
    unsigned length;int result=fun_c5_mac_completed(item,&length);if(result)return result;
    unsigned capacity=fun_c5_mac_capacity(item->flags);
    if(!fun_c5_mac_address(arena,item->buffer,capacity))return FUN_C5_MAC_INVALID;
    item->next=0;item->flags=capacity|(capacity<<14)|FUN_C5_MAC_OWNER;FUN_C5_MAC_FENCE();
    tail->next=item_address;FUN_C5_MAC_FENCE();fun_c5_mac_update(FUN_C5_MAC_RX_CONTROL,0,1u);
    while(polls--)if(!(FUN_C5_MAC_READ(FUN_C5_MAC_RX_CONTROL)&1u))return 0;
    fun_c5_mac_rx_stop();return FUN_C5_MAC_TIMEOUT;
}

/* Native set_addr/set_bssid and RX policy, with explicit pointer validation.
 * This programs own/BSSID comparators; ACK timing/PA correctness still needs
 * an addressed-unicast RF witness and cannot be inferred from these writes. */
static inline int fun_c5_mac_station_filter(unsigned slot,const uint8_t address[6],const uint8_t *bssid)
{
    if(slot>2u||!address||(address[0]&1u)||(bssid&&(bssid[0]&1u)))return FUN_C5_MAC_INVALID;
    fun_c5_mac_set_station(slot,address);
    uint32_t high=0x600a4004u+slot*8u,filter=0x600a40d8u+slot*4u;
    fun_c5_mac_update(high,0x80000000u,0);
    /* With no BSS the native idle station holds its own address in the BSSID
     * comparator, valid (reference K dump: 600a4000/4004 = own MAC, bit31).
     * Without a valid entry the MAC generates no ACK for frames addressed to
     * it from a cold start; warm starts only worked by inheriting native
     * state. --no-own-bssid (FUN_C5_OWN_BSSID=0) keeps the old empty slot. */
#if !defined(FUN_C5_OWN_BSSID) || FUN_C5_OWN_BSSID
    const uint8_t *compare=bssid?bssid:address;
#else
    const uint8_t *compare=bssid;
#endif
    if(compare){
        uint32_t low=(uint32_t)compare[0]|((uint32_t)compare[1]<<8)|((uint32_t)compare[2]<<16)|((uint32_t)compare[3]<<24);
        FUN_C5_MAC_WRITE(high-4u,low);
        fun_c5_mac_update(high,0xffffu,(uint32_t)compare[4]|((uint32_t)compare[5]<<8));
        fun_c5_mac_update(high,0,0x80000000u);
    }
    fun_c5_mac_update(high,0x40000000u,slot==1u?0x40000000u:0);
#if !defined(FUN_C5_NATIVE_RX_POLICY) || FUN_C5_NATIVE_RX_POLICY
    /* Native station policy (wifi_set_rx_policy codes 1/5/6/7 via
     * hal_mac_rx_set_policy and hal_mac_set_rxq_policy): mode 0 clears
     * filter bits 4/10, bss=1 clears bit6, and the unicast-BSSID check
     * (bits 1 and 8 together) is on only while associated. Slot 3 is the
     * sniffer interface: native station mode never runs hal_sniffer_enable,
     * so it stays at its reset value 0x0001c385, not promiscuous. Without
     * the promiscuous slot, beacons from other BSSs need native's scan mode
     * 2 (bits 4/10), which the shared station never selects explicitly, so
     * it is kept for the whole unassociated state. With the promiscuous slot
     * the MAC accepted about 1% of ACKs addressed to other stations; this
     * gave 0/784 on busy channels 1/11. --no-native-rx-policy restores it. */
    fun_c5_mac_update(filter,0x552u,bssid?0x102u:0x410u);
    if(slot==0u)fun_c5_mac_update(0x600a40e4u,0x0002038fu,0x00000385u);
#else
    fun_c5_mac_update(filter,0x452u,bssid?2u:0);
#endif
    return 0;
}
#endif

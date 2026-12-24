/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of the ESP32-C3 BLE exchange-memory and scheduler
 * register interface. Pinned input hashes and full license: docs/radio-sources.json.
 * Reviewed fields are named explicitly; no ROM controller contexts or calls.
 */
#ifndef FUN_BLE_C3_EM_H
#define FUN_BLE_C3_EM_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "pti.h"
#ifndef FUN_BLE_C3_DMA_FENCE
#if defined(__riscv)
#define FUN_BLE_C3_DMA_FENCE() __asm__ volatile("fence iorw,iorw":::"memory")
#elif defined(__XTENSA__)
#define FUN_BLE_C3_DMA_FENCE() __asm__ volatile("memw":::"memory")
#else
#define FUN_BLE_C3_DMA_FENCE() __asm__ volatile("":::"memory")
#endif
#endif
#define FUN_BLE_C3_EM_BYTES 0x3000u
#define FUN_BLE_C3_EVENT 0x0000u
#define FUN_BLE_C3_CS 0x0400u
#define FUN_BLE_C3_RX 0x1000u
#define FUN_BLE_C3_TX 0x1400u
#define FUN_BLE_C3_PAYLOAD 0x2000u
#define FUN_BLE_C3_RX_BUFFERS 0x2400u
#define FUN_BLE_C3_RX_COUNT 10u
/* Each RX buffer holds a full 255-byte payload, and the engine's RX length
 * limit (0x600312d4) is 255 as on native. With a 64-byte limit a noise sync
 * whose header claims a long payload left the event open for good
 * (raw interrupt bit 8). Native spaces its buffers 276 bytes. */
#define FUN_BLE_C3_RX_CAPACITY 0x120u
#define FUN_BLE_C3_RX_LIMIT 255u
/* The engine writes each received PDU through its own exchange-memory bank:
 * banks 17..26 (0x60031248..), logical 0x7400+0x400*n, enable 0x600312c4
 * bits 17..26, as a receiving native controller maps them. Without these
 * banks no RX descriptor completes and the RX window never ends. A window
 * ends at the next bank's logical base, so bank 27 must hold 0x9c00 (no
 * memory, as native): with it unset, a PDU into the last window hung the
 * event for good (raw interrupt bit 8). */
#define FUN_BLE_C3_RX_WINDOW 0x7400u
#define FUN_BLE_C3_RX_BANK0 17u
#define FUN_BLE_C3_RX_END_BANK (FUN_BLE_C3_RX_BANK0+FUN_BLE_C3_RX_COUNT)
static inline uint16_t fun_ble_c3_rx_logical(unsigned index)
{ return (uint16_t)(FUN_BLE_C3_RX_WINDOW+0x400u*index); }
/* Logical banks are independently mapped; CPU storage is private, never the
 * resident ROM controller heap. Keep storage alive until reset has completed. */
typedef struct {
    uint8_t bytes[FUN_BLE_C3_EM_BYTES];
} fun_ble_c3_em __attribute__((aligned(1024)));
typedef struct {
    uint32_t banks[8],rx_banks[FUN_BLE_C3_RX_COUNT+1u],enable0,enable1,clock,reset,bt_power,bt_isolation;
    unsigned mapped,enabled;
    fun_ble_c3_pti_state pti;
} fun_ble_c3_core;
typedef struct { uint32_t halfslot; uint16_t half_us; } fun_ble_c3_clock;
static inline uint16_t fun_ble_c3_le16(const volatile uint8_t *p)
{ return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static inline void fun_ble_c3_put16(volatile uint8_t *p,uint16_t value)
{ p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8); }
static inline int fun_ble_c3_em_bank(unsigned bank,uint32_t *logical,uint32_t *bytes)
{
    static const uint16_t base[8]={0,0x400,0xc00,0x1000,0x1400,0x1c00,0x2000,0x2400};
    static const uint16_t size[8]={0x400,0x800,0x400,0x400,0x800,0x400,0x400,0x800};
    if(bank>=8 || !logical || !bytes)return -1;
    *logical=base[bank];*bytes=size[bank];return 0;
}
#if defined(ESP32FUN_ESP32S3)
#define FUN_BLE_C3_EM_RAM_END 0x3fd00000u
#else
#define FUN_BLE_C3_EM_RAM_END 0x3fce0000u
#endif
static inline int fun_ble_c3_em_encode(unsigned bank,uintptr_t physical,uint32_t *encoded)
{
    uint32_t logical,bytes;
    if(!encoded || fun_ble_c3_em_bank(bank,&logical,&bytes) || (physical&3u) ||
       physical<0x3fc80000u || physical>FUN_BLE_C3_EM_RAM_END-bytes)return -1;
    *encoded=(logical<<16)|((uint32_t)(physical-0x3fc00000u)>>2);return 0;
}
static inline int fun_ble_c3_em_map(fun_ble_c3_core *state,fun_ble_c3_em *memory,
                                  uintptr_t physical)
{
    if(!state || !memory || state->mapped || (physical&1023u) ||
       physical<0x3fc80000u || physical>FUN_BLE_C3_EM_RAM_END-FUN_BLE_C3_EM_BYTES)return -1;
    uint32_t values[8],rx_values[FUN_BLE_C3_RX_COUNT];
    for(unsigned n=0;n<FUN_BLE_C3_RX_COUNT;++n)
        rx_values[n]=((uint32_t)fun_ble_c3_rx_logical(n)<<16)|
            ((uint32_t)(physical+FUN_BLE_C3_RX_BUFFERS+n*FUN_BLE_C3_RX_CAPACITY-0x3fc00000u)>>2);
    for(unsigned bank=0;bank<8;++bank){
        uint32_t logical,bytes;
        if(fun_ble_c3_em_bank(bank,&logical,&bytes) ||
           fun_ble_c3_em_encode(bank,physical+logical,&values[bank]))return -1;
    }
    memset(memory,0,sizeof(*memory));
    state->enable0=FUN_BLE_C3_READ32(0x600312c4u);
    state->enable1=FUN_BLE_C3_READ32(0x600312c8u);
    for(unsigned bank=0;bank<8;++bank){
        uintptr_t address=0x60031204u+4u*bank;
        state->banks[bank]=FUN_BLE_C3_READ32(address);
        FUN_BLE_C3_WRITE32(address,values[bank]);
    }
    for(unsigned n=0;n<FUN_BLE_C3_RX_COUNT;++n){
        uintptr_t address=0x60031204u+4u*(FUN_BLE_C3_RX_BANK0+n);
        state->rx_banks[n]=FUN_BLE_C3_READ32(address);
        FUN_BLE_C3_WRITE32(address,rx_values[n]);
    }
    state->rx_banks[FUN_BLE_C3_RX_COUNT]=FUN_BLE_C3_READ32(0x60031204u+4u*FUN_BLE_C3_RX_END_BANK);
    FUN_BLE_C3_WRITE32(0x60031204u+4u*FUN_BLE_C3_RX_END_BANK,
        (uint32_t)fun_ble_c3_rx_logical(FUN_BLE_C3_RX_COUNT)<<16);
    /* Mapping address and bank enable are separate. C3 emi.o enables each
     * allocated bank in C4/C8; address readback alone does not enable DMA. */
    FUN_BLE_C3_DMA_FENCE();
    FUN_BLE_C3_WRITE32(0x600312c4u,0xffu|(((1u<<FUN_BLE_C3_RX_COUNT)-1u)<<FUN_BLE_C3_RX_BANK0));
    FUN_BLE_C3_WRITE32(0x600312c8u,0u);
    state->mapped=1;return 0;
}
static inline void fun_ble_c3_em_prepare(fun_ble_c3_em *memory)
{
    memset(memory,0,sizeof(*memory));
    for(unsigned slot=0;slot<16;++slot)
        fun_ble_c3_put16(memory->bytes+16u*slot,0x18u); /* scheduler free state3 */
    /* r_rf_em_init: RF interface points at this unwhitened40-byte table. */
    for(unsigned channel=0;channel<40u;++channel)memory->bytes[0x100u+channel]=(uint8_t)(channel*2u);
    for(unsigned context=0;context<12;++context)
        fun_ble_c3_put16(memory->bytes+FUN_BLE_C3_CS+context*90u+2u,(uint16_t)context);
    for(unsigned n=0;n<FUN_BLE_C3_RX_COUNT;++n){
        uint8_t *rx=memory->bytes+FUN_BLE_C3_RX+20u*n;
        fun_ble_c3_put16(rx,(uint16_t)(FUN_BLE_C3_RX+20u*((n+1u)%FUN_BLE_C3_RX_COUNT)));
        fun_ble_c3_put16(rx+2u,0x8000u);
        fun_ble_c3_put16(rx+18u,fun_ble_c3_rx_logical(n));
    }
}
/* Fields from r_rwip_time_get: counter is in 312.5us half-slots, fine in
 * half-microseconds. It must be correlated with LL microsecond time by caller. */
static inline int fun_ble_c3_clock_get(fun_ble_c3_clock *out,unsigned polls)
{
    if(!out || !polls)return -1;
    fun_ble_c3_update(0x6003101cu,0xffffffffu,0x80000000u);
    while(polls--){
        uint32_t clock=FUN_BLE_C3_READ32(0x6003101cu);
        if(!(clock&0x80000000u)){
            uint32_t fine=FUN_BLE_C3_READ32(0x60031020u);
            if(fine>624u)return -2;
            out->halfslot=clock&0x0fffffffu;out->half_us=(uint16_t)(624u-fine);return 0;
        }
    }
    return -3;
}
/* Build one scheduler event. Commit/doorbell is separate so no partially
 * written descriptor can become hardware-owned. Duration is in half-us. */
static inline int fun_ble_c3_event_prepare(fun_ble_c3_em *memory,unsigned slot,
    unsigned context,fun_ble_c3_clock when,unsigned duration_half_us,unsigned priority)
{
    if(!memory || slot>=16u || context>=12u || when.halfslot>0xfffffffu ||
       when.half_us>624u || !duration_half_us || duration_half_us>0x7fff000u ||priority>31u)return -1;
    uint8_t *event=memory->bytes+slot*16u;
    unsigned status=(fun_ble_c3_le16(event)>>3)&7u;
    if(status==1u || status==2u)return -2;
    uint32_t duration=duration_half_us<0x8000u?(duration_half_us+1u)/2u:
        ((duration_half_us+625u)/625u)|0x8000u;
    if(duration>0xffffu)return -1;
    fun_ble_c3_put16(event+2u,(uint16_t)when.halfslot);
    fun_ble_c3_put16(event+4u,(uint16_t)(when.halfslot>>16));
    fun_ble_c3_put16(event+6u,(uint16_t)(624u-when.half_us));
    fun_ble_c3_put16(event+8u,(uint16_t)((FUN_BLE_C3_CS+90u*context)/2u));
    fun_ble_c3_put16(event+10u,(uint16_t)duration);
    fun_ble_c3_put16(event+12u,(uint16_t)(priority|(priority<<8)));
    fun_ble_c3_put16(event+14u,0x0f00u);
    fun_ble_c3_put16(event,(uint16_t)((priority<<11)|2u));return 0;
}
static inline int fun_ble_c3_event_commit(fun_ble_c3_core *state,unsigned slot)
{
    if(!state || !state->mapped || !state->enabled || slot>=16u)return -1;
    FUN_BLE_C3_DMA_FENCE(); /* publish all SRAM descriptor/payload stores first */
    FUN_BLE_C3_WRITE32(0x60031100u,0x80000000u|slot);return 0;
}
/* BLE channel index to carrier MHz (Core spec Vol 6 Part B 1.4.1): 37/38/39
 * are 2402/2426/2480, data channels 0-10 are 2404-2424 and 11-36 2428-2478.
 * The engine does not retune by itself on this source path: the caller
 * programs the RF PLL to this carrier before each event (Oct 30, Lime). */
static inline unsigned fun_ble_c3_channel_mhz(unsigned channel)
{
    if(channel==37u)return 2402u;
    if(channel==38u)return 2426u;
    if(channel==39u)return 2480u;
    if(channel<=10u)return 2404u+2u*channel;
    if(channel<=36u)return 2428u+2u*(channel-11u);
    return 0;
}
/* Scannable ADV_IND: the scan response is a second TX descriptor linked from
 * the advertising descriptor's next field (+0), header SCAN_RSP (4) with
 * TxAdd copied from the ADV header, length 6+data (the engine inserts AdvA
 * from CS as for the ADV PDU), data
 * at PAYLOAD+0x40. Call after fun_ble_c3_adv_prepare to
 * set ScanRspData. Unverified layout:
 * PLAN 3.1 checks it against an SDK active scanner. adv_prepare links an
 * empty one for every ADV_IND: a SCAN_REQ with no SCAN_RSP descriptor leaves
 * the event in state 2 for good. */
#define FUN_BLE_C3_SCAN_RSP_TX (FUN_BLE_C3_TX+16u)
#define FUN_BLE_C3_SCAN_RSP_DATA (FUN_BLE_C3_PAYLOAD+0x40u)
static inline int fun_ble_c3_adv_scan_response(fun_ble_c3_em *memory,const uint8_t *data,unsigned bytes)
{
    if(!memory || (bytes && !data) || bytes>31u)return -1;
    uint8_t *tx=memory->bytes+FUN_BLE_C3_TX,*rsp=memory->bytes+FUN_BLE_C3_SCAN_RSP_TX;
    memset(rsp,0,14u);
    /* TxAdd (bit6) follows the ADV PDU: the scanner matches AdvA and its type. */
    fun_ble_c3_put16(rsp+2u,(uint16_t)(0x04u|(tx[2]&0x40u)|((6u+bytes)<<8)));
    fun_ble_c3_put16(rsp+4u,bytes?FUN_BLE_C3_SCAN_RSP_DATA:0u);
    if(bytes)memcpy(memory->bytes+FUN_BLE_C3_SCAN_RSP_DATA,data,bytes);
    fun_ble_c3_put16(tx,FUN_BLE_C3_SCAN_RSP_TX);
    return 0;
}
/* Legacy advertising format4 inserts AdvA from CS. PDU type ADV_IND (0) or
 * ADV_NONCONN_IND (2, no SCAN_REQ/CONNECT_IND window after the TX). Source descriptor payload
 * contains AdvData only; hardware computes advertising CRC and whitening.
 * channel map bits5..7 select exactly one legacy channel (not a data channel).
 * This builder makes no claim that RF timing/calibration is operational. */
static inline int fun_ble_c3_adv_prepare(fun_ble_c3_em *memory,const uint8_t *pdu,
                                       unsigned bytes,unsigned channel)
{
    if(!memory || !pdu || bytes<8u || bytes>39u || channel<37u || channel>39u ||
       pdu[1]!=bytes-2u || ((pdu[0]&0x3fu)!=0u && (pdu[0]&0x3fu)!=2u))return -1;
    uint8_t *cs=memory->bytes+FUN_BLE_C3_CS,*tx=memory->bytes+FUN_BLE_C3_TX;
    memset(cs,0,90u);memset(tx,0,14u);
    fun_ble_c3_put16(cs,0x404u); /* format4 plus actual ROM legacy-ADV flag bit10 */
    fun_ble_c3_put16(cs+2u,(uint16_t)(0x800u|(pdu[0]&0x40u?0x80u:0u)));
    memcpy(cs+6u,pdu+2u,6u);
    fun_ble_c3_put16(cs+12u,0xbed6u);fun_ble_c3_put16(cs+14u,0x8e89u);
    fun_ble_c3_put16(cs+16u,0x5555u);fun_ble_c3_put16(cs+18u,0x55u);
    fun_ble_c3_put16(cs+22u,0x8027u);
    fun_ble_c3_put16(cs+28u,FUN_BLE_C3_TX);
    fun_ble_c3_put16(cs+32u,8u);
    fun_ble_c3_put16(cs+38u,(uint16_t)(1u<<(channel-37u+5u)));
    fun_ble_c3_put16(tx+2u,fun_ble_c3_le16(pdu));
    fun_ble_c3_put16(tx+4u,bytes>8u?FUN_BLE_C3_PAYLOAD:0u);
    if(bytes>8u)memcpy(memory->bytes+FUN_BLE_C3_PAYLOAD,pdu+8u,bytes-8u);
    if((pdu[0]&0x3fu)==0u)return fun_ble_c3_adv_scan_response(memory,NULL,0);
    return 0;
}
/* A hardware descriptor is complete only when both independent ownership
 * fields agree. Status errors remain raw; +e is a resolving-list pointer,
 * never treated as timestamp or RSSI. */
static inline int fun_ble_c3_rx_copy(fun_ble_c3_em *memory,unsigned index,
    unsigned context,uint8_t *pdu,unsigned capacity,uint16_t *status)
{
    if(!memory || index>=FUN_BLE_C3_RX_COUNT || context>=12u || !pdu || !status)return -1;
    uint8_t *rx=memory->bytes+FUN_BLE_C3_RX+20u*index;
    uint16_t next=fun_ble_c3_le16(rx),flags=fun_ble_c3_le16(rx+2u);
    if(!(next&0x8000u) || (flags&0x8000u))return 0;
    if((fun_ble_c3_le16(rx+12u)>>11)!=context)return -2;
    *status=flags;
    if(flags&0x403du)return -3;
    unsigned bytes=rx[5]+2u,logical=fun_ble_c3_le16(rx+18u);
    if(bytes>capacity || bytes>FUN_BLE_C3_RX_CAPACITY+2u ||
       logical!=fun_ble_c3_rx_logical(index))return -4;
    FUN_BLE_C3_DMA_FENCE(); /* acquire payload after hardware completed ownership */
    memcpy(pdu,rx+4u,2u);memcpy(pdu+2u,memory->bytes+FUN_BLE_C3_RX_BUFFERS+index*FUN_BLE_C3_RX_CAPACITY,bytes-2u);
    return (int)bytes;
}
static inline int fun_ble_c3_rx_release(fun_ble_c3_em *memory,unsigned index)
{
    if(!memory || index>=FUN_BLE_C3_RX_COUNT)return -1;
    uint8_t *rx=memory->bytes+FUN_BLE_C3_RX+20u*index;
    fun_ble_c3_put16(rx+2u,0x8000u);
    FUN_BLE_C3_DMA_FENCE();
    fun_ble_c3_put16(rx,(uint16_t)(fun_ble_c3_le16(rx)&0x7fffu));
    FUN_BLE_C3_DMA_FENCE();return 0;
}
#endif

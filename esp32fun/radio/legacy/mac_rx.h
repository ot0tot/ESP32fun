/*
MIT License

Copyright (c) 2023 "The esp32-open-mac project"

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
/* SPDX-License-Identifier: MIT AND Apache-2.0 */
/* C3 receive-only descriptor adaptation of openMAC 20ce43d, with C3 DMA
 * register/segment fields independently recovered from pinned libpp.a hal_mac.o.
 * No TX queue, automatic ACK, binary library or runtime wrapper is used.
 * Source/ELF/license hashes are recorded in docs/radio-sources.json.
 */
#ifndef FUN_C3_MAC_RX_H
#define FUN_C3_MAC_RX_H
#include "power.h"
#include <stdint.h>
#include <stddef.h>
#ifdef ESP32FUN_ESP32C3
#ifndef LEGACY_MAC_FENCE
#define LEGACY_MAC_FENCE() __asm__ volatile("fence iorw, iorw" ::: "memory")
#endif
typedef struct {volatile uint32_t flags;uint32_t buffer,next;} legacy_c3_rx_descriptor;
_Static_assert(sizeof(legacy_c3_rx_descriptor)==12,"C3 MAC descriptor ABI");
static inline int legacy_c3_rx_dma_address(uint32_t address,unsigned bytes)
{
    return !(address&3u)&&address>=0x3fc80000u&&address<0x3fce0000u&&bytes<=0x3fce0000u-address;
}
static inline int legacy_c3_rx_descriptor_init(legacy_c3_rx_descriptor *d,uint32_t buffer,
                                            unsigned capacity,uint32_t next)
{
    if(!d||((uintptr_t)d&3u)||!capacity||capacity>4095u||
       !legacy_c3_rx_dma_address(buffer,capacity)||(next&&!legacy_c3_rx_dma_address(next,12)))return -2;
    d->flags=0;d->buffer=buffer;d->next=next;LEGACY_MAC_FENCE();
    d->flags=capacity|(capacity<<12)|0x80000000u;LEGACY_MAC_FENCE();return 0;
}
static inline void legacy_c3_mac_rx_stop(void)
{
    fun_c3_radio_update(0x60033084u,0x80000000u,0);
}
static inline int legacy_c3_mac_rx_attach_mode(uint32_t descriptor,unsigned polls,unsigned reset)
{
    if(!legacy_c3_rx_dma_address(descriptor,12)||!polls)return -2;
    legacy_c3_mac_rx_stop();
    if(reset){
        if(LEGACY_READ(C3_RADIO_RESET_REG)&4u)return -3;
        fun_c3_radio_update(C3_RADIO_RESET_REG,4u,4u);Delay_Us(2);
        fun_c3_radio_update(C3_RADIO_RESET_REG,4u,0);Delay_Us(2);
    }
    fun_c3_radio_update(0x60026014u,64u,64u); /* Physically qualified C3 MAC clock */
    /* C3 MAC SRAM descriptor/buffer high-address segments (mac_rxbuf_init). */
    fun_c3_radio_update(0x60033c5cu,0xfffffu,0xe0000u);
    fun_c3_radio_update(0x60033c60u,0xfffffu,0x80000u);
    fun_c3_radio_update(0x60033c64u,0xfff00000u,0x3fc00000u);
    fun_c3_radio_update(0x60033080u,255u,0);
    fun_c3_radio_update(0x60033ca0u,0x00ff1000u,0);
    /* Source hal_sniffer_enable: accept unmatched management/data frames.
     * This filter stage was absent in the initial zero-frame control. */
    fun_c3_radio_update(0x600330e4u,0x800fu,0x8000u);
    fun_c3_radio_update(0x600330e4u,0xe0u,0xe0u);
    /* Polling only, no CPU IRQ and no station-beacon filtering/automatic ACK. */
    LEGACY_WRITE(0x60033c34u,4u);LEGACY_WRITE(0x60033c38u,0);LEGACY_WRITE(0x60033c24u,0);
    fun_c3_radio_update(0x600330a0u,7u,0);
    fun_c3_radio_update(0x60033064u,1u<<16,0);
    fun_c3_radio_update(0x6003306cu,1u<<16,0);
    fun_c3_radio_update(0x60033c00u,0xf0u,0);
    LEGACY_WRITE(0x60033088u,descriptor);LEGACY_MAC_FENCE();
    fun_c3_radio_update(0x60033084u,0x80000000u,0x80000000u);
    fun_c3_radio_update(0x60033084u,1u,1u);
    while(polls--)if(!(LEGACY_READ(0x60033084u)&1u))return 0;
    legacy_c3_mac_rx_stop();return -1;
}
static inline int legacy_c3_mac_rx_start(uint32_t descriptor,unsigned polls)
{ return legacy_c3_mac_rx_attach_mode(descriptor,polls,1); }
/* Shared-MAC duplex startup must preserve the already initialized TX engine. */
static inline int legacy_c3_mac_rx_attach(uint32_t descriptor,unsigned polls)
{ return legacy_c3_mac_rx_attach_mode(descriptor,polls,0); }
/* Source reconstruction of wDev_AppendRxBlocks (S3 ROM40040a08, with C3-owned DMA addresses):
 * preserve a linear queue with one unfilled tail, rearm EOF/length/owner,
 * append to the old tail, then request bounded descriptor reload. No ROM
 * queue global or callback is called. Software must consume the old head
 * before invoking this helper; it must never recycle the live tail. */
static inline int legacy_c3_mac_rx_append(legacy_c3_rx_descriptor *old_tail,
                                       legacy_c3_rx_descriptor *item,unsigned polls)
{
    if(!old_tail||!item||old_tail==item||!polls||old_tail->next||
       ((uintptr_t)item&3u)||((uintptr_t)old_tail&3u))return -2;
    uint32_t capacity=item->flags&4095u;
    if(!capacity||!(item->flags&0x40000000u)||
       !legacy_c3_rx_dma_address(item->buffer,capacity))return -2;
    item->next=0;item->flags=capacity|(capacity<<12)|0x80000000u;LEGACY_MAC_FENCE();
    old_tail->next=(uint32_t)(uintptr_t)item;LEGACY_MAC_FENCE();
    fun_c3_radio_update(0x60033084u,1u,1u);
    while(polls--)if(!(LEGACY_READ(0x60033084u)&1u))return 0;
    return -1;
}
static inline uint32_t legacy_c3_rx_crc32(const uint8_t *bytes,unsigned length)
{
    uint32_t crc=0xffffffffu;
    for(unsigned i=0;i<length;++i){
        crc^=bytes[i];
        for(unsigned b=0;b<8;++b)crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);
    }
    return ~crc;
}
/* Metadata prefix is deliberately not guessed. Search bounded aligned
 * prefixes, accepting a frame only with independently checked IEEE FCS. */
static inline int legacy_c3_rx_find_frame(const uint8_t *buffer,unsigned bytes)
{
    if(!buffer||bytes<28||bytes>4095)return -1;
    uint32_t fcs=(uint32_t)buffer[bytes-4]|(uint32_t)buffer[bytes-3]<<8|
                 (uint32_t)buffer[bytes-2]<<16|(uint32_t)buffer[bytes-1]<<24;
    for(unsigned offset=0;offset<=96&&offset+28<=bytes;offset+=4)
        if(!(buffer[offset]&3u)&&legacy_c3_rx_crc32(buffer+offset,bytes-offset-4)==fcs)return (int)offset;
    return -1;
}
#endif
#endif

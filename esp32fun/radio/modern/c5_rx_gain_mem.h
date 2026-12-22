/* SPDX-License-Identifier: MIT */
/* Typed C5 2.4 GHz RX gain-RAM entry and write port. Field layout checked
 * against all 84 entries the native PHY writes (phy_write_gain_mem wrap,
 * 2026-10-29): constant 7 in bits 61:59, nothing above bit 69, DC trims near
 * 256. The port is phy_write_gain_mem: data 0848/084c/0850, then 0844 =
 * (old & 0xfff00000) | 0x80000 | index<<11. Values are source-chosen fields;
 * no native table words are replayed. IQ fields' meaning is not established. */
#ifndef FUN_C5_RX_GAIN_MEM_H
#define FUN_C5_RX_GAIN_MEM_H
#include <stdint.h>
#ifndef FUN_C5_GAIN_READ
#define FUN_C5_GAIN_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif
#ifndef FUN_C5_GAIN_WRITE
#define FUN_C5_GAIN_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(v))
#endif
typedef struct {uint16_t iq7,iq6,fine_q,coarse_q,fine_i,coarse_i;uint8_t bb,vga,rf;} fun_c5_rx_gain_entry;
/* Pack into three little-endian words; reject fields that do not fit. */
static inline int fun_c5_rx_gain_pack(const fun_c5_rx_gain_entry *e,uint32_t w[3])
{
    if(!e||!w||e->iq7>127u||e->iq6>63u||e->fine_q>511u||e->coarse_q>511u||e->fine_i>511u||
       e->coarse_i>511u||e->bb>127u||e->vga>7u||e->rf>63u)return -2;
    uint64_t v=(uint64_t)e->iq7|((uint64_t)e->iq6<<7)|((uint64_t)e->fine_q<<13)|((uint64_t)e->coarse_q<<22)|
        ((uint64_t)e->fine_i<<31)|((uint64_t)e->coarse_i<<40)|((uint64_t)e->bb<<49)|((uint64_t)e->vga<<56)|(7ull<<59);
    w[0]=(uint32_t)v;w[1]=(uint32_t)(v>>32);w[2]=e->rf;
    return 0;
}
/* Write entries first..first+count-1 with one entry. Gain RAM has no read
 * port; the caller owns RX (stopped or about to start) and the port words. */
static inline int fun_c5_rx_gain_fill(const fun_c5_rx_gain_entry *e,unsigned first,unsigned count)
{
    uint32_t w[3];int r=fun_c5_rx_gain_pack(e,w);
    if(r||first+count>90u)return r?r:-2;
    for(unsigned n=first;n<first+count;n++){
        FUN_C5_GAIN_WRITE(0x600a0848u,w[0]);FUN_C5_GAIN_WRITE(0x600a084cu,w[1]);FUN_C5_GAIN_WRITE(0x600a0850u,w[2]);
        FUN_C5_GAIN_WRITE(0x600a0844u,(FUN_C5_GAIN_READ(0x600a0844u)&0xfff00000u)|0x80000u|(n<<11));
    }
    return 0;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Source adaptation of production C5 libpp MAC/DMA register semantics.
 * Full input hashes and adapted functions: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM MAC controller or captured machine code is linked/called.
 * Production-reference behavior; physical C5/ECO2 MAC acceptance is pending.
 */
#ifndef FUN_MODERN_C5_MAC_DMA_H
#define FUN_MODERN_C5_MAC_DMA_H
#include <stdint.h>
#include <stddef.h>
#ifndef FUN_C5_MAC_FENCE
#if defined(__riscv)
#define FUN_C5_MAC_FENCE() __asm__ volatile("fence iorw, iorw" ::: "memory")
#else
#define FUN_C5_MAC_FENCE() __asm__ volatile("" ::: "memory")
#endif
#endif
#define FUN_C5_MAC_INVALID (-2)
#define FUN_C5_MAC_BUSY (-3)
#define FUN_C5_MAC_TIMEOUT (-1)
#define FUN_C5_MAC_OWNER 0x80000000u
#define FUN_C5_MAC_EOF 0x40000000u
#define FUN_C5_MAC_LENGTH_MASK 0x3fffu
/* Native wDev_Rxbuf_Init allocates n*12 bytes and initializes two14-bit
 * lengths. This ABI must not use the C3/S3 two12-bit descriptor helpers. */
typedef struct { volatile uint32_t flags; uint32_t buffer,next; } fun_c5_mac_descriptor;
_Static_assert(sizeof(fun_c5_mac_descriptor)==12,"C5 MAC descriptor ABI");
/* Restrict every transfer to one caller-reserved physical SRAM arena. The
 * linker/hardware harness supplies bounds, never heap/flash/ROM pointers. */
typedef struct { uint32_t first,end; } fun_c5_mac_arena;
static inline int fun_c5_mac_address(fun_c5_mac_arena arena,uint32_t address,unsigned bytes)
{
    return arena.first<arena.end && !((arena.first^(arena.end-1u))&0xfff00000u) && !(address&3u) && address>=arena.first &&
        address<arena.end && bytes && bytes<=arena.end-address;
}
static inline int fun_c5_mac_descriptor_init(fun_c5_mac_descriptor *d,fun_c5_mac_arena arena,
    uint32_t buffer,unsigned capacity,uint32_t next)
{
    if(!d||((uintptr_t)d&3u)||!capacity||capacity>FUN_C5_MAC_LENGTH_MASK||
       !fun_c5_mac_address(arena,buffer,capacity)||
       (next&&!fun_c5_mac_address(arena,next,12)))return FUN_C5_MAC_INVALID;
    d->flags=0;d->buffer=buffer;d->next=next;FUN_C5_MAC_FENCE();
    d->flags=FUN_C5_MAC_OWNER|capacity|(capacity<<14);FUN_C5_MAC_FENCE();return 0;
}
static inline unsigned fun_c5_mac_capacity(uint32_t flags) { return flags&0x3fffu; }
static inline unsigned fun_c5_mac_length(uint32_t flags) { return (flags>>14)&0x3fffu; }
/* Native wdevProcessRxSucDataAll consumes EOF30, not owner31 clearance.
 * Do not import generic DMA owner semantics: record owner separately if needed.
 * Fence after observing EOF before reading the published payload. */
static inline int fun_c5_mac_completed(const fun_c5_mac_descriptor *d,unsigned *length)
{
    if(!d||!length)return FUN_C5_MAC_INVALID;
    uint32_t flags=d->flags;FUN_C5_MAC_FENCE();
    if(!(flags&FUN_C5_MAC_EOF))return FUN_C5_MAC_BUSY;
    unsigned n=fun_c5_mac_length(flags),cap=fun_c5_mac_capacity(flags);
    if(!n||n>cap)return FUN_C5_MAC_INVALID;
    *length=n;return 0;
}
#endif

/*
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* SPDX-License-Identifier: MIT */
#include "targets/boot_sram.h"
#if FUN_USE_INTERRUPTS
#include "fun_interrupts.h"
#endif
#ifndef FUN_SRAM_READ_WORD
#define FUN_SRAM_READ_WORD(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SRAM_WRITE_WORD(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(v))
#endif
#ifndef FUN_SRAM_BARRIER
#if defined(__XTENSA__)
#define FUN_SRAM_BARRIER() __asm__ volatile("memw":::"memory")
#else
#define FUN_SRAM_BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#endif
#endif
static uint32_t busy;
static int take(uint32_t *budget,uint32_t n)
{if(*budget<n)return FUN_RUNTIME_TIMEOUT;*budget-=n;return 0;}
#ifdef ESP32FUN_ESP32P4
#include "targets/boot_sram_p4.h"
#ifndef FUN_SRAM_READ_REG
#define FUN_SRAM_READ_REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SRAM_WRITE_REG(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(v))
#endif
#ifndef FUN_SRAM_IRQ_ENABLED
static uint32_t irq_enabled(void)
{uint32_t m;__asm__ volatile("csrr %0,mstatus":"=r"(m));return m&8u;}
#define FUN_SRAM_IRQ_ENABLED() irq_enabled()
#endif
static uint32_t active,pending,saved[4];
static int main_only(uint32_t *budget)
{
    if(FUN_SRAM_IRQ_ENABLED())return FUN_RUNTIME_BUSY;
    if(take(budget,1))return FUN_RUNTIME_TIMEOUT;
    if(FUN_SRAM_READ_REG(FUN_SRAM_CORE1_CLK)&FUN_SRAM_CORE1_MASK)return FUN_RUNTIME_BUSY;
    return 0;
}
static int acquire(uint32_t *budget)
{
    if(take(budget,6))return FUN_RUNTIME_TIMEOUT;
    uint32_t ctrl=FUN_SRAM_READ_REG(FUN_SRAM_CTRL);
    if((ctrl&FUN_SRAM_OPS) || (FUN_SRAM_READ_REG(FUN_SRAM_LOCK)&3u))return FUN_RUNTIME_BUSY;
    saved[0]=ctrl;saved[1]=FUN_SRAM_READ_REG(FUN_SRAM_MAP);
    saved[2]=FUN_SRAM_READ_REG(FUN_SRAM_ADDR);saved[3]=FUN_SRAM_READ_REG(FUN_SRAM_SIZE);
    if((FUN_SRAM_READ_REG(FUN_SRAM_CTRL)&~FUN_SRAM_DONE)!=(ctrl&~FUN_SRAM_DONE))return FUN_RUNTIME_BUSY;
    active=1;return 0;
}
static int wait_done(uint32_t *budget)
{
    while(pending){
        if(take(budget,1))return FUN_RUNTIME_TIMEOUT;
        uint32_t value=FUN_SRAM_READ_REG(FUN_SRAM_CTRL);
        if(!(value&FUN_SRAM_OPS) && (value&FUN_SRAM_DONE))pending=0;
    }
    return 0;
}
static int restore(uint32_t *budget)
{
    if(take(budget,4))return FUN_RUNTIME_TIMEOUT;
    FUN_SRAM_WRITE_REG(FUN_SRAM_ADDR,saved[2]);FUN_SRAM_WRITE_REG(FUN_SRAM_SIZE,saved[3]);
    FUN_SRAM_WRITE_REG(FUN_SRAM_MAP,saved[1]);
    FUN_SRAM_WRITE_REG(FUN_SRAM_CTRL,saved[0]&~(FUN_SRAM_OPS|FUN_SRAM_DONE));
    FUN_SRAM_BARRIER();active=0;return 0;
}
static int operation(uint32_t op,uint32_t map,uint32_t address,uint32_t n,uint32_t *budget)
{
    if(take(budget,4))return FUN_RUNTIME_TIMEOUT;
    uint32_t begin=address&~(FUN_SRAM_ALIGN-1u),end=(address+n+FUN_SRAM_ALIGN-1u)&~(FUN_SRAM_ALIGN-1u);
    FUN_SRAM_WRITE_REG(FUN_SRAM_MAP,map);FUN_SRAM_WRITE_REG(FUN_SRAM_ADDR,begin);
    FUN_SRAM_WRITE_REG(FUN_SRAM_SIZE,end-begin);FUN_SRAM_BARRIER();
    pending=1;FUN_SRAM_WRITE_REG(FUN_SRAM_CTRL,(saved[0]&~(FUN_SRAM_OPS|FUN_SRAM_DONE))|op);
    FUN_SRAM_BARRIER();return wait_done(budget);
}
#endif
int fun_boot_sram_sync(uint32_t *budget)
{
    if(!budget)return FUN_RUNTIME_INVALID;
    if(busy)return FUN_RUNTIME_BUSY;
#ifdef ESP32FUN_ESP32P4
    if(!active)return 0;
    int r=main_only(budget);if(r)return r;
    busy=1;r=wait_done(budget);if(!r)r=restore(budget);busy=0;return r;
#else
    return 0;
#endif
}
int fun_boot_sram_write(void *unused,uint32_t address,const void *source,uint32_t n,uint32_t *budget)
{
    if(unused || !source || !budget || !n || n>256u || ((address|n|(uintptr_t)source)&3u) ||
       address>UINT32_MAX-n || (uintptr_t)source>UINTPTR_MAX-n)return FUN_RUNTIME_INVALID;
    if(busy)return FUN_RUNTIME_BUSY;
#if FUN_USE_INTERRUPTS
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
#endif
    int r=0;
#ifdef ESP32FUN_ESP32P4
    if(active)return FUN_RUNTIME_STATE;
    if(address<FUN_SRAM_BEGIN || address+n>FUN_SRAM_END)return FUN_RUNTIME_INVALID;
    r=main_only(budget);if(r)return r;
#endif
    busy=1;
#ifdef ESP32FUN_ESP32P4
    r=acquire(budget);
#endif
    const uint32_t *from=source;
    for(uint32_t i=0;!r && i<n/4u;++i){
        r=take(budget,3);if(r)break;
        uint32_t value=from[i];FUN_SRAM_WRITE_WORD(address+4u*i,value);
        if(FUN_SRAM_READ_WORD(address+4u*i)!=value)r=FUN_FLASH_VERIFY;
    }
#ifdef ESP32FUN_ESP32P4
    if(!r)r=operation(FUN_SRAM_WRITEBACK,FUN_SRAM_DATA_MAP,address,n,budget);
    for(uint32_t i=0;!r && i<n/4u;++i){
        r=take(budget,2);if(r)break;
        if(FUN_SRAM_READ_WORD(address+FUN_SRAM_UNCACHED+4u*i)!=from[i])r=FUN_FLASH_VERIFY;
    }
    if(!r)r=operation(FUN_SRAM_INVALIDATE,FUN_SRAM_INST_MAP,address,n,budget);
    /* Never restore cache metadata while an operation can still be active.
     * If cleanup lacks budget, sync must finish it before another load/jump. */
    if(active && !pending){int cleanup=restore(budget);if(!r)r=cleanup;}
#endif
    FUN_SRAM_BARRIER();busy=0;return r;
}

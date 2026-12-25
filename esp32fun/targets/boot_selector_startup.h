/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_SELECTOR_STARTUP_H
#define FUN_BOOT_SELECTOR_STARTUP_H
#include "../fun_flash.h"
/* Private, one-time selector preparation, not a general cache-control API.
 * The selector's complete code/data/stack are ROM-loaded into internal SRAM.
 * ROM boot can leave ICache/DCache enabled although no flash mapping is used.
 * Establish the native backend's existing cache-off precondition; do not
 * relax its guards or change cache state for ordinary applications/targets.
 */
#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32S2) || defined(ESP32FUN_ESP32S3) || \
    defined(ESP32FUN_ESP32C2) || defined(ESP32FUN_ESP32C3)
#include "flash_native.h"
#ifndef FUN_SELECTOR_STARTUP_READ
#define FUN_SELECTOR_STARTUP_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SELECTOR_STARTUP_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
static int fun_selector_startup_sram_bounds(uintptr_t begin,uintptr_t end,
    uintptr_t data,uintptr_t data_end,uintptr_t stack,uintptr_t stack_end)
{
    return begin>=FUN_FLASH_CODE_BEGIN && end<=FUN_FLASH_CODE_END && begin<end &&
        data>=FUN_FLASH_RAM_BEGIN && data<=data_end && data_end<=stack &&
        stack<stack_end && stack_end<=FUN_FLASH_RAM_END;
}
#ifndef FUN_SELECTOR_STARTUP_MEMORY_SAFE
extern char __fun_text_start[],__fun_text_end[],__fun_data_start[],__noinit_end[],__stack_bottom[],__stack_top[];
static int fun_selector_startup_memory_safe(void)
{
    uintptr_t begin,end,data,data_end,stack,stack_end;
#ifdef __riscv
    /* Keep safety bounds PC-relative, outside the linker's GP relaxation. */
    __asm__ volatile(".option push\n.option norelax\nla %0,__fun_text_start\nla %1,__fun_text_end\n"
        "la %2,__fun_data_start\nla %3,__noinit_end\nla %4,__stack_bottom\nla %5,__stack_top\n.option pop"
        :"=&r"(begin),"=&r"(end),"=&r"(data),"=&r"(data_end),"=&r"(stack),"=&r"(stack_end));
#else
    begin=(uintptr_t)__fun_text_start;end=(uintptr_t)__fun_text_end;
    data=(uintptr_t)__fun_data_start;data_end=(uintptr_t)__noinit_end;
    stack=(uintptr_t)__stack_bottom;stack_end=(uintptr_t)__stack_top;
#endif
    return fun_selector_startup_sram_bounds(begin,end,data,data_end,stack,stack_end);
}
#define FUN_SELECTOR_STARTUP_MEMORY_SAFE() fun_selector_startup_memory_safe()
#endif
#ifndef FUN_SELECTOR_STARTUP_IRQ_ENABLED
static uint32_t fun_selector_startup_irq_enabled(void)
{
#if defined(__XTENSA__)
    uint32_t ps;__asm__ volatile("rsr %0,ps":"=a"(ps));return (ps&15u)!=15u;
#else
    uint32_t status;__asm__ volatile("csrr %0,mstatus":"=r"(status));return status&8u;
#endif
}
#define FUN_SELECTOR_STARTUP_IRQ_ENABLED() fun_selector_startup_irq_enabled()
#endif
#ifndef FUN_SELECTOR_STARTUP_BARRIER
#if defined(__XTENSA__)
#define FUN_SELECTOR_STARTUP_BARRIER() __asm__ volatile("memw;isync;rsync":::"memory")
#else
#define FUN_SELECTOR_STARTUP_BARRIER() __asm__ volatile("fence iorw,iorw;fence.i":::"memory")
#endif
#endif
static int fun_boot_selector_prepare_flash(void)
{
    if(!FUN_SELECTOR_STARTUP_MEMORY_SAFE() || FUN_SELECTOR_STARTUP_IRQ_ENABLED() ||
       FUN_SELECTOR_STARTUP_READ(FUN_FLASH_SPI0+FUN_FLASH_CMD) ||
       FUN_SELECTOR_STARTUP_READ(FUN_FLASH_SPI1+FUN_FLASH_CMD))return FUN_RUNTIME_BUSY;
#ifdef FUN_FLASH_CORE1
    if((FUN_SELECTOR_STARTUP_READ(FUN_FLASH_CORE1)&3u)==2u)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_CORE1_CLK
    if(FUN_SELECTOR_STARTUP_READ(FUN_FLASH_CORE1_CLK)&FUN_FLASH_CORE1_CLK_MASK)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_DDR
    if(FUN_SELECTOR_STARTUP_READ(FUN_FLASH_DDR)&1u)return FUN_RUNTIME_STATE;
#endif
    if((FUN_SELECTOR_STARTUP_READ(FUN_FLASH_EFUSE_CRYPT)&FUN_FLASH_CRYPT_MASK) ||
       (FUN_SELECTOR_STARTUP_READ(FUN_FLASH_EFUSE_SECURE)&FUN_FLASH_SECURE_MASK))return FUN_FLASH_PROTECTED;
#ifdef FUN_FLASH_ICACHE
    uint32_t icache=FUN_SELECTOR_STARTUP_READ(FUN_FLASH_ICACHE);
    if(icache&FUN_FLASH_CACHE_ENABLE_MASK){
        FUN_SELECTOR_STARTUP_WRITE(FUN_FLASH_ICACHE,icache&~FUN_FLASH_CACHE_ENABLE_MASK);
        FUN_SELECTOR_STARTUP_BARRIER();
    }
    if(FUN_SELECTOR_STARTUP_READ(FUN_FLASH_ICACHE)&FUN_FLASH_CACHE_ENABLE_MASK)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_DCACHE
    uint32_t dcache=FUN_SELECTOR_STARTUP_READ(FUN_FLASH_DCACHE);
    if(dcache&FUN_FLASH_CACHE_ENABLE_MASK){
        FUN_SELECTOR_STARTUP_WRITE(FUN_FLASH_DCACHE,dcache&~FUN_FLASH_CACHE_ENABLE_MASK);
        FUN_SELECTOR_STARTUP_BARRIER();
    }
    if(FUN_SELECTOR_STARTUP_READ(FUN_FLASH_DCACHE)&FUN_FLASH_CACHE_ENABLE_MASK)return FUN_RUNTIME_BUSY;
#endif
    return 0;
}
#else
static int fun_boot_selector_prepare_flash(void){return 0;}
#endif
#endif

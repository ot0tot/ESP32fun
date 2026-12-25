/* SPDX-FileCopyrightText: 2020-2022 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/*
 * SPDX-FileCopyrightText: 2010-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Fixed Xtensa line descriptions from the pinned esp_cpu_intr.c; controller
 * ownership and bounded dispatch are ESP32fun implementation. ROM vectors
 * retain their window exception handlers. See docs/runtime/s3-registers.json
 * and irq-xtensa-legacy-registers.json for separate ROM/matrix bindings. */
#include "fun_interrupts.h"
#if !defined(ESP32FUN_ESP32S3) && !defined(ESP32FUN_ESP32) && !defined(ESP32FUN_ESP32S2)
#error "Select a target with pinned Xtensa interrupt facts"
#endif
#if defined(FUN_IRQ_OTHER_CORE_CLOCK) && !defined(FUN_XTENSA_OTHER_CORE_CLOCK_GET)
/* The very first DPORT read must also be safe if the caller has not parked
 * core 1. Init has already masked this CPU before this sequence. Do not lower
 * INTLEVEL or restore a stale complete PS here. No ROM call is needed. */
static inline __attribute__((always_inline)) unsigned other_core_clock_get(void)
{
    unsigned apb,address=FUN_IRQ_OTHER_CORE_CLOCK;
    __asm__ volatile("movi %0,0x3ff40078\n l32i %0,%0,0\n l32i %1,%1,0"
        :"=&a"(apb),"+a"(address)::"memory");
    return address;
}
#define FUN_XTENSA_OTHER_CORE_CLOCK_GET() other_core_clock_get()
#endif
#ifndef FUN_IRQ_READ
#define FUN_IRQ_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_IRQ_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
typedef void (*rom_handler)(void *);
#ifndef FUN_XTENSA_ATTACH
typedef rom_handler (*rom_attach)(int,rom_handler,void *);
typedef unsigned (*rom_mask)(unsigned);
#define FUN_XTENSA_ATTACH(line,fn,arg) ((rom_attach)(uintptr_t)FUN_IRQ_ROM_SET_HANDLER)((int)(line),(fn),(arg))
#define FUN_XTENSA_OFF(mask) ((rom_mask)(uintptr_t)FUN_IRQ_ROM_OFF)(mask)
#define FUN_XTENSA_ON(mask) ((rom_mask)(uintptr_t)FUN_IRQ_ROM_ON)(mask)
static unsigned enabled_get(void)
{ unsigned v;__asm__ volatile("rsr %0,INTENABLE":"=a"(v));return v; }
static void enabled_set(unsigned v)
{ __asm__ volatile("wsr %0,INTENABLE\n rsync"::"a"(v):"memory"); }
static void clear_edge(unsigned line)
{ unsigned bit=UINT32_C(1)<<line;__asm__ volatile("wsr %0,INTCLEAR\n rsync"::"a"(bit):"memory"); }
static unsigned vector_get(void)
{ unsigned v;__asm__ volatile("rsr %0,VECBASE":"=a"(v));return v; }
static unsigned core_get(void)
{ unsigned v;__asm__ volatile("rsr %0,PRID":"=a"(v));return (v>>13)&1u; }
#define FUN_XTENSA_ENABLED_GET() enabled_get()
#define FUN_XTENSA_ENABLED_SET(v) enabled_set(v)
#define FUN_XTENSA_CLEAR(line) clear_edge(line)
#define FUN_XTENSA_VECTOR_GET() vector_get()
#define FUN_XTENSA_CORE_GET() core_get()
#endif
extern void fun_irq_xtensa_entry(void *line);
static struct {
    unsigned initialized,depth;
    uint32_t clock,enable,rom_enable,rom_vpri,routes[FUN_IRQ_SOURCES],table[64];
    struct {fun_irq_handler handler;void *context;unsigned source,flags,priority;} slot[32];
    fun_irq_statistics statistics;
} irq;
static unsigned priority_for(unsigned line)
{
    if(line>=32)return 0;
    uint32_t bit=UINT32_C(1)<<line;
    return (bit&FUN_IRQ_LEVEL1_MASK)?1u:(bit&FUN_IRQ_LEVEL2_MASK)?2u:(bit&FUN_IRQ_LEVEL3_MASK)?3u:0u;
}
static void fault(unsigned line,unsigned reason)
{
    irq.statistics.faults|=reason;irq.statistics.last_fault_line=line;
    if(line<32)(void)FUN_XTENSA_OFF(UINT32_C(1)<<line);
}
int fun_irq_init(void)
{
    fun_critical_token token=fun_irq_save();
    if(irq.initialized || token){fun_irq_restore(token);return FUN_RUNTIME_BUSY;}
    if(FUN_XTENSA_VECTOR_GET()!=FUN_IRQ_ROM_VECTORS || FUN_XTENSA_CORE_GET()){
        fun_irq_restore(token);return FUN_RUNTIME_STATE;
    }
#ifdef FUN_IRQ_OTHER_CORE_CLOCK
    /* Classic ESP32 ROM bookkeeping is shared. Require the other core's
     * clock off; callers must preserve this throughout ownership. */
    if(FUN_XTENSA_OTHER_CORE_CLOCK_GET()&1u){fun_irq_restore(token);return FUN_RUNTIME_BUSY;}
#endif
    irq.enable=FUN_XTENSA_ENABLED_GET();irq.rom_enable=FUN_IRQ_READ(FUN_IRQ_ROM_ENABLED);
    irq.rom_vpri=FUN_IRQ_READ(FUN_IRQ_ROM_VPRI_ENABLED);
#ifdef FUN_IRQ_CLOCK
    irq.clock=FUN_IRQ_READ(FUN_IRQ_CLOCK);
#endif
    (void)FUN_XTENSA_OFF(UINT32_MAX);
#ifdef FUN_IRQ_CLOCK
    FUN_IRQ_WRITE(FUN_IRQ_CLOCK,irq.clock|1u);
#endif
    for(unsigned i=0;i<FUN_IRQ_SOURCES;++i){
        irq.routes[i]=FUN_IRQ_READ(FUN_IRQ_MATRIX+4u*i);
        FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*i,FUN_IRQ_DISABLED_LINE);
    }
    for(unsigned i=0;i<64;++i)irq.table[i]=FUN_IRQ_READ(FUN_IRQ_ROM_TABLE+4u*i);
    for(unsigned line=0;line<32;++line){
        irq.slot[line].handler=0;irq.slot[line].source=FUN_IRQ_SOURCES;
        if(priority_for(line)){
            (void)FUN_XTENSA_ATTACH(line,fun_irq_xtensa_entry,(void *)(uintptr_t)line);
            FUN_XTENSA_CLEAR(line);
        }
    }
    irq.statistics=(fun_irq_statistics){0};irq.depth=0;irq.initialized=1;
    fun_irq_restore(token);return FUN_RUNTIME_OK;
}
int fun_irq_deinit(void)
{
    fun_critical_token token=fun_irq_save();
    if(!irq.initialized || irq.depth){fun_irq_restore(token);return FUN_RUNTIME_STATE;}
    (void)FUN_XTENSA_OFF(UINT32_MAX);
    for(unsigned i=0;i<FUN_IRQ_SOURCES;++i)FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*i,irq.routes[i]);
    for(unsigned i=0;i<64;++i)FUN_IRQ_WRITE(FUN_IRQ_ROM_TABLE+4u*i,irq.table[i]);
    FUN_IRQ_WRITE(FUN_IRQ_ROM_ENABLED,irq.rom_enable);FUN_IRQ_WRITE(FUN_IRQ_ROM_VPRI_ENABLED,irq.rom_vpri);
    FUN_XTENSA_ENABLED_SET(irq.enable);
#ifdef FUN_IRQ_CLOCK
    FUN_IRQ_WRITE(FUN_IRQ_CLOCK,(FUN_IRQ_READ(FUN_IRQ_CLOCK)&~1u)|(irq.clock&1u));
#endif
    irq.initialized=0;fun_irq_restore(0);return FUN_RUNTIME_OK;
}
int fun_irq_global_enable(void)
{
    if(!irq.initialized)return FUN_RUNTIME_STATE;
    fun_irq_restore(15u);return FUN_RUNTIME_OK;
}
int fun_irq_bind(unsigned source,unsigned line,unsigned priority,
                 fun_irq_handler handler,void *context,unsigned flags)
{
    if(source>=FUN_IRQ_SOURCES || !handler || !priority_for(line) ||
       priority!=priority_for(line) || (flags&~3u) ||
       !!(flags&FUN_IRQ_EDGE)!=!!((UINT32_C(1)<<line)&FUN_IRQ_EDGE_MASK))return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_OK;
    if(!irq.initialized)result=FUN_RUNTIME_STATE;
    else if(irq.depth || irq.slot[line].handler)result=FUN_RUNTIME_BUSY;
    else for(unsigned i=0;i<32;++i)
        if(irq.slot[i].handler && irq.slot[i].source==source)result=FUN_RUNTIME_BUSY;
    if(!result){
        uint32_t bit=UINT32_C(1)<<line;(void)FUN_XTENSA_OFF(bit);
        irq.slot[line].handler=handler;irq.slot[line].context=context;
        irq.slot[line].source=source;irq.slot[line].flags=flags;irq.slot[line].priority=priority;
        FUN_XTENSA_CLEAR(line);FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*source,line);
        (void)FUN_XTENSA_ON(bit);
    }
    fun_irq_restore(token);return result;
}
int fun_irq_unbind(unsigned line)
{
    if(line>=32)return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_OK;
    if(!irq.initialized || !irq.slot[line].handler)result=FUN_RUNTIME_STATE;
    else if(irq.depth)result=FUN_RUNTIME_BUSY;
    else{
        (void)FUN_XTENSA_OFF(UINT32_C(1)<<line);
        FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*irq.slot[line].source,FUN_IRQ_DISABLED_LINE);
        irq.slot[line].handler=0;irq.slot[line].source=FUN_IRQ_SOURCES;FUN_XTENSA_CLEAR(line);
    }
    fun_irq_restore(token);return result;
}
int fun_irq_statistics_get(fun_irq_statistics *out)
{
    if(!out)return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();*out=irq.statistics;
    fun_irq_restore(token);return FUN_RUNTIME_OK;
}
int fun_irq_in_handler(void)
{
    fun_critical_token token=fun_irq_save();int result=irq.depth!=0;
    fun_irq_restore(token);return result;
}
static fun_critical_token critical_enter(void *context)
{ (void)context;return fun_irq_save(); }
static void critical_leave(void *context,fun_critical_token token)
{ (void)context;fun_irq_restore(token); }
fun_critical_section fun_irq_critical_section(void)
{ return (fun_critical_section){critical_enter,critical_leave,0}; }
/* Entry wrapper has masked INTLEVEL and saved optional architectural state. */
void fun_irq_xtensa_dispatch(void *argument)
{
    uintptr_t number=(uintptr_t)argument;unsigned line=(unsigned)number;
    if(number>=32 || !priority_for(line)){fault(line,FUN_IRQ_FAULT_CAUSE);return;}
    if(!irq.initialized || !irq.slot[line].handler){fault(line,FUN_IRQ_FAULT_UNHANDLED);return;}
    if(irq.depth>=4){fault(line,FUN_IRQ_FAULT_DEPTH);return;}
    ++irq.depth;if(irq.depth>irq.statistics.maximum_depth)irq.statistics.maximum_depth=irq.depth;
    ++irq.statistics.calls[line];unsigned flags=irq.slot[line].flags;
    if(flags&FUN_IRQ_EDGE)FUN_XTENSA_CLEAR(line);
    /* Never admit equal priority, including level-1 ROM callbacks entered at
     * INTLEVEL zero. The ROM also masks its currently active CPU line. */
    if(flags&FUN_IRQ_ALLOW_NESTING)fun_irq_restore(15u^irq.slot[line].priority);
    irq.slot[line].handler(irq.slot[line].context);
    (void)fun_irq_save();
    /* ROM temporarily masks the active line in INTENABLE. Its logical enable
     * word, rather than the filtered CPU mask, tells whether we still own it. */
    if(!(flags&FUN_IRQ_EDGE) && (FUN_IRQ_READ(FUN_IRQ_ROM_ENABLED)&(UINT32_C(1)<<line))){
        unsigned source=irq.slot[line].source;uint32_t pending=0;
        for(unsigned budget=0;budget<32;++budget){
            pending=FUN_IRQ_READ(FUN_IRQ_SOURCE_STATUS+4u*(source/32u))&(UINT32_C(1)<<(source%32u));
            if(!pending)break;
        }
        if(pending)fault(line,FUN_IRQ_FAULT_STUCK);
    }
    --irq.depth;
}

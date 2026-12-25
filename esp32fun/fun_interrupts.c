/* SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/* INTC routing/type/priority operations reconstructed from pinned register
 * definitions and interrupt_intc_ll.h. Ownership, bounded dispatch and state
 * restoration are ESP32fun implementation. See docs/runtime/c3-registers.json
 * and irq-c2-c6-h2-registers.json for the separate INTC/PLIC maps. */
#include "fun_interrupts.h"
#ifndef FUN_IRQ_IDLE_THRESHOLD
#define FUN_IRQ_IDLE_THRESHOLD 0u
#endif
#ifndef FUN_IRQ_READ
#define FUN_IRQ_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_IRQ_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
#ifndef FUN_IRQ_VECTOR_GET
static uintptr_t vector_get(void)
{ uintptr_t value;__asm__ volatile("csrr %0, mtvec":"=r"(value));return value; }
static void vector_set(uintptr_t value)
{ __asm__ volatile("csrw mtvec, %0\n fence.i"::"r"(value):"memory"); }
#define FUN_IRQ_VECTOR_GET() vector_get()
#define FUN_IRQ_VECTOR_SET(v) vector_set(v)
#endif
/* C6/H2 PLIC: the CPU takes a line only when its bit is also set in the mie
 * CSR, which the ROM leaves at zero (bench probe on the C6, 2026-11-15: the
 * PLIC showed the line pending with mie=0 and the handler ran once the bit
 * was set). Bind sets the line's bit, unbind clears it, deinit restores.
 * Line 8 never delivers on the C6 (bench probe of every allocatable line,
 * 2026-11-15: enabled in the PLIC and mie with the source asserted, the PLIC
 * shows no pending bit), so it is refused like the reserved lines; H2 shares
 * the PLIC and is treated the same until it runs on a board. */
#if defined(ESP32FUN_ESP32C6) || defined(ESP32FUN_ESP32H2)
#define FUN_IRQ_LINE_MIE 1
#define FUN_IRQ_THRESHOLD_MASK 0xffu
#define FUN_IRQ_REFUSED (FUN_IRQ_RESERVED | 0x100u)
#ifndef FUN_IRQ_MIE_GET
static uint32_t mie_get(void){ uint32_t v;__asm__ volatile("csrr %0, mie":"=r"(v));return v; }
static void mie_write(uint32_t v){ __asm__ volatile("csrw mie, %0"::"r"(v):"memory"); }
#define FUN_IRQ_MIE_GET() mie_get()
#define FUN_IRQ_MIE_WRITE(v) mie_write(v)
#endif
#endif
#ifndef FUN_IRQ_THRESHOLD_MASK
#define FUN_IRQ_THRESHOLD_MASK 15u
#endif
#ifndef FUN_IRQ_REFUSED
#define FUN_IRQ_REFUSED FUN_IRQ_RESERVED
#endif
extern const uint32_t fun_irq_vector[32];
static struct {
    unsigned initialized,depth;
    uintptr_t vector;
    uint32_t clock,enable,type,threshold,mie,routes[FUN_IRQ_SOURCES],priority[32];
    struct {fun_irq_handler handler;void *context;unsigned source,flags;} slot[32];
    fun_irq_statistics statistics;
} irq;
static void update(uint32_t address,uint32_t mask,uint32_t value)
{ FUN_IRQ_WRITE(address,(FUN_IRQ_READ(address)&~mask)|(value&mask)); }
static void clear_edge(unsigned line)
{
    uint32_t bit=UINT32_C(1)<<line;
    update(FUN_IRQ_CLEAR,bit,bit);update(FUN_IRQ_CLEAR,bit,0);
}
static void fault(unsigned line,unsigned reason)
{
    irq.statistics.faults|=reason;irq.statistics.last_fault_line=line;
    if(line<32)update(FUN_IRQ_ENABLE,UINT32_C(1)<<line,0);
}
int fun_irq_init(void)
{
    fun_critical_token token=fun_irq_save();
    if(irq.initialized || token){fun_irq_restore(token);return FUN_RUNTIME_BUSY;}
    irq.vector=FUN_IRQ_VECTOR_GET();irq.clock=FUN_IRQ_READ(FUN_IRQ_CLOCK);
    update(FUN_IRQ_CLOCK,1u,1u);irq.enable=FUN_IRQ_READ(FUN_IRQ_ENABLE);
    irq.type=FUN_IRQ_READ(FUN_IRQ_TYPE);irq.threshold=FUN_IRQ_READ(FUN_IRQ_THRESHOLD);
    FUN_IRQ_WRITE(FUN_IRQ_ENABLE,0);
#ifdef FUN_IRQ_LINE_MIE
    irq.mie=FUN_IRQ_MIE_GET();FUN_IRQ_MIE_WRITE(0);
#endif
    for(unsigned i=0;i<FUN_IRQ_SOURCES;++i){
        irq.routes[i]=FUN_IRQ_READ(FUN_IRQ_MATRIX+4u*i);
        FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*i,FUN_IRQ_DISABLED_LINE);
    }
    for(unsigned i=0;i<32;++i){
        irq.priority[i]=FUN_IRQ_READ(FUN_IRQ_PRIORITY+4u*i);
        irq.slot[i].handler=0;irq.slot[i].source=FUN_IRQ_SOURCES;
    }
    irq.statistics=(fun_irq_statistics){0};irq.depth=0;
    update(FUN_IRQ_THRESHOLD,FUN_IRQ_THRESHOLD_MASK,FUN_IRQ_IDLE_THRESHOLD);
    FUN_IRQ_VECTOR_SET((uintptr_t)fun_irq_vector|1u);
    irq.initialized=1;fun_irq_restore(token);return FUN_RUNTIME_OK;
}
int fun_irq_deinit(void)
{
    fun_critical_token token=fun_irq_save();
    if(!irq.initialized || irq.depth){fun_irq_restore(token);return FUN_RUNTIME_STATE;}
    FUN_IRQ_WRITE(FUN_IRQ_ENABLE,0);
    for(unsigned i=0;i<FUN_IRQ_SOURCES;++i)FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*i,irq.routes[i]);
    for(unsigned i=0;i<32;++i)FUN_IRQ_WRITE(FUN_IRQ_PRIORITY+4u*i,irq.priority[i]);
    FUN_IRQ_WRITE(FUN_IRQ_TYPE,irq.type);FUN_IRQ_WRITE(FUN_IRQ_THRESHOLD,irq.threshold);
    FUN_IRQ_VECTOR_SET(irq.vector);FUN_IRQ_WRITE(FUN_IRQ_ENABLE,irq.enable);
#ifdef FUN_IRQ_LINE_MIE
    FUN_IRQ_MIE_WRITE(irq.mie);
#endif
    update(FUN_IRQ_CLOCK,1u,irq.clock);
    irq.initialized=0;fun_irq_restore(0);return FUN_RUNTIME_OK;
}
int fun_irq_global_enable(void)
{
    if(!irq.initialized)return FUN_RUNTIME_STATE;
    fun_irq_restore(8u);return FUN_RUNTIME_OK;
}
int fun_irq_bind(unsigned source,unsigned line,unsigned priority,
                 fun_irq_handler handler,void *context,unsigned flags)
{
    if(source>=FUN_IRQ_SOURCES || line>=32 || ((UINT32_C(1)<<line)&FUN_IRQ_REFUSED) ||
       priority<1 || priority>7 || !handler || (flags&~3u))return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_OK;
    if(!irq.initialized)result=FUN_RUNTIME_STATE;
    else if(irq.depth)result=FUN_RUNTIME_BUSY;
    else if(irq.slot[line].handler)result=FUN_RUNTIME_BUSY;
    else for(unsigned i=0;i<32;++i)
        if(irq.slot[i].handler && irq.slot[i].source==source)result=FUN_RUNTIME_BUSY;
    if(!result){
        uint32_t bit=UINT32_C(1)<<line;
        update(FUN_IRQ_ENABLE,bit,0);
        irq.slot[line].handler=handler;irq.slot[line].context=context;
        irq.slot[line].source=source;irq.slot[line].flags=flags;
        update(FUN_IRQ_TYPE,bit,(flags&FUN_IRQ_EDGE)?bit:0);clear_edge(line);
        update(FUN_IRQ_PRIORITY+4u*line,15u,priority);
        FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*source,line);
        update(FUN_IRQ_ENABLE,bit,bit);
#ifdef FUN_IRQ_LINE_MIE
        FUN_IRQ_MIE_WRITE(FUN_IRQ_MIE_GET()|bit);
#endif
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
        update(FUN_IRQ_ENABLE,UINT32_C(1)<<line,0);
#ifdef FUN_IRQ_LINE_MIE
        FUN_IRQ_MIE_WRITE(FUN_IRQ_MIE_GET()&~(UINT32_C(1)<<line));
#endif
        FUN_IRQ_WRITE(FUN_IRQ_MATRIX+4u*irq.slot[line].source,FUN_IRQ_DISABLED_LINE);
        irq.slot[line].handler=0;irq.slot[line].source=FUN_IRQ_SOURCES;
        clear_edge(line);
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
/* Called only by the complete-register assembly entry; MIE is clear. */
void fun_irq_dispatch(uint32_t cause)
{
    unsigned line=cause&0x7fffffffu;
    if(!(cause&0x80000000u) || line>=32){fault(line,FUN_IRQ_FAULT_CAUSE);return;}
    if(!irq.initialized || !irq.slot[line].handler){fault(line,FUN_IRQ_FAULT_UNHANDLED);return;}
    if(irq.depth>=4){fault(line,FUN_IRQ_FAULT_DEPTH);return;}
    ++irq.depth;if(irq.depth>irq.statistics.maximum_depth)irq.statistics.maximum_depth=irq.depth;
    ++irq.statistics.calls[line];unsigned flags=irq.slot[line].flags;
    fun_irq_handler handler=irq.slot[line].handler;void *context=irq.slot[line].context;
    uint32_t threshold=FUN_IRQ_READ(FUN_IRQ_THRESHOLD);
    unsigned priority=FUN_IRQ_READ(FUN_IRQ_PRIORITY+4u*line)&15u;
    update(FUN_IRQ_THRESHOLD,FUN_IRQ_THRESHOLD_MASK,priority+1u);
    if(flags&FUN_IRQ_EDGE)clear_edge(line);
    if(flags&FUN_IRQ_ALLOW_NESTING)fun_irq_restore(8u);
    handler(context);
    (void)fun_irq_save();
    if(!(flags&FUN_IRQ_EDGE) && (FUN_IRQ_READ(FUN_IRQ_ENABLE)&(UINT32_C(1)<<line))){
        /* CPU pending can be hidden by the raised priority threshold. Inspect
         * the raw peripheral source instead, allowing a fixed settling window
         * after acknowledgement across the peripheral clock domain. */
        unsigned source=irq.slot[line].source;uint32_t pending=0;
        for(unsigned budget=0;budget<32;++budget){
            pending=FUN_IRQ_READ(FUN_IRQ_SOURCE_STATUS+4u*(source/32u))&(UINT32_C(1)<<(source%32u));
            if(!pending)break;
        }
        if(pending)fault(line,FUN_IRQ_FAULT_STUCK);
    }
    FUN_IRQ_WRITE(FUN_IRQ_THRESHOLD,threshold);--irq.depth;
}

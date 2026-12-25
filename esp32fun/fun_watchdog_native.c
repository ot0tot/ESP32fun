/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* MWDT register sequencing adapted from pinned mwdt_ll.h. Bounded ownership,
 * failure handling and restoration are ESP32fun code. References/notices are
 * retained in targets/watchdog_native_*.h and watchdog-native-registers.json. */
#include "fun_watchdog_native.h"
#include "targets/watchdog_native.h"

#ifndef FUN_WDT_READ
#define FUN_WDT_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_WDT_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
#ifndef FUN_WDT_SAVE
static uintptr_t save(void)
{
    uintptr_t token;
#if FUN_ARCH_XTENSA
    __asm__ volatile("rsil %0,15\n memw":"=a"(token)::"memory");
    return (token&15u)^15u;
#else
    __asm__ volatile("csrrci %0,mstatus,8\n fence iorw,iorw":"=r"(token)::"memory");
    return token&8u;
#endif
}
static void restore(uintptr_t token)
{
#if FUN_ARCH_XTENSA
    uintptr_t current,level;
    /* Materialize every operand before the final PS read: window overflow can
     * alter PS bookkeeping. Restore only INTLEVEL, never an older full PS. */
    __asm__ volatile("rsil %0,15\n memw\n movi %1,15\n xor %1,%1,%2\n"
        "extui %1,%1,0,4\n rsr %0,PS\n srli %0,%0,4\n slli %0,%0,4\n"
        "or %0,%0,%1\n wsr %0,PS\n rsync"
        :"=&a"(current),"=&a"(level):"a"(token):"memory");
#else
    __asm__ volatile("fence iorw,iorw":::"memory");
    if(token&8u)__asm__ volatile("csrsi mstatus,8":::"memory");
    else __asm__ volatile("csrci mstatus,8":::"memory");
#endif
}
#define FUN_WDT_SAVE() save()
#define FUN_WDT_RESTORE(t) restore(t)
#endif

#define CONFIGURED UINT32_C(0x57445431)
static fun_watchdog_native *owners[FUN_WDT_GROUPS];
static const uint32_t bases[FUN_WDT_GROUPS]=FUN_WDT_BASES;
static const uint32_t bus_clocks[FUN_WDT_GROUPS]=FUN_WDT_BUS_CLOCKS;
static const uint32_t bus_masks[FUN_WDT_GROUPS]=FUN_WDT_BUS_MASKS;
static const uint32_t resets[FUN_WDT_GROUPS]=FUN_WDT_RESETS;
static const uint32_t reset_masks[FUN_WDT_GROUPS]=FUN_WDT_RESET_MASKS;
static const uint32_t clocks[FUN_WDT_GROUPS]=FUN_WDT_CLOCKS;
static const uint32_t clock_masks[FUN_WDT_GROUPS]=FUN_WDT_CLOCK_MASKS;
static const uint32_t clock_values[FUN_WDT_GROUPS]=FUN_WDT_CLOCK_VALUES;
static const uint32_t clock_writes[FUN_WDT_GROUPS]=FUN_WDT_CLOCK_WRITE_MASKS;
static const uint32_t config_offsets[6]={FUN_WDT_WDTCONFIG0,FUN_WDT_WDTCONFIG1,
    FUN_WDT_WDTCONFIG2,FUN_WDT_WDTCONFIG3,FUN_WDT_WDTCONFIG4,FUN_WDT_WDTCONFIG5};

static int valid(const fun_watchdog_native *n)
{ return n && n->configured==CONFIGURED && n->group<FUN_WDT_GROUPS && n->isr_query; }
static int in_isr(void *context)
{
    fun_watchdog_native *n=context;
    return !valid(n) || n->isr_query(n->query_context);
}
static int rd(fun_watchdog_native *n,uint32_t address,uint32_t *value,uint32_t *budget)
{
    if(!*budget)return FUN_RUNTIME_TIMEOUT;
    --*budget;
    if(n->reads!=UINT64_MAX)++n->reads;
    *value=FUN_WDT_READ(address);
    return 0;
}
static void wr(fun_watchdog_native *n,uint32_t address,uint32_t value)
{
    FUN_WDT_WRITE(address,value);
    if(n->writes!=UINT64_MAX)++n->writes;
}
static int expect(fun_watchdog_native *n,uint32_t address,uint32_t mask,uint32_t value,uint32_t *budget)
{
    uint32_t got;int result;
    do { result=rd(n,address,&got,budget); } while(!result && (got&mask)!=(value&mask));
    return result;
}
static int update(fun_watchdog_native *n,uint32_t address,uint32_t mask,uint32_t value,uint32_t *budget)
{
    uint32_t got;int result=rd(n,address,&got,budget);
    if(!result){wr(n,address,(got&~mask)|(value&mask));result=expect(n,address,mask,value,budget);}
    return result;
}
static int check(fun_watchdog_native *n,uint32_t address,uint32_t mask,uint32_t value,uint32_t *budget)
{
    uint32_t got;int result=rd(n,address,&got,budget);
    return result ? result : (got&mask)==(value&mask) ? 0 : FUN_RUNTIME_STATE;
}
static int clock_guard(fun_watchdog_native *n,uint32_t *budget)
{
    unsigned g=n->group;
    int result=check(n,resets[g],reset_masks[g],0,budget);
    if(!result)result=check(n,bus_clocks[g],bus_masks[g],bus_masks[g],budget);
    if(!result && clock_masks[g])result=check(n,clocks[g],clock_masks[g],clock_values[g],budget);
    return result;
}
static int unlock(fun_watchdog_native *n,uint32_t *budget)
{
    uint32_t address=bases[n->group]+FUN_WDT_WDTWPROTECT;
    wr(n,address,FUN_WDT_UNLOCK);
    return expect(n,address,UINT32_MAX,FUN_WDT_UNLOCK,budget);
}
static int lock(fun_watchdog_native *n,uint32_t *budget)
{
    uint32_t address=bases[n->group]+FUN_WDT_WDTWPROTECT;
    /* Always attempt the lock write, including after read-budget exhaustion. */
    wr(n,address,0);
    return expect(n,address,UINT32_MAX,0,budget);
}
static int write_config(fun_watchdog_native *n,unsigned index,uint32_t value,uint32_t *budget)
{
    uint32_t mask=index==0 ? ~FUN_WDT_UPDATE : index==1 ? ~1u : UINT32_MAX;
    uint32_t address=bases[n->group]+config_offsets[index];
    wr(n,address,value|(index==0 ? FUN_WDT_UPDATE : 0));
    /* CONF_UPDATE is write-triggered, not an acknowledgement bit. This checks
     * bus/shadow readback; physical CDC/timing still needs a real reset test. */
    return expect(n,address,mask,value,budget);
}
static int enter(fun_watchdog_native *n,uintptr_t *token)
{
    if(!valid(n))return FUN_RUNTIME_INVALID;
    if(in_isr(n))return FUN_RUNTIME_STATE;
    *token=FUN_WDT_SAVE();
    if(n->busy){FUN_WDT_RESTORE(*token);return FUN_RUNTIME_BUSY;}
    n->busy=1;return 0;
}
static int leave(fun_watchdog_native *n,uintptr_t token,int result)
{ n->busy=0;FUN_WDT_RESTORE(token);return result; }
int fun_watchdog_native_adopt(fun_watchdog_native *n,uint32_t timeout)
{
    if(timeout<1000u)return FUN_RUNTIME_INVALID;
    uintptr_t token;int result=enter(n,&token);if(result)return result;
    unsigned g=n->group;uint32_t budget=n->poll_budget,got,config[6],bus=0,clock=0,key=0;
    if(n->owned || owners[g])return leave(n,token,FUN_RUNTIME_BUSY);
    result=clock_guard(n,&budget);
    if(!result)result=rd(n,bus_clocks[g],&bus,&budget);
    if(!result && clock_masks[g])result=rd(n,clocks[g],&clock,&budget);
    if(!result)result=rd(n,bases[g]+FUN_WDT_T0CONFIG,&got,&budget);
    if(!result && (got&FUN_WDT_TIMER_BUSY))result=FUN_RUNTIME_BUSY;
#if FUN_WDT_TIMERS>1
    if(!result)result=rd(n,bases[g]+FUN_WDT_T1CONFIG,&got,&budget);
    if(!result && (got&FUN_WDT_TIMER_BUSY))result=FUN_RUNTIME_BUSY;
#endif
    if(!result)result=check(n,bases[g]+FUN_WDT_INT_ENA_TIMERS,UINT32_MAX,0,&budget);
    if(!result)result=check(n,bases[g]+FUN_WDT_INT_RAW_TIMERS,UINT32_MAX,0,&budget);
    for(unsigned i=0;!result && i<6;++i)result=rd(n,bases[g]+config_offsets[i],config+i,&budget);
    if(!result && ((config[0]&(FUN_WDT_CONFIG_MASK&~FUN_WDT_UPDATE))!=
        ((FUN_WDT_CONFIG_VALUE|FUN_WDT_ENABLE)&~FUN_WDT_UPDATE) ||
        (config[1]&(FUN_WDT_PRESCALE_MASK|1u))!=
        ((n->input_hz/1000000u)<<FUN_WDT_PRESCALE_SHIFT) || config[2]!=timeout))result=FUN_RUNTIME_STATE;
    if(!result)result=rd(n,bases[g]+FUN_WDT_WDTWPROTECT,&key,&budget);
    if(!result && key)result=FUN_RUNTIME_STATE;
    if(!result){
        for(unsigned i=0;i<6;++i)n->saved[i]=n->expected[i]=config[i];
        n->saved[0]&=~(FUN_WDT_ENABLE|FUN_WDT_FLASHBOOT|FUN_WDT_UPDATE);
        n->saved_bus=bus;n->saved_clock=clock;n->saved_key=key;
        owners[g]=n;n->owned=n->bus_saved=n->snapshot=n->programmed=n->armed=1;
    }
    return leave(n,token,result);
}
static int arm(void *context,uint32_t timeout,uint32_t *actual)
{
    fun_watchdog_native *n=context;uintptr_t token;
    if(!actual || timeout<1000u)return FUN_RUNTIME_INVALID;
    *actual=0;
    int result=enter(n,&token);if(result)return result;
    unsigned g=n->group;uint32_t budget=n->poll_budget,got;
    if(n->owned || owners[g])return leave(n,token,FUN_RUNTIME_BUSY);
    owners[g]=n;n->owned=1;n->bus_saved=n->snapshot=n->programmed=n->armed=0;
    result=check(n,resets[g],reset_masks[g],0,&budget);
    if(!result)result=rd(n,bus_clocks[g],&n->saved_bus,&budget);
    if(!result){n->bus_saved=1;result=update(n,bus_clocks[g],bus_masks[g],bus_masks[g],&budget);}
    if(!result)result=rd(n,bases[g]+FUN_WDT_T0CONFIG,&got,&budget);
    if(!result && (got&FUN_WDT_TIMER_BUSY))result=FUN_RUNTIME_BUSY;
#if FUN_WDT_TIMERS>1
    if(!result)result=rd(n,bases[g]+FUN_WDT_T1CONFIG,&got,&budget);
    if(!result && (got&FUN_WDT_TIMER_BUSY))result=FUN_RUNTIME_BUSY;
#endif
    if(!result)result=rd(n,bases[g]+FUN_WDT_INT_ENA_TIMERS,&got,&budget);
    if(!result && got)result=FUN_RUNTIME_BUSY;
    if(!result)result=rd(n,bases[g]+FUN_WDT_INT_RAW_TIMERS,&got,&budget);
    if(!result && got)result=FUN_RUNTIME_BUSY;
    for(unsigned i=0;!result && i<6;++i)result=rd(n,bases[g]+config_offsets[i],n->saved+i,&budget);
    if(!result && (n->saved[0]&(FUN_WDT_ENABLE|FUN_WDT_FLASHBOOT)))result=FUN_RUNTIME_BUSY;
    if(!result)result=rd(n,bases[g]+FUN_WDT_WDTWPROTECT,&n->saved_key,&budget);
    if(!result && clock_masks[g])result=rd(n,clocks[g],&n->saved_clock,&budget);
    if(!result)n->snapshot=1;
    if(!result && clock_writes[g])result=update(n,clocks[g],clock_writes[g],clock_values[g],&budget);
    if(!result)result=clock_guard(n,&budget);
    if(!result){n->programmed=1;result=unlock(n,&budget);}
    for(unsigned i=0;!result && i<6;++i)n->expected[i]=n->saved[i];
    if(!result){
        n->expected[0]=(n->saved[0]&~FUN_WDT_CONFIG_MASK)|FUN_WDT_CONFIG_VALUE;
        n->expected[1]=(n->saved[1]&~(FUN_WDT_PRESCALE_MASK|1u))|
            ((n->input_hz/1000000u)<<FUN_WDT_PRESCALE_SHIFT);
        n->expected[2]=timeout;
        result=write_config(n,0,n->expected[0],&budget);
    }
    if(!result)result=write_config(n,1,n->expected[1],&budget);
    if(!result)result=write_config(n,2,n->expected[2],&budget);
    if(!result){
        wr(n,bases[g]+FUN_WDT_WDTFEED,1);
        n->expected[0]|=FUN_WDT_ENABLE;
        result=write_config(n,0,n->expected[0],&budget);
    }
    if(!result){wr(n,bases[g]+FUN_WDT_WDTFEED,1);n->armed=1;*actual=timeout;}
    if(result && !n->programmed){
        /* No WDT register was unlocked or modified; roll back any modified
         * function clock before gating off the bus clock (on C2/C3 clocks[g]
         * lives inside the timer group block). Keep owners[g] held if rollback
         * fails so unknown hardware state is not silently released. */
        int rollback=0;
        uint32_t rb=n->poll_budget;
        if(n->snapshot && clock_writes[g])
            rollback=update(n,clocks[g],clock_writes[g],n->saved_clock,&rb);
        if(!rollback && n->bus_saved && (n->saved_bus&bus_masks[g])!=bus_masks[g])
            rollback=update(n,bus_clocks[g],bus_masks[g],n->saved_bus,&rb);
        if(!rollback){owners[g]=0;n->owned=n->bus_saved=n->snapshot=0;}
    }
    if(n->programmed){int status=lock(n,&budget);if(!result)result=status;}
    return leave(n,token,result);
}
static int feed(void *context)
{
    fun_watchdog_native *n=context;uintptr_t token;
    int result=enter(n,&token);if(result)return result;
    uint32_t budget=n->poll_budget;unsigned g=n->group;
    if(!n->owned || owners[g]!=n || !n->armed)result=FUN_RUNTIME_STATE;
    if(!result)result=clock_guard(n,&budget);
    for(unsigned i=0;!result && i<6;++i)
        result=check(n,bases[g]+config_offsets[i],i==0 ? ~FUN_WDT_UPDATE : i==1 ? ~1u : UINT32_MAX,n->expected[i],&budget);
    if(!result)result=check(n,bases[g]+FUN_WDT_INT_ENA_TIMERS,UINT32_MAX,0,&budget);
    if(!result)result=check(n,bases[g]+FUN_WDT_INT_RAW_TIMERS,UINT32_MAX,0,&budget);
    if(!result)result=unlock(n,&budget);
    if(!result)wr(n,bases[g]+FUN_WDT_WDTFEED,1);
    if(n->owned && owners[g]==n && n->programmed){int status=lock(n,&budget);if(!result)result=status;}
    return leave(n,token,result);
}
static int disarm(void *context)
{
    fun_watchdog_native *n=context;uintptr_t token;
    int result=enter(n,&token);if(result)return result;
    unsigned g=n->group;uint32_t budget=n->poll_budget;
    if(!n->owned)return leave(n,token,0);
    if(owners[g]!=n)return leave(n,token,FUN_RUNTIME_STATE);
    if(n->programmed){
        result=check(n,resets[g],reset_masks[g],0,&budget);
        if(!result)result=update(n,bus_clocks[g],bus_masks[g],bus_masks[g],&budget);
        if(!result && clock_writes[g])result=update(n,clocks[g],clock_writes[g],clock_values[g],&budget);
        if(!result)result=clock_guard(n,&budget);
        if(!result)result=unlock(n,&budget);
        if(!result){
            uint32_t current;
            result=rd(n,bases[g]+FUN_WDT_WDTCONFIG0,&current,&budget);
            if(!result)result=write_config(n,0,current&~(FUN_WDT_ENABLE|FUN_WDT_FLASHBOOT),&budget);
        }
        if(!result)n->armed=0;
        for(unsigned i=1;!result && i<6;++i)result=write_config(n,i,n->saved[i],&budget);
        if(!result)result=write_config(n,0,n->saved[0],&budget);
        if(!result){
            wr(n,bases[g]+FUN_WDT_WDTWPROTECT,n->saved_key);
            result=expect(n,bases[g]+FUN_WDT_WDTWPROTECT,UINT32_MAX,n->saved_key,&budget);
        }
        if(result)(void)lock(n,&budget);
    }
    if(!result && n->snapshot && clock_writes[g])
        result=update(n,clocks[g],clock_writes[g],n->saved_clock,&budget);
    if(!result && n->bus_saved)result=update(n,bus_clocks[g],bus_masks[g],n->saved_bus,&budget);
    if(!result){owners[g]=0;n->owned=n->bus_saved=n->snapshot=n->programmed=n->armed=0;}
    return leave(n,token,result);
}
int fun_watchdog_native_prepare(fun_watchdog_native *n,unsigned group,
    uint32_t input_hz,uint32_t poll_budget,int (*isr_query)(void *),
    void *query_context,fun_watchdog_backend *backend)
{
    if(!n || !backend || !isr_query || group>=FUN_WDT_GROUPS ||
       input_hz<20000000u || input_hz>80000000u || input_hz%1000000u ||
       poll_budget<64u || poll_budget>65536u)return FUN_RUNTIME_INVALID;
    if(n->owned || n->busy)return FUN_RUNTIME_BUSY;
    for(unsigned g=0;g<FUN_WDT_GROUPS;++g)if(owners[g]==n)return FUN_RUNTIME_BUSY;
    *n=(fun_watchdog_native){.configured=CONFIGURED,.group=group,.input_hz=input_hz,
        .poll_budget=poll_budget,.isr_query=isr_query,.query_context=query_context};
    *backend=(fun_watchdog_backend){arm,feed,disarm,in_isr,n};
    return 0;
}

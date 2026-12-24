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
/* SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/* TIMG register sequencing follows pinned target timer_group_reg.h facts. Clock
 * extension, bounded waits, ownership, alarm coalescing and deferred dispatch
 * are ESP32fun code. See docs/runtime/c3-registers.json and s3-registers.json. */
#include "fun_time.h"
#ifndef FUN_TIME_READ
#ifdef FUN_TIME_APB_CLOCK
/* IRQ ownership requires core 1 parked. Also protect the first DPORT read
 * before a failed ownership check: an immediate APB pre-read with this CPU
 * masked avoids the classic inter-core DPORT read hazard. */
static inline __attribute__((always_inline)) uint32_t time_register_read(uint32_t address)
{
    if(address>=0x3ff00000u && address<0x3ff14000u){
        uint32_t apb;
        __asm__ volatile("movi %0,0x3ff40078\n l32i %0,%0,0\n l32i %1,%1,0"
            :"=&a"(apb),"+a"(address)::"memory");
        return address;
    }
    return *(volatile uint32_t *)(uintptr_t)address;
}
#define FUN_TIME_READ(a) time_register_read(a)
#else
#define FUN_TIME_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif
#define FUN_TIME_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
#ifndef FUN_TIME_BUSY_INTERRUPTS
#define FUN_TIME_BUSY_INTERRUPTS 3u
#endif
#ifndef FUN_TIME_RESET_MASK
#define FUN_TIME_RESET_MASK FUN_TIME_CLOCK_MASK
#endif
#ifndef FUN_TIME_CONFIG_FIXED
#define FUN_TIME_CONFIG_FIXED 0u
#endif
#ifndef FUN_TIME_REGISTER_ISOLATE_MASK
#define FUN_TIME_REGISTER_ISOLATE_MASK 0u
#endif
#ifndef FUN_TIME_BARRIER
#if defined(FUN_RUNTIME_HOST_MODEL)
#define FUN_TIME_BARRIER() ((void)0)
#elif defined(__XTENSA__)
#define FUN_TIME_BARRIER() __asm__ volatile("memw":::"memory")
#else
#define FUN_TIME_BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#endif
#endif
#ifdef FUN_TIME_TRACE_PIN
#include "esp32fun.h"
#define TRACE(v) fun_digital_write(FUN_TIME_TRACE_PIN,v)
#else
#define TRACE(v) ((void)(v))
#endif
static struct {
    unsigned initialized,line,polling,cursor,guard,suspended;
    uint32_t clock,regclock,config,int_enable,alarm_low,alarm_high,load_low,load_high;
#ifdef FUN_TIME_FUNCTION_CLOCK
    uint32_t function_clock,function_owned;
#endif
    uint64_t saved_counter,native,now,next_tick;
#ifdef FUN_TIME_APB_CLOCK
    uint32_t xtal_hz;
    struct {uint32_t source,period,stored,divider;} input;
#endif
    fun_time_statistics statistics;
    struct {
        fun_alarm_callback callback;void *context;
        uint64_t deadline,period,occurrences;
        fun_alarm_statistics statistics;
    } alarm[FUN_TIME_ALARMS];
} timer;
#ifdef FUN_TIME_APB_CLOCK
static int input_snapshot(uint32_t crystal_hz,uint32_t *rate,unsigned save)
{
    if(FUN_TIME_READ(FUN_TIME_OTHER_CORE_CLOCK)&FUN_TIME_OTHER_CORE_MASK)return FUN_RUNTIME_BUSY;
    uint32_t source=FUN_TIME_READ(FUN_TIME_CPU_CLOCK)&FUN_TIME_CPU_SOURCE_MASK;
    uint32_t period=FUN_TIME_READ(FUN_TIME_CPU_PERIOD)&FUN_TIME_CPU_PERIOD_MASK;
    uint32_t stored=FUN_TIME_READ(FUN_TIME_XTAL_STORE);
    uint32_t divider=FUN_TIME_READ(FUN_TIME_APB_DIVIDER)&FUN_TIME_APB_DIVIDER_MASK;
    uint32_t hz=fun_time_esp32_apb_input_hz(source,period,stored,divider,crystal_hz);
    if(!hz)return FUN_RUNTIME_STATE;
    if(save){
        timer.input.source=source;timer.input.period=period;
        timer.input.stored=stored;timer.input.divider=divider;*rate=hz;
    }else if(source!=timer.input.source || period!=timer.input.period ||
             stored!=timer.input.stored || divider!=timer.input.divider)return FUN_RUNTIME_STATE;
    return 0;
}
#endif
static void update(uint32_t address,uint32_t mask,uint32_t value)
{ FUN_TIME_WRITE(address,(FUN_TIME_READ(address)&~mask)|(value&mask)); }
static int capture(uint64_t *value)
{
    FUN_TIME_WRITE(FUN_TIME_UPDATE,FUN_TIME_LATCH);
    unsigned budget=4096;
    while(budget && (FUN_TIME_READ(FUN_TIME_UPDATE)&FUN_TIME_LATCH))--budget;
    if(!budget)return FUN_RUNTIME_TIMEOUT;
    *value=(((uint64_t)FUN_TIME_READ(FUN_TIME_HIGH)<<32)|FUN_TIME_READ(FUN_TIME_LOW))&FUN_TIME_COUNTER_MASK;
    return 0;
}
static int sample(void)
{
#ifdef FUN_TIME_APB_CLOCK
    uint32_t rate=0;
    if(input_snapshot(timer.xtal_hz,&rate,0))return FUN_RUNTIME_STATE;
#endif
    uint64_t native;int result=capture(&native);if(result)return result;
#ifdef FUN_TIME_APB_CLOCK
    if(input_snapshot(timer.xtal_hz,&rate,0))return FUN_RUNTIME_STATE;
#endif
    uint64_t delta=(native-timer.native)&FUN_TIME_COUNTER_MASK;
    if(delta>FUN_TIME_COUNTER_MASK/2u)return FUN_RUNTIME_STATE;
    if(delta>UINT64_MAX-timer.now)return FUN_RUNTIME_OVERFLOW;
    timer.now+=delta;timer.native=native;return 0;
}
static void fail(int result)
{
    timer.statistics.error=result;
    update(FUN_TIME_CONFIG,FUN_TIME_ALARM_ENABLE,0);
    update(FUN_TIME_INT_ENABLE,1u,0);FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);
}
/* Do not put a comparator behind the current native counter at full wrap.
 * A boundary guard wakes at the final native tick; any wrap that races the
 * register writes is sampled and the real deadline is rearmed. */
static int arm_tick(void)
{
    for(unsigned attempt=0;attempt<4;++attempt){
        uint64_t remaining=timer.next_tick>timer.now?timer.next_tick-timer.now:1u;
        uint64_t before=timer.native;
        timer.guard=remaining>FUN_TIME_COUNTER_MASK-before;
        uint64_t target=timer.guard?FUN_TIME_COUNTER_MASK:before+remaining;
        update(FUN_TIME_CONFIG,FUN_TIME_ALARM_ENABLE,0);
        FUN_TIME_WRITE(FUN_TIME_ALARM_HIGH,(uint32_t)(target>>32));
        FUN_TIME_WRITE(FUN_TIME_ALARM_LOW,(uint32_t)target);
        update(FUN_TIME_CONFIG,FUN_TIME_ALARM_ENABLE,FUN_TIME_ALARM_ENABLE);
        if(!timer.guard)return 0;
        int result=sample();if(result)return result;
        unsigned budget=4096;
        while(timer.native==FUN_TIME_COUNTER_MASK && budget){
            --budget;result=sample();if(result)return result;
        }
        if(!budget)return FUN_RUNTIME_TIMEOUT;
        if(timer.native>=before)return 0;
        update(FUN_TIME_CONFIG,FUN_TIME_ALARM_ENABLE,0);
        FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);
    }
    return FUN_RUNTIME_STATE;
}
static int advance_alarms(void)
{
    for(unsigned i=0;i<FUN_TIME_ALARMS;++i){
        if(!timer.alarm[i].statistics.armed || timer.alarm[i].deadline>timer.now)continue;
        uint64_t due=1;
        if(timer.alarm[i].period){
            uint64_t skipped=(timer.now-timer.alarm[i].deadline)/timer.alarm[i].period;
            if(skipped==UINT64_MAX)return FUN_RUNTIME_OVERFLOW;
            due=skipped+1;
            if(due>(UINT64_MAX-timer.alarm[i].deadline)/timer.alarm[i].period)return FUN_RUNTIME_OVERFLOW;
            timer.alarm[i].deadline+=due*timer.alarm[i].period;
        }else timer.alarm[i].statistics.armed=0;
        fun_alarm_statistics *statistics=&timer.alarm[i].statistics;
        uint64_t coalesced=due-(statistics->pending?0u:1u);
        if(due>UINT64_MAX-statistics->expirations || due>UINT64_MAX-timer.alarm[i].occurrences ||
           coalesced>UINT64_MAX-statistics->coalesced)return FUN_RUNTIME_OVERFLOW;
        statistics->expirations+=due;statistics->coalesced+=coalesced;
        timer.alarm[i].occurrences+=due;statistics->pending=1;
    }
    return 0;
}
static void interrupt(void *context)
{
    (void)context;TRACE(1);
    FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);
    int result=sample();
    if(!result){
        if(timer.statistics.interrupts==UINT64_MAX)result=FUN_RUNTIME_OVERFLOW;
        else ++timer.statistics.interrupts;
    }
    if(!result && timer.guard){
        if(timer.statistics.guard_interrupts==UINT64_MAX)result=FUN_RUNTIME_OVERFLOW;
        else ++timer.statistics.guard_interrupts;
    }
    if(!result && timer.now>=timer.next_tick){
        uint64_t late=timer.now-timer.next_tick,due=late/FUN_TIME_TICK_US+1;
        if(due>UINT64_MAX-timer.statistics.ticks || due-1>UINT64_MAX-timer.statistics.missed_ticks ||
           due>(UINT64_MAX-timer.next_tick)/FUN_TIME_TICK_US)result=FUN_RUNTIME_OVERFLOW;
        else{
            timer.statistics.ticks+=due;timer.statistics.missed_ticks+=due-1;
            if(late>timer.statistics.maximum_lateness_us)timer.statistics.maximum_lateness_us=late;
            timer.next_tick+=due*FUN_TIME_TICK_US;result=advance_alarms();
        }
    }
    if(!result)result=arm_tick();
    if(result)fail(result);
    TRACE(0);
}
static void restore_clocks(void)
{
#ifdef FUN_TIME_FUNCTION_CLOCK
    if(timer.function_owned){
        update(FUN_TIME_FUNCTION_CLOCK,FUN_TIME_FUNCTION_CLOCK_MASK,timer.function_clock);
        timer.function_owned=0;
    }
#endif
    FUN_TIME_BARRIER();
    update(FUN_TIME_REGISTER_CLOCK,FUN_TIME_REGISTER_CLOCK_MASK|FUN_TIME_REGISTER_ISOLATE_MASK,timer.regclock);
    FUN_TIME_BARRIER();
    update(FUN_TIME_CLOCK,FUN_TIME_CLOCK_MASK,timer.clock);
    FUN_TIME_BARRIER();
}
int fun_time_init(uint32_t xtal_hz,unsigned line,unsigned priority)
{
    if(xtal_hz%1000000u || xtal_hz<2000000u || xtal_hz/1000000u>65536u)return FUN_RUNTIME_INVALID;
#ifdef FUN_TIME_APB_CLOCK
    if(xtal_hz!=24000000u && xtal_hz!=26000000u && xtal_hz!=40000000u)return FUN_RUNTIME_INVALID;
#elif defined(FUN_TIME_XTAL_HZ_PRIMARY)
    if(xtal_hz!=FUN_TIME_XTAL_HZ_PRIMARY && xtal_hz!=FUN_TIME_XTAL_HZ_SECONDARY)return FUN_RUNTIME_INVALID;
#endif
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_BUSY;
    if(token || timer.initialized || fun_irq_in_handler())goto done;
    uint32_t input_hz=xtal_hz;
#ifdef FUN_TIME_APB_CLOCK
    result=input_snapshot(xtal_hz,&input_hz,1);
    if(!result)result=input_snapshot(xtal_hz,&input_hz,0);
    if(result)goto done;
    timer.xtal_hz=xtal_hz;
    result=FUN_RUNTIME_BUSY;
#endif
    if(FUN_TIME_READ(FUN_TIME_RESET)&FUN_TIME_RESET_MASK)goto done;
    timer.clock=FUN_TIME_READ(FUN_TIME_CLOCK);
    update(FUN_TIME_CLOCK,FUN_TIME_CLOCK_MASK,FUN_TIME_CLOCK_MASK);
    FUN_TIME_BARRIER();
    timer.regclock=FUN_TIME_READ(FUN_TIME_REGISTER_CLOCK);
    /* Open register access first. Do not start a foreign timer by enabling its
     * functional gate before the active/configured-owner checks. */
    update(FUN_TIME_REGISTER_CLOCK,FUN_TIME_REGISTER_CLOCK_MASK&(1u<<31),FUN_TIME_REGISTER_CLOCK_MASK&(1u<<31));
    FUN_TIME_BARRIER();
#ifdef FUN_TIME_FUNCTION_CLOCK
    timer.function_owned=0;
#endif
    timer.config=FUN_TIME_READ(FUN_TIME_CONFIG);timer.int_enable=FUN_TIME_READ(FUN_TIME_INT_ENABLE);
    if((timer.config&(FUN_TIME_ENABLE|FUN_TIME_ALARM_ENABLE)) || (timer.int_enable&FUN_TIME_BUSY_INTERRUPTS) ||
       (FUN_TIME_READ(FUN_TIME_INT_RAW)&FUN_TIME_BUSY_INTERRUPTS) || (FUN_TIME_READ(FUN_TIME_WDT_CONFIG)&FUN_TIME_ENABLE)
#ifdef FUN_TIME_OTHER_CONFIG
       || (FUN_TIME_READ(FUN_TIME_OTHER_CONFIG)&(FUN_TIME_ENABLE|FUN_TIME_ALARM_ENABLE))
#endif
#ifdef FUN_TIME_LACT_CONFIG
       || (FUN_TIME_READ(FUN_TIME_LACT_CONFIG)&(FUN_TIME_ENABLE|FUN_TIME_ALARM_ENABLE))
#endif
       ){
        restore_clocks();goto done;
    }
    update(FUN_TIME_REGISTER_CLOCK,FUN_TIME_REGISTER_CLOCK_MASK|FUN_TIME_REGISTER_ISOLATE_MASK,FUN_TIME_REGISTER_CLOCK_MASK);
#ifdef FUN_TIME_FUNCTION_CLOCK
    timer.function_clock=FUN_TIME_READ(FUN_TIME_FUNCTION_CLOCK);timer.function_owned=1;
    update(FUN_TIME_FUNCTION_CLOCK,FUN_TIME_FUNCTION_CLOCK_MASK,FUN_TIME_FUNCTION_CLOCK_VALUE);
#endif
    FUN_TIME_BARRIER();
    result=capture(&timer.saved_counter);
    if(!result)result=fun_irq_bind(FUN_IRQ_TIMER_SOURCE,line,priority,interrupt,0,0);
    if(result){restore_clocks();goto done;}
    timer.alarm_low=FUN_TIME_READ(FUN_TIME_ALARM_LOW);timer.alarm_high=FUN_TIME_READ(FUN_TIME_ALARM_HIGH);
    timer.load_low=FUN_TIME_READ(FUN_TIME_LOAD_LOW);timer.load_high=FUN_TIME_READ(FUN_TIME_LOAD_HIGH);
    timer.line=line;timer.now=timer.native=0;timer.next_tick=FUN_TIME_TICK_US;
    timer.polling=timer.cursor=timer.guard=timer.suspended=0;timer.statistics=(fun_time_statistics){.input_hz=input_hz};
    for(unsigned i=0;i<FUN_TIME_ALARMS;++i)timer.alarm[i].statistics=(fun_alarm_statistics){0},timer.alarm[i].occurrences=0;
    uint32_t divider=input_hz/1000000u;
    FUN_TIME_WRITE(FUN_TIME_CONFIG,FUN_TIME_XTAL|FUN_TIME_INCREASE|FUN_TIME_CONFIG_FIXED|((divider&65535u)<<FUN_TIME_DIVIDER_SHIFT));
#if FUN_TIME_DIVIDER_RESET
    update(FUN_TIME_CONFIG,FUN_TIME_DIVIDER_RESET,FUN_TIME_DIVIDER_RESET);
#endif
    FUN_TIME_WRITE(FUN_TIME_LOAD_LOW,0);FUN_TIME_WRITE(FUN_TIME_LOAD_HIGH,0);FUN_TIME_WRITE(FUN_TIME_LOAD,1u);
    FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);update(FUN_TIME_INT_ENABLE,1u,1u);
    update(FUN_TIME_CONFIG,FUN_TIME_ENABLE,FUN_TIME_ENABLE);timer.initialized=1;
    result=sample();if(!result)result=arm_tick();
    if(result){fail(result);(void)fun_time_deinit();}
done:
    fun_irq_restore(token);return result;
}
int fun_time_deinit(void)
{
    fun_critical_token token=fun_irq_save();int result=0;
    if(!timer.initialized)result=FUN_RUNTIME_STATE;
    else if(timer.polling || fun_irq_in_handler())result=FUN_RUNTIME_BUSY;
    else{
        update(FUN_TIME_CONFIG,FUN_TIME_ENABLE|FUN_TIME_ALARM_ENABLE,0);
        update(FUN_TIME_INT_ENABLE,1u,0);FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);
        for(unsigned i=0;i<FUN_TIME_ALARMS;++i){
            uint64_t pending=timer.alarm[i].occurrences;
            if(pending>UINT64_MAX-timer.alarm[i].statistics.cancelled){
                timer.alarm[i].statistics.cancelled=UINT64_MAX;
                timer.statistics.error=result=FUN_RUNTIME_OVERFLOW;
            }else timer.alarm[i].statistics.cancelled+=pending;
            timer.alarm[i].occurrences=0;
            timer.alarm[i].statistics.pending=timer.alarm[i].statistics.armed=0;
        }
        int status=fun_irq_unbind(timer.line);if(!result)result=status;
        FUN_TIME_WRITE(FUN_TIME_LOAD_LOW,(uint32_t)timer.saved_counter);
        FUN_TIME_WRITE(FUN_TIME_LOAD_HIGH,(uint32_t)(timer.saved_counter>>32));FUN_TIME_WRITE(FUN_TIME_LOAD,1u);
        FUN_TIME_WRITE(FUN_TIME_LOAD_LOW,timer.load_low);FUN_TIME_WRITE(FUN_TIME_LOAD_HIGH,timer.load_high);
        FUN_TIME_WRITE(FUN_TIME_ALARM_LOW,timer.alarm_low);FUN_TIME_WRITE(FUN_TIME_ALARM_HIGH,timer.alarm_high);
        update(FUN_TIME_INT_ENABLE,1u,timer.int_enable);
        FUN_TIME_WRITE(FUN_TIME_CONFIG,timer.config);restore_clocks();timer.initialized=timer.suspended=0;
    }
    fun_irq_restore(token);return result;
}
int fun_time_now(uint64_t *out)
{
    if(!out)return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(timer.initialized){
        result=timer.suspended?FUN_RUNTIME_BUSY:timer.statistics.error;
        if(!result){result=sample();if(result)fail(result);else *out=timer.now;}
    }
    fun_irq_restore(token);return result;
}
int fun_time_sleep_prepare(void)
{
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(token || fun_irq_in_handler() || timer.polling || timer.suspended)result=FUN_RUNTIME_BUSY;
    else if(timer.initialized){
        result=timer.statistics.error;
        if(!result){
            /* Stop first, then capture: no active microseconds are silently
             * lost between the final sample and disabling the counter. */
            update(FUN_TIME_CONFIG,FUN_TIME_ENABLE|FUN_TIME_ALARM_ENABLE,0);
            update(FUN_TIME_INT_ENABLE,1u,0);FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);
            FUN_TIME_BARRIER();
            result=sample();
            if(result)fail(result);else timer.suspended=1;
        }
    }
    fun_irq_restore(token);return result;
}
int fun_time_sleep_compensate(uint64_t slept_us)
{
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(token || fun_irq_in_handler() || timer.polling)result=FUN_RUNTIME_BUSY;
    else if(timer.initialized && timer.suspended){
        result=timer.statistics.error;
        uint64_t native=0;
        if(!result && (slept_us>UINT64_MAX-timer.now ||
                       timer.now+slept_us>UINT64_MAX-FUN_TIME_TICK_US))result=FUN_RUNTIME_OVERFLOW;
        if(!result)result=capture(&native);
        if(!result){
            timer.now+=slept_us;timer.native=native;
            timer.next_tick=timer.now+FUN_TIME_TICK_US;
            result=advance_alarms();
        }
        if(!result){
            FUN_TIME_WRITE(FUN_TIME_INT_CLEAR,1u);update(FUN_TIME_INT_ENABLE,1u,1u);
            update(FUN_TIME_CONFIG,FUN_TIME_ENABLE,FUN_TIME_ENABLE);
            FUN_TIME_BARRIER();
            result=arm_tick();
        }
        if(result)fail(result);
        timer.suspended=0;
    }
    fun_irq_restore(token);return result;
}
int fun_time_alarm_set(unsigned slot,uint64_t deadline,uint64_t period,fun_alarm_callback callback,void *context)
{
    if(slot>=FUN_TIME_ALARMS || !callback || (period && period<FUN_TIME_TICK_US))return FUN_RUNTIME_INVALID;
    if(period>UINT64_MAX-deadline)return FUN_RUNTIME_OVERFLOW;
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(timer.suspended)result=FUN_RUNTIME_BUSY;
    else if(timer.initialized && !timer.statistics.error){
        uint64_t pending=timer.alarm[slot].occurrences;
        if(pending>UINT64_MAX-timer.alarm[slot].statistics.cancelled)result=FUN_RUNTIME_OVERFLOW;
        else{
            timer.alarm[slot].statistics.cancelled+=pending;
            timer.alarm[slot].statistics.pending=0;timer.alarm[slot].occurrences=0;
            timer.alarm[slot].callback=callback;timer.alarm[slot].context=context;
            timer.alarm[slot].deadline=deadline;timer.alarm[slot].period=period;
            timer.alarm[slot].statistics.armed=1;result=0;
        }
    }
    fun_irq_restore(token);return result;
}
int fun_time_alarm_cancel(unsigned slot)
{
    if(slot>=FUN_TIME_ALARMS)return FUN_RUNTIME_INVALID;
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(timer.suspended)result=FUN_RUNTIME_BUSY;
    else if(timer.initialized){
        uint64_t pending=timer.alarm[slot].occurrences;
        if(pending>UINT64_MAX-timer.alarm[slot].statistics.cancelled)result=FUN_RUNTIME_OVERFLOW;
        else{
            timer.alarm[slot].statistics.cancelled+=pending;
            timer.alarm[slot].statistics.pending=timer.alarm[slot].statistics.armed=0;
            timer.alarm[slot].occurrences=0;result=0;
        }
    }
    fun_irq_restore(token);return result;
}
int fun_time_poll(unsigned budget,unsigned *called)
{
    if(called)*called=0;
    if(!budget || !called)return FUN_RUNTIME_INVALID;
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
    fun_critical_token token=fun_irq_save();int result=0;
    if(!timer.initialized)result=FUN_RUNTIME_STATE;
    else if(timer.polling || timer.suspended)result=FUN_RUNTIME_BUSY;
    else if(timer.statistics.error)result=timer.statistics.error;
    if(result){fun_irq_restore(token);return result;}
    timer.polling=1;fun_irq_restore(token);
    for(unsigned scanned=0;scanned<FUN_TIME_ALARMS && *called<budget;++scanned){
        token=fun_irq_save();
        if(timer.statistics.error){result=timer.statistics.error;fun_irq_restore(token);break;}
        unsigned slot=timer.cursor;
        timer.cursor=(slot+1u)%FUN_TIME_ALARMS;
        fun_alarm_callback callback=timer.alarm[slot].callback;void *context=timer.alarm[slot].context;
        uint64_t occurrences=timer.alarm[slot].occurrences;
        if(occurrences){
            if(timer.alarm[slot].statistics.callbacks==UINT64_MAX){result=FUN_RUNTIME_OVERFLOW;fun_irq_restore(token);break;}
            timer.alarm[slot].occurrences=0;timer.alarm[slot].statistics.pending=0;
            ++timer.alarm[slot].statistics.callbacks;
        }
        fun_irq_restore(token);
        if(occurrences){++*called;callback(context,occurrences);}
    }
    token=fun_irq_save();timer.polling=0;fun_irq_restore(token);return result;
}
int fun_time_statistics_get(fun_time_statistics *out)
{
    if(!out)return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();*out=timer.statistics;
    fun_irq_restore(token);return 0;
}
int fun_time_alarm_statistics_get(unsigned slot,fun_alarm_statistics *out)
{
    if(slot>=FUN_TIME_ALARMS || !out)return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();*out=timer.alarm[slot].statistics;
    fun_irq_restore(token);return 0;
}

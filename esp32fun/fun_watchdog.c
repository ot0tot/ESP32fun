/* SPDX-License-Identifier: MIT */
#include "fun_watchdog.h"

static int valid(const fun_watchdog *s)
{
    if(!s || !s->slots || !s->capacity || s->capacity>32 || !s->required ||
       !s->backend.arm || !s->backend.feed || !s->backend.disarm ||
       !s->backend.in_isr)return 0;
    return s->capacity==32 || !(s->required >> s->capacity);
}
static int enter(fun_watchdog *s)
{
    if(!valid(s))return FUN_RUNTIME_INVALID;
    if(s->busy)return FUN_RUNTIME_BUSY;
    if(s->backend.in_isr(s->backend.context))return FUN_RUNTIME_STATE;
    s->busy=1;
    return FUN_RUNTIME_OK;
}
static int fault(fun_watchdog *s, unsigned reason, int result)
{
    if(s->state!=FUN_WATCHDOG_FAULTED)s->fault=reason;
    s->state=FUN_WATCHDOG_FAULTED;
    return result;
}
static int advance(fun_watchdog *s, uint64_t now)
{
    if(s->state!=FUN_WATCHDOG_RUNNING)return FUN_RUNTIME_STATE;
    if(now<s->last_now)return fault(s,FUN_WATCHDOG_CLOCK,FUN_RUNTIME_STATE);
    s->last_now=now;
    uint32_t missed=0;
    for(size_t i=0;i<s->capacity;++i)
        if((s->required & (UINT32_C(1)<<i)) &&
           now-s->slots[i].last_progress>=s->slots[i].deadline_us)
            missed|=UINT32_C(1)<<i;
    if(missed){
        s->missed=missed;
        return fault(s,FUN_WATCHDOG_MISSED,FUN_RUNTIME_TIMEOUT);
    }
    return FUN_RUNTIME_OK;
}
int fun_watchdog_init(fun_watchdog *s, fun_watchdog_slot *slots, size_t capacity,
                      uint32_t required, uint32_t requested_us,
                      const fun_watchdog_backend *backend)
{
    if(!s || !slots || !capacity || capacity>32 || !required || !requested_us ||
       (capacity<32 && (required>>capacity)) || !backend || !backend->arm ||
       !backend->feed || !backend->disarm || !backend->in_isr)
        return FUN_RUNTIME_INVALID;
    for(size_t i=0;i<capacity;++i)
        if((required & (UINT32_C(1)<<i)) &&
           (!slots[i].deadline_us || slots[i].deadline_us>=requested_us))
            return FUN_RUNTIME_INVALID;
    *s=(fun_watchdog){.slots=slots,.capacity=capacity,.backend=*backend,
                     .required=required,.requested_us=requested_us};
    return FUN_RUNTIME_OK;
}
int fun_watchdog_start(fun_watchdog *s, uint64_t now)
{
    int result=enter(s);
    if(result)return result;
    if(s->state!=FUN_WATCHDOG_STOPPED){s->busy=0;return FUN_RUNTIME_STATE;}
    s->last_now=now;s->last_feed=now;s->feeds=0;
    s->progress=0;s->missed=0;s->external_code=0;s->fault=FUN_WATCHDOG_HEALTHY;
    s->actual_us=0;
    uint32_t minimum=0;
    for(size_t i=0;i<s->capacity;++i){
        s->slots[i].last_progress=now;
        if((s->required & (UINT32_C(1)<<i)) && s->slots[i].deadline_us>minimum)
            minimum=s->slots[i].deadline_us;
    }
    result=s->backend.arm(s->backend.context,s->requested_us,&s->actual_us);
    s->backend_result=result;
    if(result || s->actual_us>s->requested_us || s->actual_us<=minimum){
        result=fault(s,FUN_WATCHDOG_BACKEND,FUN_RUNTIME_STATE);
    } else s->state=FUN_WATCHDOG_RUNNING;
    s->busy=0;
    return result;
}
int fun_watchdog_heartbeat(fun_watchdog *s, size_t slot, uint64_t now)
{
    int result=enter(s);
    if(result)return result;
    if(slot>=s->capacity || !(s->required & (UINT32_C(1)<<slot)))
        result=FUN_RUNTIME_INVALID;
    else if(!(result=advance(s,now))){
        s->slots[slot].last_progress=now;
        s->progress|=UINT32_C(1)<<slot;
    }
    s->busy=0;
    return result;
}
int fun_watchdog_poll(fun_watchdog *s, uint64_t now)
{
    int result=enter(s);
    if(result)return result;
    result=advance(s,now);
    if(!result && s->progress==s->required && now>s->last_feed){
        if(s->feeds==UINT64_MAX)result=fault(s,FUN_WATCHDOG_COUNTER,FUN_RUNTIME_OVERFLOW);
        else {
            s->backend_result=s->backend.feed(s->backend.context);
            if(s->backend_result)result=fault(s,FUN_WATCHDOG_BACKEND,FUN_RUNTIME_STATE);
            else {++s->feeds;s->last_feed=now;s->progress=0;}
        }
    }
    s->busy=0;
    return result;
}
int fun_watchdog_trip(fun_watchdog *s, uint32_t code)
{
    int result=enter(s);
    if(result)return result;
    if(!code)result=FUN_RUNTIME_INVALID;
    else if(s->state!=FUN_WATCHDOG_RUNNING)result=FUN_RUNTIME_STATE;
    else {s->external_code=code;result=fault(s,FUN_WATCHDOG_EXTERNAL,FUN_RUNTIME_STATE);}
    s->busy=0;
    return result;
}
int fun_watchdog_stop(fun_watchdog *s)
{
    int result=enter(s);
    if(result)return result;
    if(s->state!=FUN_WATCHDOG_STOPPED){
        s->backend_result=s->backend.disarm(s->backend.context);
        if(s->backend_result)result=fault(s,FUN_WATCHDOG_BACKEND,FUN_RUNTIME_STATE);
        else {s->state=FUN_WATCHDOG_STOPPED;s->progress=0;}
    }
    s->busy=0;
    return result;
}

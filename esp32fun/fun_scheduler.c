/* SPDX-License-Identifier: MIT */
#include "fun_scheduler.h"
static int valid(const fun_scheduler *s)
{
    return s && s->tasks && s->now && s->capacity &&
        s->capacity <= SIZE_MAX / sizeof(fun_task) && s->cursor < s->capacity;
}
int fun_scheduler_init(fun_scheduler *s, fun_task *tasks, size_t capacity,
                       fun_now_us now, void *context)
{
    if(!s || !tasks || !capacity || capacity > SIZE_MAX / sizeof(fun_task) || !now)
        return FUN_RUNTIME_INVALID;
    for(size_t i=0;i<capacity;++i)tasks[i]=(fun_task){0};
    s->tasks=tasks;s->capacity=capacity;s->cursor=0;s->now=now;
    s->clock_context=context;s->last_now=now(context);s->dispatching=0;
    return FUN_RUNTIME_OK;
}
int fun_scheduler_submit(fun_scheduler *s, size_t slot, fun_task_callback callback,
                         void *context, uint64_t deadline, uint64_t period)
{
    if(!valid(s) || slot>=s->capacity || !callback)return FUN_RUNTIME_INVALID;
    fun_task *t=s->tasks+slot;
    t->callback=callback;t->context=context;t->deadline=deadline;t->period=period;t->armed=1;
    return FUN_RUNTIME_OK;
}
int fun_scheduler_cancel(fun_scheduler *s, size_t slot)
{
    if(!valid(s) || slot>=s->capacity)return FUN_RUNTIME_INVALID;
    s->tasks[slot].armed=0;return FUN_RUNTIME_OK;
}
int fun_scheduler_dispatch(fun_scheduler *s, size_t budget, size_t *called)
{
    if(called)*called=0;
    if(!valid(s) || !budget || !called)return FUN_RUNTIME_INVALID;
    if(s->dispatching)return FUN_RUNTIME_BUSY;
    s->dispatching=1;int result=FUN_RUNTIME_OK;
    for(size_t scanned=0;scanned<s->capacity && *called<budget;++scanned){
        uint64_t now=s->now(s->clock_context);
        if(now<s->last_now){result=FUN_RUNTIME_STATE;break;}
        s->last_now=now;
        fun_task *t=s->tasks+s->cursor;
        if(++s->cursor==s->capacity)s->cursor=0;
        if(!t->armed || t->deadline>now)continue;
        if(!t->callback){result=FUN_RUNTIME_STATE;break;}
        uint64_t late=now-t->deadline,missed=t->period ? late/t->period : 0;
        if(t->calls==UINT64_MAX || missed>UINT64_MAX-t->missed){
            t->armed=0;result=FUN_RUNTIME_OVERFLOW;continue;
        }
        fun_task_callback callback=t->callback;void *context=t->context;
        if(!t->period)t->armed=0;
        else if(missed==UINT64_MAX || missed+1>(UINT64_MAX-t->deadline)/t->period){
            t->armed=0;result=FUN_RUNTIME_OVERFLOW;
        } else t->deadline+=(missed+1)*t->period;
        ++t->calls;t->missed+=missed;
        if(late>t->maximum_lateness)t->maximum_lateness=late;
        ++*called;callback(context);
    }
    s->dispatching=0;return result;
}
int fun_scheduler_next_deadline(const fun_scheduler *s, uint64_t *deadline_us,
                                unsigned *has_armed)
{
    if(deadline_us)*deadline_us=UINT64_MAX;
    if(has_armed)*has_armed=0;
    if(!valid(s) || !deadline_us || !has_armed)return FUN_RUNTIME_INVALID;
    uint64_t earliest=UINT64_MAX;unsigned found=0;
    for(size_t i=0;i<s->capacity;++i){
        const fun_task *t=s->tasks+i;
        if(!t->armed)continue;
        if(!found || t->deadline<earliest){earliest=t->deadline;found=1;}
    }
    *deadline_us=earliest;*has_armed=found;
    return FUN_RUNTIME_OK;
}
int fun_scheduler_wake(fun_scheduler *s, uint64_t wake_now_us, size_t *resynced)
{
    if(resynced)*resynced=0;
    if(!valid(s))return FUN_RUNTIME_INVALID;
    if(s->dispatching)return FUN_RUNTIME_BUSY;
    if(wake_now_us<s->last_now)return FUN_RUNTIME_STATE;
    s->last_now=wake_now_us;
    size_t adjusted=0;
    for(size_t i=0;i<s->capacity;++i){
        fun_task *t=s->tasks+i;
        if(t->armed && t->period && t->deadline<wake_now_us){
            t->deadline=wake_now_us;
            ++adjusted;
        }
    }
    if(resynced)*resynced=adjusted;
    return FUN_RUNTIME_OK;
}

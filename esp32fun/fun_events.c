/* SPDX-License-Identifier: MIT */
#include "fun_events.h"
static int valid(const fun_event_queue *q)
{
    return q && q->storage && q->capacity &&
        q->capacity <= SIZE_MAX / sizeof(fun_event) && q->head < q->capacity &&
        q->tail < q->capacity && q->count <= q->capacity &&
        (!!q->critical.enter == !!q->critical.leave);
}
static fun_critical_token enter(fun_event_queue *q)
{ return q->critical.enter ? q->critical.enter(q->critical.context) : 0; }
static void leave(fun_event_queue *q, fun_critical_token token)
{ if(q->critical.leave)q->critical.leave(q->critical.context, token); }
int fun_event_queue_init(fun_event_queue *q, fun_event *storage, size_t capacity,
                         const fun_critical_section *critical)
{
    if(!q || !storage || !capacity || capacity > SIZE_MAX / sizeof(fun_event) ||
       (critical && (!!critical->enter != !!critical->leave)))return FUN_RUNTIME_INVALID;
    q->storage=storage;q->capacity=capacity;q->head=q->tail=q->count=0;
    q->critical=critical ? *critical : (fun_critical_section){0};
    return FUN_RUNTIME_OK;
}
int fun_event_push(fun_event_queue *q, fun_event event)
{
    /* Only immutable initialization fields may be inspected before locking. */
    if(!q || !q->storage || !q->capacity ||
       (!!q->critical.enter != !!q->critical.leave))return FUN_RUNTIME_INVALID;
    fun_critical_token token=enter(q);int result=FUN_RUNTIME_OK;
    if(!valid(q))result=FUN_RUNTIME_STATE;
    else if(q->count==q->capacity)result=FUN_RUNTIME_FULL;
    else {q->storage[q->tail]=event;if(++q->tail==q->capacity)q->tail=0;++q->count;}
    leave(q,token);return result;
}
int fun_event_pop(fun_event_queue *q, fun_event *event)
{
    if(!q || !event || !q->storage || !q->capacity ||
       (!!q->critical.enter != !!q->critical.leave))return FUN_RUNTIME_INVALID;
    fun_critical_token token=enter(q);int result=FUN_RUNTIME_OK;
    if(!valid(q))result=FUN_RUNTIME_STATE;
    else if(!q->count)result=FUN_RUNTIME_EMPTY;
    else {*event=q->storage[q->head];if(++q->head==q->capacity)q->head=0;--q->count;}
    leave(q,token);return result;
}
int fun_event_count(fun_event_queue *q, size_t *count)
{
    if(!q || !count || !q->storage || !q->capacity ||
       (!!q->critical.enter != !!q->critical.leave))return FUN_RUNTIME_INVALID;
    fun_critical_token token=enter(q);int result=FUN_RUNTIME_OK;
    if(!valid(q))result=FUN_RUNTIME_STATE;else *count=q->count;
    leave(q,token);return result;
}

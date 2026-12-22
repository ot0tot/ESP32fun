/* SPDX-License-Identifier: MIT */
#ifndef FUN_EVENTS_H
#define FUN_EVENTS_H
#include "fun_runtime.h"
#if !FUN_USE_EVENTS
#error "Enable the events feature when using fun_events.h"
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* value is copied; any memory it points to remains owned by the caller. */
typedef struct { uint32_t tag; uintptr_t value; } fun_event;
typedef struct {
    fun_event *storage;
    size_t capacity, head, tail, count;
    fun_critical_section critical;
} fun_event_queue;
int fun_event_queue_init(fun_event_queue *q, fun_event *storage, size_t capacity,
                         const fun_critical_section *critical);
/* FULL does not overwrite an existing event; EMPTY does not change *event.
 * ISR access requires a correct nonblocking critical-section pair. With NULL
 * callbacks this is a cooperative queue, not an interrupt/multicore primitive. */
int fun_event_push(fun_event_queue *q, fun_event event);
int fun_event_pop(fun_event_queue *q, fun_event *event);
int fun_event_count(fun_event_queue *q, size_t *count);
#ifdef __cplusplus
}
#endif
#endif

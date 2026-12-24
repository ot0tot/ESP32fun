/* SPDX-License-Identifier: MIT */
#ifndef FUN_SCHEDULER_H
#define FUN_SCHEDULER_H
#include "fun_runtime.h"
#if !FUN_USE_SCHEDULER
#error "Enable the scheduler feature when using fun_scheduler.h"
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef void (*fun_task_callback)(void *context);
typedef uint64_t (*fun_now_us)(void *context);
typedef struct {
    fun_task_callback callback;
    void *context;
    uint64_t deadline, period, calls, missed, maximum_lateness;
    unsigned armed;
} fun_task;
typedef struct {
    fun_task *tasks;
    size_t capacity, cursor;
    fun_now_us now;
    void *clock_context;
    uint64_t last_now;
    unsigned dispatching;
} fun_scheduler;
/* All operations run in the owning main/task context, never concurrently from
 * an ISR. Use an event queue to request work from an ISR. Caller owns all memory
 * and must not reinitialize or alter it while a dispatch is active. */
int fun_scheduler_init(fun_scheduler *s, fun_task *tasks, size_t capacity,
                       fun_now_us now, void *clock_context);
/* Replaces this slot's callback/deadline; statistics survive replacement.
 * period=0 is one-shot. Past deadlines are due immediately. */
int fun_scheduler_submit(fun_scheduler *s, size_t slot, fun_task_callback callback,
                         void *context, uint64_t deadline, uint64_t period);
int fun_scheduler_cancel(fun_scheduler *s, size_t slot);
/* A bounded round-robin scan runs each eligible slot at most once. Budget may
 * be below capacity; the cursor resumes next time, preventing a due task from
 * monopolizing dispatch. There are no task stacks, priorities or preemption.
 * Periodic overrun skips old periods and counts misses; it never catches up
 * indefinitely. A backwards clock or counter/deadline overflow is an error. */
int fun_scheduler_dispatch(fun_scheduler *s, size_t budget, size_t *called);
/* Reports the earliest deadline among armed tasks without mutating scheduler
 * state or reading the clock. When no task is armed, *has_armed is 0 and
 * *deadline_us is UINT64_MAX. */
int fun_scheduler_next_deadline(const fun_scheduler *s, uint64_t *deadline_us,
                                unsigned *has_armed);
/* Resynchronizes scheduler time after a planned sleep interval. Rejects a
 * backwards clock (wake_now_us < last_now). Armed periodic tasks whose
 * deadline elapsed during sleep are aligned to wake_now_us so planned sleep
 * does not trigger catch-up bursts or false overrun misses; armed one-shot
 * tasks remain due as scheduled. */
int fun_scheduler_wake(fun_scheduler *s, uint64_t wake_now_us, size_t *resynced);
#ifdef __cplusplus
}
#endif
#endif

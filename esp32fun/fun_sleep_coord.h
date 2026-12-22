/* SPDX-License-Identifier: MIT
 * Portable sleep coordinator and scheduler idle integration.
 *
 * Header-only, caller-owned storage, no heap allocation, no direct hardware
 * register dependencies. Coordinates fun_resource guards (DMA, flash, OTA,
 * radio) and ordered subsystem suspend/resume hooks around any sleep backend
 * callback (e.g. fun_sleep_deep(), WFI idle, or a host clock-advance model).
 *
 * Contract
 * - Sleep is refused with FUN_RUNTIME_BUSY before any hook runs while any
 *   registered fun_resource has an active owner.
 * - Suspend hooks run in registration order. A nonzero return stops entry,
 *   resumes every previously suspended hook in reverse order, and returns
 *   that negative error (or FUN_RUNTIME_BUSY for positive returns).
 * - If the sleep backend returns (normal wake or entry error), all suspended
 *   hooks are resumed in reverse order before returning to the caller.
 * - Intervals shorter than min_sleep_us return FUN_RUNTIME_EMPTY without
 *   invoking hooks or the backend; intervals longer than max_sleep_us are
 *   clamped to max_sleep_us.
 * - When fun_scheduler.h is included before this header, fun_sleep_coord_idle()
 *   computes the sleep budget from fun_scheduler_next_deadline() and calls
 *   fun_scheduler_wake() on return so planned sleep does not trigger periodic
 *   catch-up storms.
 */
#ifndef FUN_SLEEP_COORD_H
#define FUN_SLEEP_COORD_H
#include <stddef.h>
#include <stdint.h>
#include "fun_async.h"
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_SLEEP_COORD_MAX_RESOURCES 16u
#define FUN_SLEEP_COORD_MAX_HOOKS 16u

typedef struct {
    int (*suspend)(void *context);
    void (*resume)(void *context);
    void *context;
    const char *name;
} fun_sleep_coord_hook;

/* Backend callback that enters sleep for at most duration_us microseconds.
 * On return after wake, writes the elapsed microseconds to *actual_slept_us
 * (may be <= or > duration_us) and returns FUN_RUNTIME_OK. On entry failure
 * (e.g. pending wake pin or unsupported target), returns a negative error. */
typedef int (*fun_sleep_enter_fn)(uint64_t duration_us, uint64_t *actual_slept_us,
                                  void *context);

typedef struct {
    uint32_t attempts;
    uint32_t entered;
    uint32_t busy_refusals;
    uint32_t hook_refusals;
    uint32_t enter_failures;
    uint32_t rollbacks;
    uint32_t short_skips;
    uint64_t total_slept_us;
} fun_sleep_coord_stats;

typedef struct {
    fun_resource *resources[FUN_SLEEP_COORD_MAX_RESOURCES];
    unsigned resource_count;
    fun_sleep_coord_hook hooks[FUN_SLEEP_COORD_MAX_HOOKS];
    unsigned hook_count;
    uint64_t min_sleep_us;
    uint64_t max_sleep_us;
    fun_sleep_coord_stats stats;
    unsigned in_sleep;
} fun_sleep_coord;

static inline int fun_sleep_coord_init(fun_sleep_coord *c, uint64_t min_sleep_us,
                                       uint64_t max_sleep_us)
{
    if (!c || !max_sleep_us || min_sleep_us > max_sleep_us)
        return FUN_RUNTIME_INVALID;
    *c = (fun_sleep_coord){0};
    c->min_sleep_us = min_sleep_us;
    c->max_sleep_us = max_sleep_us;
    return FUN_RUNTIME_OK;
}

static inline int fun_sleep_coord_add_resource(fun_sleep_coord *c, fun_resource *r)
{
    if (!c || !r) return FUN_RUNTIME_INVALID;
    if (c->in_sleep) return FUN_RUNTIME_BUSY;
    for (unsigned i = 0; i < c->resource_count; ++i)
        if (c->resources[i] == r) return FUN_RUNTIME_INVALID;
    if (c->resource_count >= FUN_SLEEP_COORD_MAX_RESOURCES) return FUN_RUNTIME_FULL;
    c->resources[c->resource_count++] = r;
    return FUN_RUNTIME_OK;
}

static inline int fun_sleep_coord_remove_resource(fun_sleep_coord *c,
                                                  const fun_resource *r)
{
    if (!c || !r) return FUN_RUNTIME_INVALID;
    if (c->in_sleep) return FUN_RUNTIME_BUSY;
    for (unsigned i = 0; i < c->resource_count; ++i) {
        if (c->resources[i] == r) {
            for (unsigned j = i + 1u; j < c->resource_count; ++j)
                c->resources[j - 1u] = c->resources[j];
            c->resources[--c->resource_count] = 0;
            return FUN_RUNTIME_OK;
        }
    }
    return FUN_RUNTIME_STATE;
}

static inline int fun_sleep_coord_add_hook(fun_sleep_coord *c,
                                           fun_sleep_coord_hook hook)
{
    if (!c || !hook.suspend || !hook.resume) return FUN_RUNTIME_INVALID;
    if (c->in_sleep) return FUN_RUNTIME_BUSY;
    if (c->hook_count >= FUN_SLEEP_COORD_MAX_HOOKS) return FUN_RUNTIME_FULL;
    c->hooks[c->hook_count++] = hook;
    return FUN_RUNTIME_OK;
}

static inline int fun_sleep_coord_can_sleep(const fun_sleep_coord *c)
{
    if (!c) return FUN_RUNTIME_INVALID;
    if (c->in_sleep) return FUN_RUNTIME_BUSY;
    for (unsigned i = 0; i < c->resource_count; ++i)
        if (c->resources[i]->owner != 0) return FUN_RUNTIME_BUSY;
    return FUN_RUNTIME_OK;
}

static inline void fun_sleep_coord_resume_(const fun_sleep_coord *c, unsigned completed)
{
    while (completed) {
        --completed;
        c->hooks[completed].resume(c->hooks[completed].context);
    }
}

static inline int fun_sleep_coord_run(fun_sleep_coord *c, uint64_t requested_us,
                                      fun_sleep_enter_fn enter, void *enter_ctx,
                                      uint64_t *actual_slept_us)
{
    if (actual_slept_us) *actual_slept_us = 0;
    if (!c || !enter || !c->max_sleep_us) return FUN_RUNTIME_INVALID;
    if (c->in_sleep) return FUN_RUNTIME_BUSY;
    if (requested_us < c->min_sleep_us) {
        ++c->stats.short_skips;
        return FUN_RUNTIME_EMPTY;
    }
    uint64_t effective_us = requested_us > c->max_sleep_us ? c->max_sleep_us : requested_us;
    ++c->stats.attempts;
    for (unsigned i = 0; i < c->resource_count; ++i) {
        if (c->resources[i]->owner != 0) {
            ++c->stats.busy_refusals;
            return FUN_RUNTIME_BUSY;
        }
    }
    c->in_sleep = 1;
    unsigned completed = 0;
    for (unsigned i = 0; i < c->hook_count; ++i) {
        int r = c->hooks[i].suspend(c->hooks[i].context);
        if (r != 0) {
            ++c->stats.hook_refusals;
            if (completed) ++c->stats.rollbacks;
            fun_sleep_coord_resume_(c, completed);
            c->in_sleep = 0;
            return r > 0 ? FUN_RUNTIME_BUSY : r;
        }
        ++completed;
    }
    uint64_t slept = 0;
    int er = enter(effective_us, &slept, enter_ctx);
    fun_sleep_coord_resume_(c, completed);
    c->in_sleep = 0;
    if (er != FUN_RUNTIME_OK) {
        ++c->stats.enter_failures;
        if (completed) ++c->stats.rollbacks;
        return er > 0 ? FUN_RUNTIME_STATE : er;
    }
    ++c->stats.entered;
    if (slept <= UINT64_MAX - c->stats.total_slept_us)
        c->stats.total_slept_us += slept;
    else
        c->stats.total_slept_us = UINT64_MAX;
    if (actual_slept_us) *actual_slept_us = slept;
    return FUN_RUNTIME_OK;
}

#ifdef FUN_SCHEDULER_H
static inline int fun_sleep_coord_idle(fun_sleep_coord *c, fun_scheduler *s,
                                       uint64_t default_idle_us,
                                       fun_sleep_enter_fn enter, void *enter_ctx,
                                       uint64_t *actual_slept_us, size_t *resynced)
{
    if (actual_slept_us) *actual_slept_us = 0;
    if (resynced) *resynced = 0;
    if (!c || !s || !s->now || !enter) return FUN_RUNTIME_INVALID;
    if (s->dispatching || c->in_sleep) return FUN_RUNTIME_BUSY;
    uint64_t now = s->now(s->clock_context);
    if (now < s->last_now) return FUN_RUNTIME_STATE;
    s->last_now = now;
    uint64_t deadline = UINT64_MAX;
    unsigned has_armed = 0;
    int r = fun_scheduler_next_deadline(s, &deadline, &has_armed);
    if (r != FUN_RUNTIME_OK) return r;
    uint64_t budget_us = default_idle_us;
    if (has_armed) budget_us = deadline > now ? (deadline - now) : 0;
    uint64_t slept = 0;
    r = fun_sleep_coord_run(c, budget_us, enter, enter_ctx, &slept);
    if (r != FUN_RUNTIME_OK) return r;
    if (actual_slept_us) *actual_slept_us = slept;
    uint64_t wake_now = s->now(s->clock_context);
    return fun_scheduler_wake(s, wake_now, resynced);
}
#endif

#ifdef __cplusplus
}
#endif
#endif

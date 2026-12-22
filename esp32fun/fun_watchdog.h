/* SPDX-License-Identifier: MIT */
#ifndef FUN_WATCHDOG_H
#define FUN_WATCHDOG_H
#include "fun_runtime.h"
#if !FUN_USE_WATCHDOG
#error "Enable the watchdog feature when using fun_watchdog.h"
#endif
#ifdef __cplusplus
extern "C" {
#endif

enum { FUN_WATCHDOG_STOPPED, FUN_WATCHDOG_RUNNING, FUN_WATCHDOG_FAULTED };
enum {
    FUN_WATCHDOG_HEALTHY, FUN_WATCHDOG_MISSED, FUN_WATCHDOG_CLOCK,
    FUN_WATCHDOG_BACKEND, FUN_WATCHDOG_COUNTER, FUN_WATCHDOG_EXTERNAL
};

/* Hooks are bounded main-context operations. arm starts AND initially feeds
 * an independently clocked hardware watchdog, reporting its actual interval.
 * That interval must be <= the request and exceed every required deadline.
 * The request is an upper bound on the recovery interval, not a minimum.
 * feed restarts the full interval;
 * disarm releases ownership and must be retryable after a partial failure.
 * A failed hook may have changed hardware: the supervisor stops feeding, and
 * only explicit stop may disarm it. in_isr is a pure query, mandatory here.
 * Hooks must not allocate, print, wait for another task or call this object. */
typedef struct {
    int (*arm)(void *context, uint32_t requested_us, uint32_t *actual_us);
    int (*feed)(void *context);
    int (*disarm)(void *context);
    int (*in_isr)(void *context);
    void *context;
} fun_watchdog_backend;

typedef struct {
    uint32_t deadline_us;
    uint64_t last_progress;
} fun_watchdog_slot;

typedef struct {
    fun_watchdog_slot *slots;
    size_t capacity;
    fun_watchdog_backend backend;
    uint32_t required, progress, missed;
    uint32_t requested_us, actual_us, external_code;
    uint64_t last_now, last_feed, feeds;
    unsigned state, fault, busy;
    int backend_result;
} fun_watchdog;

/* Caller owns all memory. Initialize once before use; never reinitialize a
 * running/faulted instance. All calls, including heartbeat, are serialized in
 * one owning main/task context, never an ISR or another CPU. Deferred events
 * may report real work completed in an ISR. Do not heartbeat on its behalf
 * merely because the main loop is alive. Slots/configuration stay unchanged
 * until stop succeeds. Only required slots need a deadline; each must be
 * nonzero and less than requested_us. At most 32 slots; mask must be nonzero.
 * fun_watchdog_native.h provides the target MWDT adapter; its resource/clock
 * contract and physical qualification are separate from this common core. */
int fun_watchdog_init(fun_watchdog *s, fun_watchdog_slot *slots, size_t capacity,
                      uint32_t required, uint32_t requested_us,
                      const fun_watchdog_backend *backend);
int fun_watchdog_start(fun_watchdog *s, uint64_t now_us);
/* now_us is a monotonic sample taken in the owning context for each call.
 * A deadline is missed at age >= deadline_us. Late heartbeats cannot clear a
 * fault, even if submitted before poll. Backwards time also latches a fault.
 * Heartbeats never feed hardware. Every required slot must make new progress
 * between feeds; poll at the same timestamp cannot repeatedly feed hardware. */
int fun_watchdog_heartbeat(fun_watchdog *s, size_t slot, uint64_t now_us);
int fun_watchdog_poll(fun_watchdog *s, uint64_t now_us);
/* Explicit application failure, code must be nonzero. Leaves hardware armed. */
int fun_watchdog_trip(fun_watchdog *s, uint32_t code);
/* Explicit maintenance/recovery operation, never called automatically on fault.
 * A successful stop retains fault/missed/code diagnostics until next start.
 * The application must not call stop as part of its normal health polling. */
int fun_watchdog_stop(fun_watchdog *s);
#ifdef __cplusplus
}
#endif
#endif

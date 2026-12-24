/* SPDX-License-Identifier: MIT
 * Asynchronous operation and resource-ownership contracts for cooperative
 * drivers. Header-only, caller-owned storage, no heap, no interrupts.
 */
#ifndef FUN_ASYNC_H
#define FUN_ASYNC_H
#include "fun_runtime.h"
#ifdef __cplusplus
extern "C" {
#endif

/* One fun_resource stands for one physical thing that cannot be shared: a
 * peripheral, a DMA channel pair, a GPIO group or a bus. The application
 * defines each exactly once and passes the same object to every driver that
 * touches the hardware. A claim never waits and is never taken over. */
typedef struct {
    const void *owner;
    uint32_t claims, conflicts;
} fun_resource;

static inline int fun_resource_claim(fun_resource *resource, const void *owner)
{
    if (!resource || !owner) return FUN_RUNTIME_INVALID;
    if (resource->owner) { ++resource->conflicts; return FUN_RUNTIME_BUSY; }
    resource->owner = owner; ++resource->claims;
    return FUN_RUNTIME_OK;
}

/* Only the current owner can release. A foreign or repeated release is an
 * error and leaves ownership unchanged. */
static inline int fun_resource_release(fun_resource *resource, const void *owner)
{
    if (!resource || !owner) return FUN_RUNTIME_INVALID;
    if (resource->owner != owner) return FUN_RUNTIME_STATE;
    resource->owner = 0;
    return FUN_RUNTIME_OK;
}

enum {
    FUN_ASYNC_IDLE = 0,  /* never started, or zero-initialized */
    FUN_ASYNC_ACTIVE,    /* owns its resources; the backend may own hardware */
    FUN_ASYNC_DONE,      /* result is 0 and transferred is the whole request */
    FUN_ASYNC_CANCELLED, /* stopped by the caller */
    FUN_ASYNC_FAILED     /* result holds the backend error or FUN_RUNTIME_TIMEOUT */
};
#define FUN_ASYNC_PENDING 1
#define FUN_ASYNC_MAX_RESOURCES 4u
#define FUN_ASYNC_NO_DEADLINE UINT64_MAX

typedef struct fun_async_op fun_async_op;
typedef uint64_t (*fun_async_now)(void *context);

/* Backend rules. None of the three callbacks may wait for an external event
 * without a bound, allocate, or call fun_async_* on the same operation.
 *
 * start:  begin the transfer. Return 0, or a negative error after leaving the
 *         hardware idle. The core then releases the resources.
 * poll:   make bounded progress. Return FUN_ASYNC_PENDING, 0 when the whole
 *         request finished, or a negative error.
 * cancel: stop the hardware and leave it reusable. Called for a caller
 *         cancel, a deadline and a poll error, so it must tolerate a transfer
 *         that already stopped. It cannot fail.
 *
 * The backend keeps op->transferred equal to the number of leading bytes that
 * are complete and valid. After cancel/failure the caller may use exactly that
 * prefix; a backend that cannot tell (a DMA engine stopped mid-descriptor)
 * reports zero. */
typedef struct {
    int (*start)(fun_async_op *op);
    int (*poll)(fun_async_op *op);
    void (*cancel)(fun_async_op *op);
} fun_async_backend;

struct fun_async_op {
    const fun_async_backend *backend;
    void *context;
    fun_resource *resources[FUN_ASYNC_MAX_RESOURCES];
    unsigned resource_count;
    fun_async_now now;
    void *clock_context;
    uint64_t deadline;
    size_t transferred;
    uint32_t polls;
    int result;
    uint8_t state, in_backend;
};

static inline void fun_async_release_(fun_async_op *op)
{
    for (unsigned i = 0; i < op->resource_count; ++i)
        (void)fun_resource_release(op->resources[i], op);
}

/* All calls for one operation and its resources come from one owning context
 * (main loop or one task), never from an ISR.
 *
 * Start claims every listed resource or none. If any is owned, the call
 * returns FUN_RUNTIME_BUSY, counts a conflict on that resource and leaves the
 * operation, the other resources and the hardware untouched. An operation
 * that is still ACTIVE also returns BUSY; a finished one can be reused.
 * timeout_us is measured from now(); FUN_ASYNC_NO_DEADLINE disables it, and
 * then `now` may be null. */
static inline int fun_async_start(fun_async_op *op, const fun_async_backend *backend,
                                  void *context, fun_resource *const *resources,
                                  unsigned resource_count, fun_async_now now,
                                  void *clock_context, uint64_t timeout_us)
{
    if (!op || !backend || !backend->start || !backend->poll || !backend->cancel ||
        resource_count > FUN_ASYNC_MAX_RESOURCES || (resource_count && !resources) ||
        (!now && timeout_us != FUN_ASYNC_NO_DEADLINE)) return FUN_RUNTIME_INVALID;
    if (op->state > FUN_ASYNC_FAILED) return FUN_RUNTIME_STATE;
    if (op->state == FUN_ASYNC_ACTIVE || op->in_backend) return FUN_RUNTIME_BUSY;
    for (unsigned i = 0; i < resource_count; ++i) {
        if (!resources[i]) return FUN_RUNTIME_INVALID;
        for (unsigned j = 0; j < i; ++j)
            if (resources[i] == resources[j]) return FUN_RUNTIME_INVALID;
    }
    uint64_t deadline = FUN_ASYNC_NO_DEADLINE;
    if (timeout_us != FUN_ASYNC_NO_DEADLINE) {
        uint64_t current = now(clock_context);
        if (timeout_us >= FUN_ASYNC_NO_DEADLINE - current) return FUN_RUNTIME_OVERFLOW;
        deadline = current + timeout_us;
    }
    for (unsigned i = 0; i < resource_count; ++i)
        if (resources[i]->owner) { ++resources[i]->conflicts; return FUN_RUNTIME_BUSY; }
    for (unsigned i = 0; i < resource_count; ++i) {
        op->resources[i] = resources[i];
        (void)fun_resource_claim(resources[i], op);
    }
    op->backend = backend; op->context = context; op->resource_count = resource_count;
    op->now = now; op->clock_context = clock_context; op->deadline = deadline;
    op->transferred = 0; op->polls = 0; op->result = 0;
    op->state = FUN_ASYNC_ACTIVE; op->in_backend = 1;
    int result = backend->start(op);
    op->in_backend = 0;
    if (result < 0) {
        fun_async_release_(op);
        op->state = FUN_ASYNC_FAILED; op->result = result;
        return result;
    }
    return FUN_RUNTIME_OK;
}

/* Returns FUN_ASYNC_PENDING while the operation is active and 0 once it has
 * finished in any way; read state/result/transferred for the outcome. A poll
 * that completes the transfer wins over a deadline that passed meanwhile.
 * Polling a finished operation is harmless; an idle one is a STATE error. */
static inline int fun_async_poll(fun_async_op *op)
{
    if (!op) return FUN_RUNTIME_INVALID;
    if (op->in_backend) return FUN_RUNTIME_BUSY;
    if (op->state == FUN_ASYNC_IDLE || op->state > FUN_ASYNC_FAILED) return FUN_RUNTIME_STATE;
    if (op->state != FUN_ASYNC_ACTIVE) return FUN_RUNTIME_OK;
    op->in_backend = 1;
    if (op->polls != UINT32_MAX) ++op->polls;
    int result = op->backend->poll(op);
    if (result == FUN_ASYNC_PENDING && op->deadline != FUN_ASYNC_NO_DEADLINE &&
        op->now(op->clock_context) >= op->deadline) result = FUN_RUNTIME_TIMEOUT;
    if (result == FUN_ASYNC_PENDING) { op->in_backend = 0; return FUN_ASYNC_PENDING; }
    if (result) {
        /* Any other positive value is a backend defect, not progress. */
        if (result > 0) result = FUN_RUNTIME_STATE;
        op->backend->cancel(op);
        op->state = FUN_ASYNC_FAILED;
    } else op->state = FUN_ASYNC_DONE;
    op->result = result; op->in_backend = 0;
    fun_async_release_(op);
    return FUN_RUNTIME_OK;
}

/* Stops an active operation and releases its resources before returning.
 * Cancelling an operation that is not active is a STATE error and changes
 * nothing, so a late cancel cannot disturb the next owner of the hardware. */
static inline int fun_async_cancel(fun_async_op *op)
{
    if (!op) return FUN_RUNTIME_INVALID;
    if (op->in_backend) return FUN_RUNTIME_BUSY;
    if (op->state != FUN_ASYNC_ACTIVE) return FUN_RUNTIME_STATE;
    op->in_backend = 1;
    op->backend->cancel(op);
    op->state = FUN_ASYNC_CANCELLED; op->result = 0; op->in_backend = 0;
    fun_async_release_(op);
    return FUN_RUNTIME_OK;
}
#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: MIT
 * Secondary-core workers: explicit start/stop of the second CPU on
 * ESP32, ESP32-S3 and ESP32-P4, a separate guarded stack, a two-core lock and
 * bounded single-producer/single-consumer mailboxes. One-core operation stays
 * the default: nothing here runs unless fun_worker_start() is called.
 *
 * Portable parts (lock, mailbox, stack guard, heartbeat) are plain C with
 * explicit barriers and are host tested. The start/stop backends follow the
 * ESP-IDF v5.3.1 start_other_core() register sequence and ROM
 * ets_set_appcpu_boot_addr() entry points (numeric facts only), and have been
 * exercised on ESP32 (PICO-D4), ESP32-S3 and ESP32-P4 hardware.
 *
 * Single-file implementation for the core-1 entry code: exactly one C file
 * defines FUN_MULTICORE_IMPLEMENTATION before including this header.
 *
 * Rules for worker code: it runs with interrupts masked and no console, must
 * not call the ROM console or delay functions that are not reentrant, and
 * must not touch a peripheral, flash or DMA channel unless it has claimed the
 * matching fun_resource through fun_resource_claim_locked(). Flash writes and
 * cache operations from core 0 stall core 1's instruction fetch only for code
 * in flash; ESP32fun images execute from SRAM.
 *
 * Cache coherency: on ESP32 and ESP32-S3, internal SRAM is uncached; on
 * ESP32-P4, HP L2MEM is reached through a write-back L1 data cache and core 0
 * and core 1 L1 DCaches are not hardware-coherent. On ESP32-P4 this header
 * writes back and invalidates shared control/mailbox/worker state on init and
 * accesses those fields through the non-cacheable alias (+0x40000000).
 * Call fun_core_lock_init() before first use of a fun_core_lock on ESP32-P4.
 */
#ifndef FUN_MULTICORE_H
#define FUN_MULTICORE_H
#include "fun_runtime.h"
#include "fun_retained.h"
#ifdef __cplusplus
extern "C" {
#endif

#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32S3) || defined(ESP32FUN_ESP32P4)
#define FUN_MULTICORE_AVAILABLE 1
#else
#define FUN_MULTICORE_AVAILABLE 0 /* single application CPU: workers refuse to start */
#endif

#if defined(ESP32FUN_ESP32P4) && !defined(FUN_RUNTIME_HOST_MODEL)
static inline volatile uint32_t *fun_core_u32_(const volatile uint32_t *p)
{
    uintptr_t a = (uintptr_t)p;
    if (a >= FUN_SRAM_BEGIN && a < FUN_SRAM_END) a += FUN_SRAM_UNCACHED;
    return (volatile uint32_t *)a;
}
static inline volatile uint8_t *fun_core_u8_(const volatile uint8_t *p)
{
    uintptr_t a = (uintptr_t)p;
    if (a >= FUN_SRAM_BEGIN && a < FUN_SRAM_END) a += FUN_SRAM_UNCACHED;
    return (volatile uint8_t *)a;
}
static inline volatile uintptr_t *fun_core_uptr_(const volatile void *p)
{
    uintptr_t a = (uintptr_t)p;
    if (a >= FUN_SRAM_BEGIN && a < FUN_SRAM_END) a += FUN_SRAM_UNCACHED;
    return (volatile uintptr_t *)a;
}
static inline int fun_core_sync_uncached_(const volatile void *p, uint32_t bytes)
{
    return fun_retained_writeback_invalidate(p, bytes);
}
#else
static inline volatile uint32_t *fun_core_u32_(const volatile uint32_t *p)
{
    return (volatile uint32_t *)(uintptr_t)p;
}
static inline volatile uint8_t *fun_core_u8_(const volatile uint8_t *p)
{
    return (volatile uint8_t *)(uintptr_t)p;
}
static inline volatile uintptr_t *fun_core_uptr_(const volatile void *p)
{
    return (volatile uintptr_t *)(uintptr_t)p;
}
static inline int fun_core_sync_uncached_(const volatile void *p, uint32_t bytes)
{
    (void)p; (void)bytes;
    return FUN_RUNTIME_OK;
}
#endif

/* ---- Barriers ----------------------------------------------------------- */
static inline void fun_core_barrier(void)
{
#if defined(FUN_RUNTIME_HOST_MODEL)
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#elif defined(__XTENSA__)
    __asm__ volatile("memw" ::: "memory");
#elif defined(__riscv)
    __asm__ volatile("fence rw,rw" ::: "memory");
#else
    __sync_synchronize();
#endif
}

/* ---- Two-core lock -----------------------------------------------------
 * Peterson's algorithm for exactly two parties (core 0 and core 1). It needs
 * no atomic instructions, only ordered stores and loads, so it works the same
 * on Xtensa and RISC-V and in the host model. Never held across a wait for
 * the other core; not usable from interrupt handlers. */
typedef struct { volatile uint32_t want[2]; volatile uint32_t turn; uint32_t contended; } fun_core_lock;

static inline int fun_core_lock_init(fun_core_lock *lock)
{
    if (!lock) return FUN_RUNTIME_INVALID;
    lock->want[0] = 0u; lock->want[1] = 0u; lock->turn = 0u; lock->contended = 0u;
    fun_core_barrier();
    return fun_core_sync_uncached_(lock, (uint32_t)sizeof(*lock));
}

static inline void fun_core_lock_take(fun_core_lock *lock, unsigned core)
{
    if (!lock || core > 1u) return;
    unsigned other = core ^ 1u;
    volatile uint32_t *want_self = fun_core_u32_(&lock->want[core]);
    volatile uint32_t *want_other = fun_core_u32_(&lock->want[other]);
    volatile uint32_t *turn = fun_core_u32_(&lock->turn);
    volatile uint32_t *contended = fun_core_u32_(&lock->contended);
    *want_self = 1u;
    fun_core_barrier();
    *turn = other;
    fun_core_barrier();
    int waited = 0;
    while (*want_other && *turn == other) { waited = 1; fun_core_barrier(); }
    if (waited) *contended = *contended + 1u; /* only the holder writes it */
    fun_core_barrier();
}

static inline void fun_core_lock_give(fun_core_lock *lock, unsigned core)
{
    if (!lock || core > 1u) return;
    fun_core_barrier();
    *fun_core_u32_(&lock->want[core]) = 0u;
    fun_core_barrier();
}

/* ---- Mailbox: one sender core, one receiver core ----------------------
 * `slots` messages of `size` bytes each in caller storage; slots must be a
 * power of two (2..65536). head is written only by the sender, tail only by
 * the receiver, so no lock is needed. Messages arrive in order. */
typedef struct {
    uint8_t *storage;
    uint32_t size, slots;
    volatile uint32_t head, tail;  /* free-running counters */
    uint32_t full, empty;          /* refused send/receive attempts */
} fun_mailbox;

static inline int fun_mailbox_init(fun_mailbox *box, void *storage, uint32_t size, uint32_t slots)
{
    if (!box || !storage || !size || slots < 2 || slots > 65536u || (slots & (slots - 1u)) ||
        size > UINT32_MAX / slots) return FUN_RUNTIME_INVALID;
    box->storage = (uint8_t *)storage; box->size = size; box->slots = slots;
    box->head = box->tail = 0; box->full = box->empty = 0;
    fun_core_barrier();
    int r = fun_core_sync_uncached_(storage, size * slots);
    if (r) return r;
    return fun_core_sync_uncached_(box, (uint32_t)sizeof(*box));
}

static inline uint32_t fun_mailbox_count(const fun_mailbox *box)
{
    return box ? (*fun_core_u32_(&box->head) - *fun_core_u32_(&box->tail)) : 0u;
}

static inline int fun_mailbox_send(fun_mailbox *box, const void *message)
{
    if (!box || !message) return FUN_RUNTIME_INVALID;
    uint8_t *storage = (uint8_t *)*fun_core_uptr_(&box->storage);
    uint32_t size = *fun_core_u32_(&box->size);
    uint32_t slots = *fun_core_u32_(&box->slots);
    if (!storage || !size || slots < 2u || (slots & (slots - 1u))) return FUN_RUNTIME_INVALID;
    volatile uint32_t *head_p = fun_core_u32_(&box->head);
    volatile uint32_t *tail_p = fun_core_u32_(&box->tail);
    uint32_t head = *head_p;
    fun_core_barrier();
    if (head - *tail_p >= slots) {
        volatile uint32_t *full_p = fun_core_u32_(&box->full);
        *full_p = *full_p + 1u;
        return FUN_RUNTIME_FULL;
    }
    volatile uint8_t *slot = fun_core_u8_(storage + (size_t)(head & (slots - 1u)) * size);
    const uint8_t *from = (const uint8_t *)message;
    for (uint32_t i = 0; i < size; ++i) slot[i] = from[i];
    fun_core_barrier(); /* payload before the index that publishes it */
    *head_p = head + 1u;
    fun_core_barrier();
    return FUN_RUNTIME_OK;
}

static inline int fun_mailbox_receive(fun_mailbox *box, void *message)
{
    if (!box || !message) return FUN_RUNTIME_INVALID;
    uint8_t *storage = (uint8_t *)*fun_core_uptr_(&box->storage);
    uint32_t size = *fun_core_u32_(&box->size);
    uint32_t slots = *fun_core_u32_(&box->slots);
    if (!storage || !size || slots < 2u || (slots & (slots - 1u))) return FUN_RUNTIME_INVALID;
    volatile uint32_t *head_p = fun_core_u32_(&box->head);
    volatile uint32_t *tail_p = fun_core_u32_(&box->tail);
    uint32_t tail = *tail_p;
    fun_core_barrier();
    if (*head_p == tail) {
        volatile uint32_t *empty_p = fun_core_u32_(&box->empty);
        *empty_p = *empty_p + 1u;
        return FUN_RUNTIME_EMPTY;
    }
    fun_core_barrier(); /* index before the payload it covers */
    volatile uint8_t *slot = fun_core_u8_(storage + (size_t)(tail & (slots - 1u)) * size);
    uint8_t *to = (uint8_t *)message;
    for (uint32_t i = 0; i < size; ++i) to[i] = slot[i];
    fun_core_barrier(); /* finish reading before the slot is handed back */
    *tail_p = tail + 1u;
    fun_core_barrier();
    return FUN_RUNTIME_OK;
}

/* Bounded variants: retry until `timeout_us` passes on `now`. */
typedef uint64_t (*fun_core_now)(void *context);
static inline int fun_mailbox_send_wait(fun_mailbox *box, const void *message, fun_core_now now,
                                        void *clock, uint64_t timeout_us)
{
    if (!now) return FUN_RUNTIME_INVALID;
    uint64_t start = now(clock);
    for (;;) {
        int r = fun_mailbox_send(box, message);
        if (r != FUN_RUNTIME_FULL) return r;
        if (now(clock) - start >= timeout_us) return FUN_RUNTIME_TIMEOUT;
    }
}
static inline int fun_mailbox_receive_wait(fun_mailbox *box, void *message, fun_core_now now,
                                           void *clock, uint64_t timeout_us)
{
    if (!now) return FUN_RUNTIME_INVALID;
    uint64_t start = now(clock);
    for (;;) {
        int r = fun_mailbox_receive(box, message);
        if (r != FUN_RUNTIME_EMPTY) return r;
        if (now(clock) - start >= timeout_us) return FUN_RUNTIME_TIMEOUT;
    }
}

/* ---- Cross-core resource ownership -------------------------------------
 * fun_resource (fun_async.h) assumes one owning context. When both cores
 * may claim the same resource, every claim and release of it goes through
 * these wrappers with one shared lock. */
#ifdef FUN_ASYNC_H
static inline int fun_resource_claim_locked(fun_resource *r, const void *owner, fun_core_lock *lock, unsigned core)
{
    fun_core_lock_take(lock, core);
    int result = fun_resource_claim(r, owner);
    fun_core_lock_give(lock, core);
    return result;
}
static inline int fun_resource_release_locked(fun_resource *r, const void *owner, fun_core_lock *lock, unsigned core)
{
    fun_core_lock_take(lock, core);
    int result = fun_resource_release(r, owner);
    fun_core_lock_give(lock, core);
    return result;
}
#endif

/* ---- Worker -------------------------------------------------------------
 * The worker stack is caller storage (word aligned, internal SRAM, at least
 * 1 KiB). Its lowest FUN_WORKER_GUARD_WORDS words hold a guard pattern that
 * fun_worker_check() verifies; the worker's own stack never shares a word
 * with core 0's. The worker bumps `heartbeat` with fun_worker_beat(); core 0
 * supervises it with fun_worker_alive(), typically from the task that feeds
 * the watchdog (see fun_watchdog.h), so a hung worker stops the feed and the
 * watchdog resets the whole device. */
enum { FUN_WORKER_STOPPED = 0, FUN_WORKER_STARTING, FUN_WORKER_RUNNING, FUN_WORKER_RETURNED };
#define FUN_WORKER_GUARD_WORDS 16u
#define FUN_WORKER_GUARD 0x57a7c0deu
#define FUN_WORKER_MIN_STACK 1024u

typedef void (*fun_worker_entry)(void *argument);
typedef struct {
    fun_worker_entry entry;
    void *argument;
    uint32_t *stack;
    uint32_t stack_words;
    volatile uint32_t state, heartbeat, starts, returns;
    uint32_t last_seen;
    uint64_t last_change_us;
} fun_worker;

static inline void fun_worker_beat(fun_worker *w)
{
    if (!w) return;
    volatile uint32_t *hb = fun_core_u32_(&w->heartbeat);
    *hb = *hb + 1u;
    fun_core_barrier();
}

static inline int fun_worker_check(const fun_worker *w)
{
    if (!w || !w->stack || w->stack_words < FUN_WORKER_GUARD_WORDS) return FUN_RUNTIME_INVALID;
    for (uint32_t i = 0; i < FUN_WORKER_GUARD_WORDS; ++i)
        if (w->stack[i] != (FUN_WORKER_GUARD ^ i)) return FUN_RUNTIME_OVERFLOW;
    return FUN_RUNTIME_OK;
}

/* Lowest word index that ever changed from the fill pattern (high-water). */
static inline uint32_t fun_worker_stack_used(const fun_worker *w)
{
    if (!w || !w->stack || w->stack_words <= FUN_WORKER_GUARD_WORDS) return 0u;
    uint32_t i = FUN_WORKER_GUARD_WORDS;
    while (i < w->stack_words && w->stack[i] == 0xa5a5a5a5u) ++i;
    return (w->stack_words - i) * 4u;
}

/* OK while the heartbeat changed within `limit_us`; TIMEOUT once it did not.
 * A worker that returned or a broken stack guard is reported too. */
static inline int fun_worker_alive(fun_worker *w, uint64_t now_us, uint64_t limit_us)
{
    if (!w || !w->stack) return FUN_RUNTIME_INVALID;
    if (fun_worker_check(w)) return FUN_RUNTIME_OVERFLOW;
    fun_core_barrier();
    if (*fun_core_u32_(&w->state) != FUN_WORKER_RUNNING) return FUN_RUNTIME_STATE;
    uint32_t beat = *fun_core_u32_(&w->heartbeat);
    /* First observation after a start: the limit counts from here, so a
     * worker that never beats is reported `limit_us` later, not at once. */
    if (w->last_change_us == UINT64_MAX) { w->last_seen = beat; w->last_change_us = now_us; return FUN_RUNTIME_OK; }
    if (beat != w->last_seen) { w->last_seen = beat; w->last_change_us = now_us; return FUN_RUNTIME_OK; }
    return now_us - w->last_change_us >= limit_us ? FUN_RUNTIME_TIMEOUT : FUN_RUNTIME_OK;
}

static inline int fun_worker_prepare_(fun_worker *w, fun_worker_entry entry, void *argument,
                                      void *stack, uint32_t stack_bytes)
{
    if (!w || !entry || !stack || ((uintptr_t)stack & 15u) || stack_bytes < FUN_WORKER_MIN_STACK ||
        (stack_bytes & 15u)) return FUN_RUNTIME_INVALID;
    uint32_t state = *fun_core_u32_(&w->state);
    if (state == FUN_WORKER_STARTING || state == FUN_WORKER_RUNNING) return FUN_RUNTIME_BUSY;
    w->entry = entry; w->argument = argument;
    w->stack = (uint32_t *)stack; w->stack_words = stack_bytes / 4u;
    for (uint32_t i = 0; i < w->stack_words; ++i) w->stack[i] = 0xa5a5a5a5u;
    for (uint32_t i = 0; i < FUN_WORKER_GUARD_WORDS; ++i) w->stack[i] = FUN_WORKER_GUARD ^ i;
    w->heartbeat = 0; w->last_seen = 0; w->last_change_us = UINT64_MAX; /* not observed yet */
    w->state = FUN_WORKER_STARTING;
    fun_core_barrier();
    int r = fun_core_sync_uncached_(w->stack, stack_bytes);
    if (r) return r;
    return fun_core_sync_uncached_(w, (uint32_t)sizeof(*w));
}

/* Called on core 1 by the entry code. */
static inline void fun_worker_run_(fun_worker *w)
{
    if (!w) return;
    volatile uint32_t *starts = fun_core_u32_(&w->starts);
    volatile uint32_t *returns = fun_core_u32_(&w->returns);
    volatile uint32_t *state = fun_core_u32_(&w->state);
    fun_worker_entry entry = (fun_worker_entry)*fun_core_uptr_(&w->entry);
    void *argument = (void *)*fun_core_uptr_(&w->argument);
    *starts = *starts + 1u;
    *state = FUN_WORKER_RUNNING;
    fun_core_barrier();
    if (entry) entry(argument);
    *returns = *returns + 1u;
    *state = FUN_WORKER_RETURNED;
    fun_core_barrier();
}

#if !defined(FUN_RUNTIME_HOST_MODEL)
/* Starts `entry(argument)` on the second CPU with the given stack. Returns
 * OK once the worker reports RUNNING, TIMEOUT if it does not within ~10 ms
 * (the core is then stopped again), BUSY if one is running, UNSUPPORTED-like
 * STATE on single-core chips. A stopped or returned worker can be restarted. */
int fun_worker_start(fun_worker *w, fun_worker_entry entry, void *argument, void *stack, uint32_t stack_bytes);
/* Holds the second CPU in reset with its clock gated. The worker's code
 * stops wherever it was: a stop while it holds a lock or a resource leaves
 * that object owned, so stop only a worker that has returned, hung, or is
 * known to be idle. Safe to call when already stopped. */
void fun_worker_stop(fun_worker *w);
/* 1 while the second CPU is out of reset and clocked. */
int fun_worker_core_running(void);
#endif

#if defined(FUN_MULTICORE_IMPLEMENTATION) && !defined(FUN_RUNTIME_HOST_MODEL)
#include "esp32fun.h"
#if defined(ESP32FUN_ESP32)
#define FUN_CORE1_ROM_BOOT_ADDR 0x4000689cu  /* ets_set_appcpu_boot_addr */
#define FUN_CORE1_CLOCK_REG   0x3ff00030u    /* DPORT_APPCPU_CTRL_B: bit0 CLKGATE_EN */
#define FUN_CORE1_STALL_REG   0x3ff00034u    /* DPORT_APPCPU_CTRL_C: bit0 RUNSTALL */
#define FUN_CORE1_RESET_REG   0x3ff0002cu    /* DPORT_APPCPU_CTRL_A: bit0 RESETTING */
#define FUN_CORE1_CLOCK_BIT   1u
#define FUN_CORE1_STALL_BIT   1u
#define FUN_CORE1_RESET_BIT   1u
#elif defined(ESP32FUN_ESP32S3)
#define FUN_CORE1_ROM_BOOT_ADDR 0x40000720u
#define FUN_CORE1_CLOCK_REG   0x600c0000u    /* SYSTEM_CORE_1_CONTROL_0 */
#define FUN_CORE1_STALL_REG   0x600c0000u
#define FUN_CORE1_RESET_REG   0x600c0000u
#define FUN_CORE1_CLOCK_BIT   2u             /* CLKGATE_EN */
#define FUN_CORE1_STALL_BIT   1u             /* RUNSTALL */
#define FUN_CORE1_RESET_BIT   4u             /* RESETING */
#elif defined(ESP32FUN_ESP32P4)
#define FUN_CORE1_ROM_BOOT_ADDR 0x4fc000a8u
#define FUN_CORE1_CLOCK_REG   0x500e6014u    /* HP_SYS_CLKRST_SOC_CLK_CTRL0: CORE1_CPU_CLK_EN */
#define FUN_CORE1_CLOCK_BIT   0x10u
#define FUN_CORE1_RESET_REG   0x500e60c0u    /* HP_SYS_CLKRST_HP_RST_EN0: RST_EN_CORE1_GLOBAL */
#define FUN_CORE1_RESET_BIT   0x100u
#endif

#if FUN_MULTICORE_AVAILABLE
typedef void (*fun_rom_boot_addr_fn)(uint32_t);
#define FUN_CORE1_SET_BOOT(a) (((fun_rom_boot_addr_fn)(uintptr_t)FUN_CORE1_ROM_BOOT_ADDR)((uint32_t)(a)))
#define FUN_CORE1_REG(a) (*(volatile uint32_t *)(uintptr_t)(a))

#if defined(ESP32FUN_ESP32)
/* Classic ESP32 ECO 3.10 DPORT read hazard: mask interrupts and perform an
 * APB pre-read (0x3ff40078) immediately before reading any DPORT register. */
static inline __attribute__((always_inline)) uint32_t fun_core1_irq_save_(void)
{
    unsigned state;
    __asm__ volatile("rsil %0, 15\n memw" : "=a"(state) :: "memory");
    return (state & 15u) ^ 15u;
}
static inline __attribute__((always_inline)) void fun_core1_irq_restore_(uint32_t token)
{
    unsigned state, level;
    __asm__ volatile(
        "rsil %0, 15\n memw\n movi %1, 15\n xor %1, %1, %2\n"
        "extui %1, %1, 0, 4\n rsr %0, PS\n srli %0, %0, 4\n slli %0, %0, 4\n"
        "or %0, %0, %1\n wsr %0, PS\n rsync"
        : "=&a"(state), "=&a"(level) : "a"(token) : "memory");
}
static inline __attribute__((always_inline)) uint32_t fun_core1_dport_read_locked_(uint32_t address)
{
    uint32_t apb, value = address;
    __asm__ volatile("movi %0, 0x3ff40078\n l32i %0, %0, 0\n l32i %1, %1, 0"
                     : "=&a"(apb), "+a"(value) :: "memory");
    return value;
}
static inline uint32_t fun_core1_reg_read_(uint32_t address)
{
    uint32_t token = fun_core1_irq_save_();
    uint32_t value = (address >= 0x3ff00000u && address < 0x3ff14000u)
        ? fun_core1_dport_read_locked_(address)
        : FUN_CORE1_REG(address);
    fun_core1_irq_restore_(token);
    return value;
}
static inline void fun_core1_reg_rmw_(uint32_t address, uint32_t clear_mask, uint32_t set_mask)
{
    uint32_t token = fun_core1_irq_save_();
    uint32_t value = (address >= 0x3ff00000u && address < 0x3ff14000u)
        ? fun_core1_dport_read_locked_(address)
        : FUN_CORE1_REG(address);
    FUN_CORE1_REG(address) = (value & ~clear_mask) | set_mask;
    fun_core1_irq_restore_(token);
}
#else
static inline uint32_t fun_core1_reg_read_(uint32_t address)
{
    return FUN_CORE1_REG(address);
}
static inline void fun_core1_reg_rmw_(uint32_t address, uint32_t clear_mask, uint32_t set_mask)
{
    FUN_CORE1_REG(address) = (FUN_CORE1_REG(address) & ~clear_mask) | set_mask;
}
#endif

/* Boot handoff read by the entry stub on core 1. Align to P4's 128-byte
 * cache-sync granule so unrelated globals never share these cache lines. */
#if defined(ESP32FUN_ESP32P4)
__attribute__((aligned(FUN_SRAM_ALIGN)))
#endif
volatile uint32_t fun_core1_stack_top_;
#if defined(ESP32FUN_ESP32P4)
__attribute__((aligned(FUN_SRAM_ALIGN)))
#endif
fun_worker *volatile fun_core1_worker_;

void fun_core1_main_(void);
void fun_core1_main_(void)
{
    FUN_CORE1_SET_BOOT(0); /* a later core-1 reset must not re-enter */
    fun_worker *w = (fun_worker *)*fun_core_uptr_(&fun_core1_worker_);
    fun_worker_run_(w);
    for (;;) fun_core_barrier(); /* returned: idle until stopped */
}

#if defined(__XTENSA__)
/* ROM calls the boot address on core 1 with its own stack and windows. Reset
 * the register window, mask interrupts (PS.INTLEVEL 15, WOE set, as core 0's
 * startup does), enable coprocessors matching freertos_xtensa_port.h, and
 * switch to the worker stack before any C code runs. */
__asm__(
    "    .section .text.fun_core1_entry,\"ax\",@progbits\n"
    "    .global fun_core1_entry_\n"
    "    .type fun_core1_entry_,@function\n"
    "    .align 4\n"
    "fun_core1_entry_:\n"
    "    movi a0, 0\n"
    "    wsr a0, WINDOWBASE\n"
    "    movi a0, 1\n"
    "    wsr a0, WINDOWSTART\n"
    "    rsync\n"
    "    movi a0, 0x4002f\n"
    "    wsr a0, PS\n"
    "    rsync\n"
#if defined(ESP32FUN_ESP32S3)
    "    movi a0, 9\n"
    "    wsr a0, CPENABLE\n"
    "    rsync\n"
#elif defined(ESP32FUN_ESP32)
    "    movi a0, 1\n"
    "    wsr a0, CPENABLE\n"
    "    rsync\n"
#endif
    "    movi a2, fun_core1_stack_top_\n"
    "    memw\n"
    "    l32i a1, a2, 0\n"
    "    movi a0, 0\n"
    "    call4 fun_core1_main_\n"
    "1:  j 1b\n"
    "    .size fun_core1_entry_, .-fun_core1_entry_\n");
#else
__asm__(
    "    .section .text.fun_core1_entry,\"ax\",@progbits\n"
    "    .global fun_core1_entry_\n"
    "    .type fun_core1_entry_,@function\n"
    "    .align 2\n"
    "fun_core1_entry_:\n"
    "    csrci mstatus, 8\n"
    "    .option push\n"
    "    .option norelax\n"
    "    la gp, __global_pointer$\n"
    "    .option pop\n"
    "    la t0, _trap\n"
    "    csrw mtvec, t0\n"
    "    fence.i\n"
    "    la t0, fun_core1_stack_top_\n"
#if defined(ESP32FUN_ESP32P4)
    "    li t1, 0x4ff00000\n"
    "    bltu t0, t1, 2f\n"
    "    li t1, 0x4ffc0000\n"
    "    bgeu t0, t1, 2f\n"
    "    li t1, 0x40000000\n"
    "    add t0, t0, t1\n"
    "2:\n"
#endif
    "    fence rw,rw\n"
    "    lw sp, 0(t0)\n"
    "    call fun_core1_main_\n"
    "1:  j 1b\n"
    "    .size fun_core1_entry_, .-fun_core1_entry_\n");
#endif
extern void fun_core1_entry_(void);

int fun_worker_core_running(void)
{
    int clocked = (fun_core1_reg_read_(FUN_CORE1_CLOCK_REG) & FUN_CORE1_CLOCK_BIT) != 0;
#if defined(ESP32FUN_ESP32P4)
    return clocked && !(fun_core1_reg_read_(FUN_CORE1_RESET_REG) & FUN_CORE1_RESET_BIT);
#else
    return clocked && !(fun_core1_reg_read_(FUN_CORE1_RESET_REG) & FUN_CORE1_RESET_BIT) &&
           !(fun_core1_reg_read_(FUN_CORE1_STALL_REG) & FUN_CORE1_STALL_BIT);
#endif
}

void fun_worker_stop(fun_worker *w)
{
#if defined(ESP32FUN_ESP32P4)
    fun_core1_reg_rmw_(FUN_CORE1_RESET_REG, 0u, FUN_CORE1_RESET_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_CLOCK_REG, FUN_CORE1_CLOCK_BIT, 0u);
#else
    fun_core1_reg_rmw_(FUN_CORE1_STALL_REG, 0u, FUN_CORE1_STALL_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_RESET_REG, 0u, FUN_CORE1_RESET_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_CLOCK_REG, FUN_CORE1_CLOCK_BIT, 0u);
#endif
    FUN_CORE1_SET_BOOT(0);
    *fun_core_uptr_(&fun_core1_worker_) = 0u;
    *fun_core_u32_(&fun_core1_stack_top_) = 0u;
    fun_core_barrier();
    if (w) { *fun_core_u32_(&w->state) = FUN_WORKER_STOPPED; fun_core_barrier(); }
}

int fun_worker_start(fun_worker *w, fun_worker_entry entry, void *argument, void *stack, uint32_t stack_bytes)
{
    uint32_t mhz = fun_cpu_mhz();
    if (!mhz) return FUN_RUNTIME_INVALID;
#if defined(ESP32FUN_ESP32P4)
    int sync_r = fun_core_sync_uncached_(&fun_core1_worker_, (uint32_t)sizeof(fun_core1_worker_));
    if (sync_r) return sync_r;
    sync_r = fun_core_sync_uncached_(&fun_core1_stack_top_, (uint32_t)sizeof(fun_core1_stack_top_));
    if (sync_r) return sync_r;
    /* On the P4 a watchdog system reset (reason 7, HP_SYS_HP_WDT_RESET) leaves
     * HP_SYS_CLKRST's core-1 clock on and reset released (bench, 2026-11-22),
     * so core 1 looks running although this boot never started it. Nothing
     * started since boot (no worker handed over): take it back first. */
    if (fun_worker_core_running() && !*fun_core_uptr_(&fun_core1_worker_)) fun_worker_stop(0);
#endif
    if (fun_worker_core_running()) return FUN_RUNTIME_BUSY; /* a debugger or earlier start owns it */
    int r = fun_worker_prepare_(w, entry, argument, stack, stack_bytes);
    if (r) return r;
    *fun_core_uptr_(&fun_core1_worker_) = (uintptr_t)w;
    *fun_core_u32_(&fun_core1_stack_top_) = (uint32_t)(uintptr_t)(w->stack + w->stack_words) & ~15u;
    fun_core_barrier();
    /* start_other_core(): clock on, unstall, pulse reset, then boot address. */
#if defined(ESP32FUN_ESP32P4)
    fun_core1_reg_rmw_(FUN_CORE1_CLOCK_REG, 0u, FUN_CORE1_CLOCK_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_RESET_REG, 0u, FUN_CORE1_RESET_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_RESET_REG, FUN_CORE1_RESET_BIT, 0u);
#else
    fun_core1_reg_rmw_(FUN_CORE1_CLOCK_REG, 0u, FUN_CORE1_CLOCK_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_STALL_REG, FUN_CORE1_STALL_BIT, 0u);
    fun_core1_reg_rmw_(FUN_CORE1_RESET_REG, 0u, FUN_CORE1_RESET_BIT);
    fun_core1_reg_rmw_(FUN_CORE1_RESET_REG, FUN_CORE1_RESET_BIT, 0u);
#endif
    FUN_CORE1_SET_BOOT((uintptr_t)fun_core1_entry_);
    unsigned start = fun_cycle_count(), budget = mhz * 10000u;
    for (;;) {
        fun_core_barrier();
        if (*fun_core_u32_(&w->state) != FUN_WORKER_STARTING) return FUN_RUNTIME_OK;
        if ((unsigned)(fun_cycle_count() - start) >= budget) break;
    }
    fun_worker_stop(w);
    return FUN_RUNTIME_TIMEOUT;
}
#else
int fun_worker_core_running(void) { return 0; }
void fun_worker_stop(fun_worker *w) { if (w) w->state = FUN_WORKER_STOPPED; }
int fun_worker_start(fun_worker *w, fun_worker_entry entry, void *argument, void *stack, uint32_t stack_bytes)
{
    (void)w; (void)entry; (void)argument; (void)stack; (void)stack_bytes;
    return FUN_RUNTIME_STATE; /* this chip has no second application CPU */
}
#endif /* FUN_MULTICORE_AVAILABLE */
#endif /* FUN_MULTICORE_IMPLEMENTATION */
#ifdef __cplusplus
}
#endif
#endif

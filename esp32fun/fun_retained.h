/* SPDX-License-Identifier: MIT
 * Retained (.noinit) SRAM that must survive a reset.
 *
 * On the ESP32-P4, HP L2MEM is reached through a write-back L1 data cache.
 * A software, watchdog or panic reset discards dirty L1 lines, so a store to
 * .noinit that is still in the cache never reaches SRAM and the next boot
 * reads the old contents (seen on the P4 NANO, 2026-11-28: crash_record read
 * "none" after its reset and watchdog_boot lost its request). Callers write
 * the retained bytes, then call fun_retained_writeback() over them before
 * anything that can reset. Other targets have no data cache over internal
 * SRAM, so the call is a barrier only.
 *
 * The P4 path uses the L1 cache sync registers already pinned for
 * fun_boot_sram.c (targets/boot_sram_p4.h): map = data/inst, address/size
 * aligned to the 128-byte sync granule, bounded wait for DONE, then the
 * previous sync register contents are restored. Interrupts are masked across
 * register save/program/poll/restore. Returns 0, FUN_RUNTIME_INVALID on
 * SRAM range overflow, FUN_RUNTIME_BUSY when another sync is running, or
 * FUN_RUNTIME_TIMEOUT. */
#ifndef FUN_RETAINED_H
#define FUN_RETAINED_H
#include <stdint.h>
#include "fun_runtime.h"

#ifndef FUN_RETAINED_POLLS
#define FUN_RETAINED_POLLS 100000u
#endif

#ifndef FUN_RETAINED_BARRIER_
static inline void fun_retained_barrier_(void)
{
#if defined(__XTENSA__)
    __asm__ volatile("memw" ::: "memory");
#elif defined(__riscv)
    __asm__ volatile("fence rw,rw" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}
#define FUN_RETAINED_BARRIER_() fun_retained_barrier_()
#endif

#if defined(ESP32FUN_ESP32P4)
#include "targets/boot_sram_p4.h"
#ifndef FUN_SRAM_WRITEBACK_INVALIDATE
#define FUN_SRAM_WRITEBACK_INVALIDATE 0x8u /* CACHE_WRITEBACK_INVALIDATE_ENA (BIT(3)) */
#endif
#ifndef FUN_RETAINED_REG_
#define FUN_RETAINED_REG_(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif
#ifndef FUN_RETAINED_IRQ_SAVE_
static inline uint32_t fun_retained_irq_save_(void)
{
#if defined(__riscv)
    uint32_t state;
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(state) :: "memory");
    return state & 8u;
#else
    return 0u;
#endif
}
static inline void fun_retained_irq_restore_(uint32_t state)
{
#if defined(__riscv)
    if (state & 8u) __asm__ volatile("csrsi mstatus, 8" ::: "memory");
#else
    (void)state;
#endif
}
#define FUN_RETAINED_IRQ_SAVE_() fun_retained_irq_save_()
#define FUN_RETAINED_IRQ_RESTORE_(s) fun_retained_irq_restore_(s)
#endif

static inline int fun_retained_run_op_(uint32_t ctrl, uint32_t map, uint32_t begin, uint32_t size, uint32_t op)
{
    FUN_RETAINED_REG_(FUN_SRAM_MAP) = map;
    FUN_RETAINED_REG_(FUN_SRAM_ADDR) = begin;
    FUN_RETAINED_REG_(FUN_SRAM_SIZE) = size;
    FUN_RETAINED_BARRIER_();
    FUN_RETAINED_REG_(FUN_SRAM_CTRL) = (ctrl & ~(FUN_SRAM_OPS | FUN_SRAM_DONE)) | op;
    FUN_RETAINED_BARRIER_();
    for (uint32_t polls = 0; polls < FUN_RETAINED_POLLS; ++polls) {
        uint32_t v = FUN_RETAINED_REG_(FUN_SRAM_CTRL);
        if (!(v & FUN_SRAM_OPS) && (v & FUN_SRAM_DONE)) return 0;
    }
    return FUN_RUNTIME_TIMEOUT;
}

static inline int fun_retained_sync_ops_(const volatile void *data, uint32_t bytes,
                                         uint32_t map1, uint32_t op1, uint32_t map2, uint32_t op2)
{
    uintptr_t address = (uintptr_t)data;
    FUN_RETAINED_BARRIER_();
    if (!bytes || address < FUN_SRAM_BEGIN || address >= FUN_SRAM_END) return 0;
    if (bytes > FUN_SRAM_END - address) return FUN_RUNTIME_INVALID;
    uint32_t irq = FUN_RETAINED_IRQ_SAVE_();
    uint32_t ctrl = FUN_RETAINED_REG_(FUN_SRAM_CTRL);
    if ((ctrl & FUN_SRAM_OPS) || (FUN_RETAINED_REG_(FUN_SRAM_LOCK) & 3u)) {
        FUN_RETAINED_IRQ_RESTORE_(irq);
        return FUN_RUNTIME_BUSY;
    }
    uint32_t map = FUN_RETAINED_REG_(FUN_SRAM_MAP), addr = FUN_RETAINED_REG_(FUN_SRAM_ADDR),
             size = FUN_RETAINED_REG_(FUN_SRAM_SIZE);
    uint32_t begin = (uint32_t)address & ~(FUN_SRAM_ALIGN - 1u);
    uint32_t end = ((uint32_t)address + bytes + FUN_SRAM_ALIGN - 1u) & ~(FUN_SRAM_ALIGN - 1u);
    int r = fun_retained_run_op_(ctrl, map1, begin, end - begin, op1);
    if (!r && op2) r = fun_retained_run_op_(ctrl, map2, begin, end - begin, op2);
    if (!r) {
        FUN_RETAINED_REG_(FUN_SRAM_ADDR) = addr;
        FUN_RETAINED_REG_(FUN_SRAM_SIZE) = size;
        FUN_RETAINED_REG_(FUN_SRAM_MAP) = map;
        FUN_RETAINED_REG_(FUN_SRAM_CTRL) = ctrl & ~(FUN_SRAM_OPS | FUN_SRAM_DONE);
        FUN_RETAINED_BARRIER_();
    }
    /* Never restore the sync registers while an operation may still run. */
    FUN_RETAINED_IRQ_RESTORE_(irq);
    return r;
}

static inline int fun_retained_writeback(const volatile void *data, uint32_t bytes)
{
    return fun_retained_sync_ops_(data, bytes, FUN_SRAM_DATA_MAP, FUN_SRAM_WRITEBACK, 0u, 0u);
}

static inline int fun_retained_writeback_invalidate(const volatile void *data, uint32_t bytes)
{
    return fun_retained_sync_ops_(data, bytes, FUN_SRAM_DATA_MAP, FUN_SRAM_WRITEBACK_INVALIDATE, 0u, 0u);
}

static inline int fun_retained_sync_icache(const volatile void *data, uint32_t bytes)
{
    return fun_retained_sync_ops_(data, bytes, FUN_SRAM_DATA_MAP, FUN_SRAM_WRITEBACK,
                                  FUN_SRAM_INST_MAP, FUN_SRAM_INVALIDATE);
}
#else
static inline int fun_retained_writeback(const volatile void *data, uint32_t bytes)
{
    (void)data; (void)bytes;
    FUN_RETAINED_BARRIER_();
    return 0;
}

static inline int fun_retained_writeback_invalidate(const volatile void *data, uint32_t bytes)
{
    (void)data; (void)bytes;
    FUN_RETAINED_BARRIER_();
    return 0;
}

static inline int fun_retained_sync_icache(const volatile void *data, uint32_t bytes)
{
    (void)data; (void)bytes;
    FUN_RETAINED_BARRIER_();
    return 0;
}
#endif
#endif

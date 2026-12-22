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
 * fun_boot_sram.c (targets/boot_sram_p4.h): map = data, address/size aligned
 * to the 128-byte sync granule, writeback, bounded wait for DONE, then the
 * previous sync register contents are restored. Returns 0, FUN_RUNTIME_BUSY
 * when another sync is running, or FUN_RUNTIME_TIMEOUT. */
#ifndef FUN_RETAINED_H
#define FUN_RETAINED_H
#include <stdint.h>
#include "fun_runtime.h"

#ifndef FUN_RETAINED_POLLS
#define FUN_RETAINED_POLLS 100000u
#endif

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

#if defined(ESP32FUN_ESP32P4)
#include "targets/boot_sram_p4.h"
#define FUN_RETAINED_REG_(a) (*(volatile uint32_t *)(uintptr_t)(a))
static inline int fun_retained_writeback(const volatile void *data, uint32_t bytes)
{
    uintptr_t address = (uintptr_t)data;
    fun_retained_barrier_();
    if (!bytes || address < FUN_SRAM_BEGIN || address + bytes > FUN_SRAM_END) return 0;
    uint32_t ctrl = FUN_RETAINED_REG_(FUN_SRAM_CTRL);
    if ((ctrl & FUN_SRAM_OPS) || (FUN_RETAINED_REG_(FUN_SRAM_LOCK) & 3u)) return FUN_RUNTIME_BUSY;
    uint32_t map = FUN_RETAINED_REG_(FUN_SRAM_MAP), addr = FUN_RETAINED_REG_(FUN_SRAM_ADDR),
             size = FUN_RETAINED_REG_(FUN_SRAM_SIZE);
    uint32_t begin = (uint32_t)address & ~(FUN_SRAM_ALIGN - 1u);
    uint32_t end = ((uint32_t)address + bytes + FUN_SRAM_ALIGN - 1u) & ~(FUN_SRAM_ALIGN - 1u);
    FUN_RETAINED_REG_(FUN_SRAM_MAP) = FUN_SRAM_DATA_MAP;
    FUN_RETAINED_REG_(FUN_SRAM_ADDR) = begin;
    FUN_RETAINED_REG_(FUN_SRAM_SIZE) = end - begin;
    fun_retained_barrier_();
    FUN_RETAINED_REG_(FUN_SRAM_CTRL) = (ctrl & ~(FUN_SRAM_OPS | FUN_SRAM_DONE)) | FUN_SRAM_WRITEBACK;
    fun_retained_barrier_();
    int r = FUN_RUNTIME_TIMEOUT;
    for (uint32_t polls = 0; polls < FUN_RETAINED_POLLS; ++polls) {
        uint32_t v = FUN_RETAINED_REG_(FUN_SRAM_CTRL);
        if (!(v & FUN_SRAM_OPS) && (v & FUN_SRAM_DONE)) { r = 0; break; }
    }
    if (r) return r;   /* never restore the sync registers while an operation may still run */
    FUN_RETAINED_REG_(FUN_SRAM_ADDR) = addr;
    FUN_RETAINED_REG_(FUN_SRAM_SIZE) = size;
    FUN_RETAINED_REG_(FUN_SRAM_MAP) = map;
    FUN_RETAINED_REG_(FUN_SRAM_CTRL) = ctrl & ~(FUN_SRAM_OPS | FUN_SRAM_DONE);
    fun_retained_barrier_();
    return 0;
}
#else
static inline int fun_retained_writeback(const volatile void *data, uint32_t bytes)
{
    (void)data; (void)bytes;
    fun_retained_barrier_();
    return 0;
}
#endif
#endif

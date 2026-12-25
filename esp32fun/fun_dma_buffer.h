/* SPDX-License-Identifier: MIT
 * Original descriptor/buffer contracts shared by GDMA and classic UART UDMA.
 * Numeric descriptor and SRAM facts from pinned ESP-IDF v5.3.1 and our linker.
 */
#ifndef FUN_DMA_BUFFER_H
#define FUN_DMA_BUFFER_H
#include "esp32fun.h"
#if !defined(ESP32FUN_ESP32) && !defined(ESP32FUN_ESP32C3) && !defined(ESP32FUN_ESP32S3)
#error "DMA buffer contracts currently cover ESP32, C3 and S3 only"
#endif
extern char __fun_data_start[], __noinit_end[], __stack_bottom[], __stack_top[];
typedef struct {
    volatile uint32_t control;
    uint32_t buffer;
    uint32_t next;
} fun_dma_desc;
_Static_assert(sizeof(fun_dma_desc) == 12, "DMA descriptor layout");
#define FUN_DMA_OWNER FUN_BIT(31)
#define FUN_DMA_EOF FUN_BIT(30)
#define FUN_DMA_MAX_BYTES 4092u
enum { FUN_DMA_INVALID = -1, FUN_DMA_TIMEOUT = -2, FUN_DMA_ERROR = -3 };

static inline void fun_dma_fence(void)
{
#if defined(FUN_DMA_HOST_FENCE)
    __asm__ volatile ("" ::: "memory");
#elif FUN_ARCH_XTENSA
    __asm__ volatile ("memw" ::: "memory");
#else
    __asm__ volatile ("fence iorw, iorw" ::: "memory");
#endif
}

static inline int fun_dma_ram(const void *p, size_t size)
{
    /* Use linker-provided DRAM and stack bounds across all memory profiles. */
    uintptr_t address = (uintptr_t)p;
    if (!size || (address & 3u)) return 0;
    uintptr_t data_begin, data_end, stack_begin, stack_end;
#ifdef __riscv
    /* Keep linker-provided bounds PC-relative, outside GP relaxation. */
    __asm__ volatile(
        ".option push\n.option norelax\n"
        "la %0,__fun_data_start\nla %1,__noinit_end\n"
        "la %2,__stack_bottom\nla %3,__stack_top\n"
        ".option pop"
        : "=&r"(data_begin), "=&r"(data_end), "=&r"(stack_begin), "=&r"(stack_end));
#else
    data_begin = (uintptr_t)__fun_data_start;
    data_end = (uintptr_t)__noinit_end;
    stack_begin = (uintptr_t)__stack_bottom;
    stack_end = (uintptr_t)__stack_top;
#endif
    return (address >= data_begin && address < data_end && size <= data_end - address) ||
           (address >= stack_begin && address < stack_end && size <= stack_end - address);
}

static inline int fun_dma_overlap(uintptr_t a, unsigned a_size, uintptr_t b, unsigned b_size)
{
    return a_size && b_size && (a < b ? (b - a) < a_size : (a - b) < b_size);
}

static inline int fun_dma_timeout_valid(unsigned timeout_us)
{
    unsigned mhz = fun_cpu_mhz();
    return mhz && timeout_us && timeout_us <= 0x7fffffffu / mhz;
}

/* One descriptor per segment, final EOF only. Run before giving list to DMA. */
static inline int fun_dma_descriptor(fun_dma_desc *d, void *buffer, unsigned bytes,
                                     fun_dma_desc *next, int receive)
{
    if (!fun_dma_ram(d, sizeof(*d)) || !fun_dma_ram(buffer, bytes) ||
        (bytes & 3u) || bytes > FUN_DMA_MAX_BYTES ||
        (next && !fun_dma_ram(next, sizeof(*next))) ||
        fun_dma_overlap((uintptr_t)d, sizeof(*d),
                        (uintptr_t)buffer, bytes)) return FUN_DMA_INVALID;
    d->buffer = (uint32_t)(uintptr_t)buffer;
    d->next = (uint32_t)(uintptr_t)next;
    d->control = FUN_DMA_OWNER | ((!receive && !next) ? FUN_DMA_EOF : 0u) |
        (receive ? 0u : bytes << 12) | bytes;
    return 0;
}


#endif

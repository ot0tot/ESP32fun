/* SPDX-License-Identifier: MIT
 * Explicit memory capabilities, static arenas and a bounded allocator.
 * Header-only and opt-in: nothing here runs, reserves memory or replaces
 * malloc unless the application calls it. The default no-heap build is
 * unchanged. All storage is caller-owned.
 *
 * This file does not bring up PSRAM. An external region may be described
 * only after a target PSRAM backend has mapped and tested it.
 */
#ifndef FUN_MEMORY_H
#define FUN_MEMORY_H
#include "fun_runtime.h"
#ifdef __cplusplus
extern "C" {
#endif

enum {
    FUN_MEMORY_INTERNAL = 1u,   /* on-chip SRAM, CPU-addressable */
    FUN_MEMORY_DMA = 2u,        /* accepted by the target's DMA engines */
    FUN_MEMORY_EXTERNAL = 4u,   /* memory-mapped PSRAM, CPU-addressable */
    FUN_MEMORY_EXECUTABLE = 8u  /* instructions may run from it */
};
/* SPI-accessed external storage that is not memory-mapped is not a region:
 * it has no CPU address and can never back an arena or heap. */

/* ---- Capability query --------------------------------------------------
 * The application lists its regions once. A range has the capabilities of
 * the one region that contains all of it; a range that is unknown, empty,
 * wraps, or straddles two regions has none. */
typedef struct {
    const void *start;
    size_t size;
    uint32_t capabilities;
} fun_memory_region;

static inline uint32_t fun_memory_query(const fun_memory_region *regions, size_t count,
                                        const void *pointer, size_t size)
{
    uintptr_t address = (uintptr_t)pointer;
    if (!regions || !pointer || !size || size > UINTPTR_MAX - address) return 0;
    for (size_t i = 0; i < count; ++i) {
        uintptr_t start = (uintptr_t)regions[i].start;
        if (regions[i].size && address >= start && regions[i].size <= UINTPTR_MAX - start &&
            address - start <= regions[i].size && size <= regions[i].size - (address - start))
            return regions[i].capabilities;
    }
    return 0;
}

/* OK only when the whole range has every required capability. Drivers call
 * this before handing a buffer to hardware. */
static inline int fun_memory_require(const fun_memory_region *regions, size_t count,
                                     const void *pointer, size_t size, uint32_t required)
{
    if (!required) return FUN_RUNTIME_INVALID;
    return (fun_memory_query(regions, count, pointer, size) & required) == required
        ? FUN_RUNTIME_OK : FUN_RUNTIME_INVALID;
}

static inline int fun_memory_power_of_two_(size_t value) { return value && !(value & (value - 1)); }

/* ---- Static arena --------------------------------------------------------
 * Allocation only moves a cursor. Individual frees do not exist; release to
 * a mark or reset the whole arena. Exhaustion returns null and is counted. */
typedef struct {
    uint8_t *base;
    size_t size, used, high_water;
    uint32_t capabilities, failures;
} fun_arena;

static inline int fun_arena_init(fun_arena *arena, void *buffer, size_t size, uint32_t capabilities)
{
    if (!arena || !buffer || !size || size > UINTPTR_MAX - (uintptr_t)buffer) return FUN_RUNTIME_INVALID;
    arena->base = (uint8_t *)buffer; arena->size = size; arena->used = 0;
    arena->high_water = 0; arena->capabilities = capabilities; arena->failures = 0;
    return FUN_RUNTIME_OK;
}

static inline void *fun_arena_alloc(fun_arena *arena, size_t size, size_t alignment)
{
    if (!arena || !arena->base || !size || !fun_memory_power_of_two_(alignment)) return 0;
    uintptr_t cursor = (uintptr_t)arena->base + arena->used;
    size_t padding = (size_t)(-cursor & (alignment - 1));
    if (arena->used > arena->size || padding > arena->size - arena->used ||
        size > arena->size - arena->used - padding) {
        if (arena->failures != UINT32_MAX) ++arena->failures;
        return 0;
    }
    arena->used += padding + size;
    if (arena->used > arena->high_water) arena->high_water = arena->used;
    return (void *)(cursor + padding);
}

static inline size_t fun_arena_mark(const fun_arena *arena) { return arena ? arena->used : 0; }

/* Frees everything allocated after the mark. A mark beyond the cursor is
 * stale (already released) and is rejected. */
static inline int fun_arena_release(fun_arena *arena, size_t mark)
{
    if (!arena || !arena->base) return FUN_RUNTIME_INVALID;
    if (mark > arena->used) return FUN_RUNTIME_STATE;
    arena->used = mark;
    return FUN_RUNTIME_OK;
}

/* ---- Bounded allocator ---------------------------------------------------
 * First-fit blocks with in-band headers inside one caller-owned buffer of at
 * most 1 GiB. Not thread- or interrupt-safe: serialize in one owning context.
 *
 * Every header carries a guard word derived from its position and sizes. A
 * failed guard latches the heap as corrupt: later alloc/free/check return
 * FUN_RUNTIME_STATE and never follow the damaged links.
 *
 * Invalid free: a null pointer, a pointer outside the heap, a pointer that is
 * not the start of a live allocation (interior or foreign) and a second free
 * of the same block all return FUN_RUNTIME_INVALID, are counted, and leave
 * the heap unchanged. Free walks the block chain, so its cost is bounded by
 * the number of blocks, not constant.
 *
 * With FUN_HEAP_CANARY each allocation gets four check bytes after the
 * requested size. A damaged canary is reported by free and check as STATE. */
#define FUN_HEAP_CANARY 1u
#define FUN_HEAP_HEADER_ 16u
#define FUN_HEAP_MINIMUM_ 24u
#define FUN_HEAP_MAXIMUM_ 0x40000000u
typedef struct {
    uint32_t size;      /* whole block, multiple of 8; bit 0 set when in use */
    uint32_t previous;  /* size of the block before this one, 0 for the first */
    uint32_t requested; /* caller's byte count while in use */
    uint32_t guard;
} fun_heap_block_;
typedef struct {
    uint8_t *base;
    uint32_t size, options;
    size_t used, high_water, live;
    uint32_t failures, invalid_frees;
    uint32_t capabilities;
    uint8_t corrupt;
} fun_heap;

static inline uint32_t fun_heap_guard_(uint32_t offset, uint32_t size, uint32_t previous, uint32_t requested)
{
    uint32_t value = 0x46554e48u ^ (offset * 0x9e3779b1u) ^ size;
    value = (value << 13) | (value >> 19);
    value ^= previous * 0x85ebca6bu;
    value = (value << 7) | (value >> 25);
    return value ^ requested;
}
static inline fun_heap_block_ *fun_heap_at_(const fun_heap *heap, uint32_t offset)
{ return (fun_heap_block_ *)(void *)(heap->base + offset); }
static inline void fun_heap_seal_(const fun_heap *heap, uint32_t offset)
{
    fun_heap_block_ *block = fun_heap_at_(heap, offset);
    block->guard = fun_heap_guard_(offset, block->size, block->previous, block->requested);
}
/* A header is followed only after its guard and geometry are confirmed. */
static inline int fun_heap_valid_(const fun_heap *heap, uint32_t offset, uint32_t previous)
{
    if (offset > heap->size - FUN_HEAP_HEADER_) return 0;
    const fun_heap_block_ *block = fun_heap_at_(heap, offset);
    uint32_t size = block->size & ~7u;
    uint32_t tail = (heap->options & FUN_HEAP_CANARY) ? 4u : 0u;
    return block->guard == fun_heap_guard_(offset, block->size, block->previous, block->requested) &&
        !(block->size & 6u) && size >= FUN_HEAP_MINIMUM_ && size <= heap->size - offset &&
        block->previous == previous &&
        (!(block->size & 1u) || block->requested <= size - FUN_HEAP_HEADER_ - tail);
}
static inline void fun_heap_set_(const fun_heap *heap, uint32_t offset, uint32_t size,
                                 uint32_t previous, uint32_t requested)
{
    fun_heap_block_ *block = fun_heap_at_(heap, offset);
    block->size = size; block->previous = previous; block->requested = requested;
    fun_heap_seal_(heap, offset);
}
static inline void fun_heap_link_next_(const fun_heap *heap, uint32_t offset)
{
    uint32_t size = fun_heap_at_(heap, offset)->size & ~7u;
    if (offset + size < heap->size) {
        fun_heap_at_(heap, offset + size)->previous = size;
        fun_heap_seal_(heap, offset + size);
    }
}
/* The canary depends only on the block's position and requested size, so
 * relinking a neighbour does not change it. */
static inline uint8_t fun_heap_canary_byte_(uint32_t offset, uint32_t requested, unsigned index)
{ return (uint8_t)(fun_heap_guard_(offset, requested, 0x43414e41u, 0) >> (8u * index)); }
static inline int fun_heap_canary_ok_(const fun_heap *heap, uint32_t offset)
{
    const fun_heap_block_ *block = fun_heap_at_(heap, offset);
    const uint8_t *tail = heap->base + offset + FUN_HEAP_HEADER_ + block->requested;
    for (unsigned i = 0; i < 4; ++i)
        if (tail[i] != fun_heap_canary_byte_(offset, block->requested, i)) return 0;
    return 1;
}

/* The buffer must be aligned to 8 bytes. Usable size is rounded down to a
 * multiple of 8; each allocation costs 16 bytes of header. */
static inline int fun_heap_init(fun_heap *heap, void *buffer, size_t size,
                                uint32_t capabilities, uint32_t options)
{
    if (!heap || !buffer || ((uintptr_t)buffer & 7u) || (options & ~FUN_HEAP_CANARY) ||
        size < FUN_HEAP_MINIMUM_ || size > FUN_HEAP_MAXIMUM_ ||
        size > UINTPTR_MAX - (uintptr_t)buffer) return FUN_RUNTIME_INVALID;
    heap->base = (uint8_t *)buffer; heap->size = (uint32_t)size & ~7u; heap->options = options;
    heap->used = 0; heap->high_water = 0; heap->live = 0; heap->failures = 0;
    heap->invalid_frees = 0; heap->capabilities = capabilities; heap->corrupt = 0;
    fun_heap_set_(heap, 0, heap->size, 0, 0);
    return FUN_RUNTIME_OK;
}

/* On success *out is the address. Exhaustion (including fragmentation) is
 * FUN_RUNTIME_FULL, counted in failures, with *out null. Alignment is a power
 * of two up to 4096; at least 8 is always provided. */
static inline int fun_heap_alloc(fun_heap *heap, size_t size, size_t alignment, void **out)
{
    if (out) *out = 0;
    if (!heap || !heap->base || !out || !size || !fun_memory_power_of_two_(alignment) ||
        alignment > 4096u) return FUN_RUNTIME_INVALID;
    if (heap->corrupt) return FUN_RUNTIME_STATE;
    uint32_t tail = (heap->options & FUN_HEAP_CANARY) ? 4u : 0u;
    if (size > heap->size) {
        if (heap->failures != UINT32_MAX) ++heap->failures;
        return FUN_RUNTIME_FULL;
    }
    uint32_t need = (((uint32_t)size + tail + 7u) & ~7u) + FUN_HEAP_HEADER_;
    uint32_t align = alignment < 8u ? 8u : (uint32_t)alignment;
    for (uint32_t offset = 0, previous = 0; offset < heap->size;) {
        if (!fun_heap_valid_(heap, offset, previous)) { heap->corrupt = 1; return FUN_RUNTIME_STATE; }
        fun_heap_block_ *block = fun_heap_at_(heap, offset);
        uint32_t block_size = block->size & ~7u;
        if (!(block->size & 1u)) {
            uintptr_t payload = (uintptr_t)heap->base + offset + FUN_HEAP_HEADER_;
            uint32_t gap = (uint32_t)(-payload & (align - 1u));
            /* A front remainder must be able to hold its own free block. */
            while (gap && gap < FUN_HEAP_MINIMUM_) gap += align;
            if (gap <= block_size && need <= block_size - gap) {
                uint32_t start = offset, before = previous;
                if (gap) {
                    fun_heap_set_(heap, offset, gap, previous, 0);
                    start = offset + gap; before = gap;
                }
                uint32_t rest = block_size - gap - need, taken = need;
                if (rest < FUN_HEAP_MINIMUM_) { taken += rest; rest = 0; }
                fun_heap_set_(heap, start, taken | 1u, before, (uint32_t)size);
                if (rest) fun_heap_set_(heap, start + taken, rest, taken, 0);
                fun_heap_link_next_(heap, rest ? start + taken : start);
                if (tail) {
                    uint8_t *check = heap->base + start + FUN_HEAP_HEADER_ + size;
                    for (unsigned i = 0; i < 4; ++i) check[i] = fun_heap_canary_byte_(start, (uint32_t)size, i);
                }
                heap->used += taken; ++heap->live;
                if (heap->used > heap->high_water) heap->high_water = heap->used;
                *out = heap->base + start + FUN_HEAP_HEADER_;
                return FUN_RUNTIME_OK;
            }
        }
        previous = block_size; offset += block_size;
    }
    if (heap->failures != UINT32_MAX) ++heap->failures;
    return FUN_RUNTIME_FULL;
}

static inline int fun_heap_free(fun_heap *heap, void *pointer)
{
    if (!heap || !heap->base) return FUN_RUNTIME_INVALID;
    if (heap->corrupt) return FUN_RUNTIME_STATE;
    uintptr_t address = (uintptr_t)pointer, base = (uintptr_t)heap->base;
    uint32_t found = UINT32_MAX;
    if (pointer && address >= base + FUN_HEAP_HEADER_ && address - base < heap->size) {
        uint32_t wanted = (uint32_t)(address - base) - FUN_HEAP_HEADER_;
        for (uint32_t offset = 0, previous = 0; offset < heap->size && offset <= wanted;) {
            if (!fun_heap_valid_(heap, offset, previous)) { heap->corrupt = 1; return FUN_RUNTIME_STATE; }
            if (offset == wanted) { found = offset; break; }
            previous = fun_heap_at_(heap, offset)->size & ~7u; offset += previous;
        }
    }
    if (found == UINT32_MAX || !(fun_heap_at_(heap, found)->size & 1u)) {
        if (heap->invalid_frees != UINT32_MAX) ++heap->invalid_frees;
        return FUN_RUNTIME_INVALID;
    }
    fun_heap_block_ *block = fun_heap_at_(heap, found);
    uint32_t size = block->size & ~7u, previous = block->previous, start = found;
    if ((heap->options & FUN_HEAP_CANARY) && !fun_heap_canary_ok_(heap, found)) {
        heap->corrupt = 1; return FUN_RUNTIME_STATE;
    }
    uint32_t next = found + size;
    if (next < heap->size) {
        if (!fun_heap_valid_(heap, next, size)) { heap->corrupt = 1; return FUN_RUNTIME_STATE; }
        if (!(fun_heap_at_(heap, next)->size & 1u)) {
            uint32_t next_size = fun_heap_at_(heap, next)->size;
            uint32_t after = next + next_size;
            if (after < heap->size && !fun_heap_valid_(heap, after, next_size)) {
                heap->corrupt = 1; return FUN_RUNTIME_STATE;
            }
            size += next_size;
        }
    }
    heap->used -= block->size & ~7u; --heap->live;
    if (previous && !(fun_heap_at_(heap, found - previous)->size & 1u)) {
        /* The walk above already validated the preceding block. */
        start = found - previous; size += previous;
        previous = fun_heap_at_(heap, start)->previous;
    }
    fun_heap_set_(heap, start, size, previous, 0);
    fun_heap_link_next_(heap, start);
    return FUN_RUNTIME_OK;
}

/* Full walk: every guard, link, canary and the accounting totals. Also
 * reports the largest free payload, which is what fragmentation leaves. */
static inline int fun_heap_check(fun_heap *heap, size_t *largest_free)
{
    if (largest_free) *largest_free = 0;
    if (!heap || !heap->base) return FUN_RUNTIME_INVALID;
    if (heap->corrupt) return FUN_RUNTIME_STATE;
    size_t used = 0, live = 0, largest = 0;
    int free_before = 0;
    for (uint32_t offset = 0, previous = 0; offset < heap->size;) {
        if (!fun_heap_valid_(heap, offset, previous)) { heap->corrupt = 1; return FUN_RUNTIME_STATE; }
        const fun_heap_block_ *block = fun_heap_at_(heap, offset);
        uint32_t size = block->size & ~7u;
        if (block->size & 1u) {
            used += size; ++live; free_before = 0;
            if ((heap->options & FUN_HEAP_CANARY) && !fun_heap_canary_ok_(heap, offset)) {
                heap->corrupt = 1; return FUN_RUNTIME_STATE;
            }
        } else {
            /* Two adjacent free blocks mean a missed merge. */
            if (free_before) { heap->corrupt = 1; return FUN_RUNTIME_STATE; }
            free_before = 1;
            if (size - FUN_HEAP_HEADER_ > largest) largest = size - FUN_HEAP_HEADER_;
        }
        previous = size; offset += size;
    }
    if (used != heap->used || live != heap->live) { heap->corrupt = 1; return FUN_RUNTIME_STATE; }
    if (largest_free) *largest_free = largest;
    return FUN_RUNTIME_OK;
}

/* ---- Capability-directed allocation --------------------------------------
 * Takes the first heap that has every required capability. A heap lacking
 * one is never used as a fallback, so a DMA request cannot be satisfied from
 * external memory. No suitable heap is INVALID; suitable but full is FULL. */
static inline int fun_memory_alloc(fun_heap *const *heaps, size_t count, uint32_t required,
                                   size_t size, size_t alignment, void **out)
{
    if (out) *out = 0;
    if (!heaps || !out || !required) return FUN_RUNTIME_INVALID;
    int result = FUN_RUNTIME_INVALID;
    for (size_t i = 0; i < count; ++i) {
        if (!heaps[i] || (heaps[i]->capabilities & required) != required) continue;
        result = fun_heap_alloc(heaps[i], size, alignment, out);
        if (result != FUN_RUNTIME_FULL) return result;
    }
    return result;
}

/* ---- Bounce buffer --------------------------------------------------------
 * For a driver that needs `required` capabilities (typically
 * FUN_MEMORY_INTERNAL | FUN_MEMORY_DMA). If the caller's buffer already
 * qualifies it is used directly. Otherwise a temporary buffer is taken from
 * `heap`, which must itself have the capabilities, and the data is copied by
 * the CPU: in before the transfer when copy_in, out afterwards when asked.
 * An unknown or unsuitable buffer is never passed through. */
typedef struct {
    void *original, *usable;
    size_t size;
    fun_heap *heap;
} fun_bounce;

static inline int fun_bounce_begin(fun_bounce *bounce, const fun_memory_region *regions, size_t count,
                                   void *buffer, size_t size, uint32_t required, fun_heap *heap,
                                   size_t alignment, int copy_in)
{
    if (!bounce) return FUN_RUNTIME_INVALID;
    bounce->original = 0; bounce->usable = 0; bounce->size = 0; bounce->heap = 0;
    if (!buffer || !size || !required) return FUN_RUNTIME_INVALID;
    uint32_t have = fun_memory_query(regions, count, buffer, size);
    if (!have) return FUN_RUNTIME_INVALID; /* not memory this application declared */
    bounce->original = buffer; bounce->size = size;
    if ((have & required) == required && fun_memory_power_of_two_(alignment) &&
        !((uintptr_t)buffer & (alignment - 1))) {
        bounce->usable = buffer;
        return FUN_RUNTIME_OK;
    }
    if (!heap || (heap->capabilities & required) != required) { bounce->original = 0; return FUN_RUNTIME_INVALID; }
    int result = fun_heap_alloc(heap, size, alignment, &bounce->usable);
    if (result) { bounce->original = 0; return result; }
    bounce->heap = heap;
    if (copy_in)
        for (size_t i = 0; i < size; ++i) ((uint8_t *)bounce->usable)[i] = ((const uint8_t *)buffer)[i];
    return FUN_RUNTIME_OK;
}

/* Call exactly once after the transfer has stopped, including after a
 * failure or cancellation. `valid` bytes are copied back when copy_out. */
static inline int fun_bounce_end(fun_bounce *bounce, int copy_out, size_t valid)
{
    if (!bounce || !bounce->original || !bounce->usable) return FUN_RUNTIME_STATE;
    if (valid > bounce->size) return FUN_RUNTIME_INVALID;
    int result = FUN_RUNTIME_OK;
    if (bounce->heap) {
        if (copy_out)
            for (size_t i = 0; i < valid; ++i)
                ((uint8_t *)bounce->original)[i] = ((const uint8_t *)bounce->usable)[i];
        result = fun_heap_free(bounce->heap, bounce->usable);
    }
    bounce->original = 0; bounce->usable = 0; bounce->heap = 0;
    return result;
}
#ifdef __cplusplus
}
#endif
#endif

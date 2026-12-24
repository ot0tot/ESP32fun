/* SPDX-License-Identifier: MIT
 * Block-device contract shared by storage drivers (SD over SPI, RAM disks,
 * partition windows) and the filesystems above them. Header-only, no heap.
 */
#ifndef FUN_BLOCK_H
#define FUN_BLOCK_H
#include "fun_runtime.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Driver errors. Each driver may add its own codes below -100; these mean the
 * same thing everywhere:
 *   INVALID  arguments or a range outside the device
 *   NO_MEDIA the card/device did not answer within its bound (removed?)
 *   TIMEOUT  the device answered but did not finish within its bound
 *   IO       the device reported a data/CRC/write error
 *   STATE    not initialized, or a previous error requires reinitialization
 *   READONLY write to a write-protected device or partition */
enum {
    FUN_BLOCK_OK = 0, FUN_BLOCK_INVALID = -1, FUN_BLOCK_NO_MEDIA = -2,
    FUN_BLOCK_TIMEOUT = -3, FUN_BLOCK_IO = -4, FUN_BLOCK_STATE = -5,
    FUN_BLOCK_READONLY = -6, FUN_BLOCK_UNSUPPORTED = -7
};
#define FUN_BLOCK_SIZE 512u

/* read/write move `count` whole 512-byte blocks starting at `block`. sync
 * returns once every accepted write is in non-volatile storage (as far as
 * the device reports it). A failed write leaves the content of the blocks in
 * range undefined; earlier, synced blocks stay valid. Calls are bounded: a
 * driver that cannot reach its device returns an error instead of waiting. */
typedef struct {
    void *context;
    uint32_t block_count;
    int (*read)(void *context, uint32_t block, void *data, uint32_t count);
    int (*write)(void *context, uint32_t block, const void *data, uint32_t count);
    int (*sync)(void *context);
} fun_block_device;

static inline int fun_block_range_(const fun_block_device *d, uint32_t block, uint32_t count)
{
    return d && d->read && count && block < d->block_count && count <= d->block_count - block;
}

static inline int fun_block_read(const fun_block_device *d, uint32_t block, void *data, uint32_t count)
{
    if (!fun_block_range_(d, block, count) || !data) return FUN_BLOCK_INVALID;
    return d->read(d->context, block, data, count);
}

static inline int fun_block_write(const fun_block_device *d, uint32_t block, const void *data, uint32_t count)
{
    if (!fun_block_range_(d, block, count) || !data) return FUN_BLOCK_INVALID;
    if (!d->write) return FUN_BLOCK_READONLY;
    return d->write(d->context, block, data, count);
}

static inline int fun_block_sync(const fun_block_device *d)
{
    if (!d) return FUN_BLOCK_INVALID;
    return d->sync ? d->sync(d->context) : FUN_BLOCK_OK;
}

/* ---- Window: a bounded sub-range (a partition) of another device -------- */
typedef struct {
    const fun_block_device *parent;
    uint32_t first;
    uint8_t read_only;
} fun_block_window;

static inline int fun_block_window_read_(void *c, uint32_t block, void *data, uint32_t count)
{
    fun_block_window *w = (fun_block_window *)c;
    return fun_block_read(w->parent, w->first + block, data, count);
}
static inline int fun_block_window_write_(void *c, uint32_t block, const void *data, uint32_t count)
{
    fun_block_window *w = (fun_block_window *)c;
    if (w->read_only) return FUN_BLOCK_READONLY;
    return fun_block_write(w->parent, w->first + block, data, count);
}
static inline int fun_block_window_sync_(void *c)
{
    return fun_block_sync(((fun_block_window *)c)->parent);
}

/* The window's own range checks run before the parent's, so a filesystem on a
 * partition can never touch blocks outside it. */
static inline int fun_block_window_init(fun_block_device *out, fun_block_window *w,
                                        const fun_block_device *parent, uint32_t first,
                                        uint32_t count, int read_only)
{
    if (!out || !w || !parent || !count || first >= parent->block_count ||
        count > parent->block_count - first) return FUN_BLOCK_INVALID;
    w->parent = parent; w->first = first; w->read_only = read_only ? 1u : 0u;
    out->context = w; out->block_count = count;
    out->read = fun_block_window_read_;
    out->write = (w->read_only || !parent->write) ? 0 : fun_block_window_write_;
    out->sync = fun_block_window_sync_;
    return FUN_BLOCK_OK;
}

/* ---- MBR partition table ------------------------------------------------
 * Reads block 0 into `scratch` (512 bytes). Fills up to four primary entries;
 * an entry with type 0 is unused. Returns the number of used entries, 0 for
 * a "superfloppy" (no valid MBR signature, or block 0 is a FAT boot sector),
 * or a negative error. An entry that extends past the device, overlaps
 * another, or starts at block 0 is rejected as FUN_BLOCK_IO rather than
 * returned. GPT protective entries (type 0xEE) are reported as such; GPT
 * itself is not parsed. Extended partitions (0x05/0x0F) are reported, not
 * followed. */
typedef struct { uint8_t type, bootable; uint32_t first, count; } fun_block_partition;

static inline uint32_t fun_block_le32_(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline int fun_block_is_fat_boot_(const uint8_t *b)
{
    /* Jump instruction plus a power-of-two sector size of 512..4096. */
    unsigned bytes = (unsigned)b[11] | (unsigned)b[12] << 8;
    return (b[0] == 0xeb || b[0] == 0xe9) && bytes >= 512 && bytes <= 4096 && !(bytes & (bytes - 1u));
}

static inline int fun_block_mbr(const fun_block_device *d, uint8_t *scratch,
                                fun_block_partition entries[4])
{
    if (!d || !scratch || !entries) return FUN_BLOCK_INVALID;
    int error = fun_block_read(d, 0, scratch, 1);
    if (error) return error;
    for (unsigned i = 0; i < 4; ++i) entries[i] = (fun_block_partition){0, 0, 0, 0};
    if (scratch[510] != 0x55 || scratch[511] != 0xaa || fun_block_is_fat_boot_(scratch)) return 0;
    int used = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t *e = scratch + 446 + 16 * i;
        if ((e[0] & 0x7fu) || !e[4]) { if (e[0] & 0x7fu) return FUN_BLOCK_IO; continue; }
        uint32_t first = fun_block_le32_(e + 8), count = fun_block_le32_(e + 12);
        if (!first || !count || first >= d->block_count || count > d->block_count - first) {
            if (e[4] == 0xee) { entries[i] = (fun_block_partition){0xee, 0, first, count}; ++used; continue; }
            return FUN_BLOCK_IO;
        }
        for (unsigned j = 0; j < i; ++j) {
            const fun_block_partition *p = &entries[j];
            if (p->type && p->type != 0xee && first < p->first + p->count && p->first < first + count)
                return FUN_BLOCK_IO;
        }
        entries[i] = (fun_block_partition){e[4], (uint8_t)(e[0] >> 7), first, count};
        ++used;
    }
    return used;
}

/* ---- RAM disk: for tests and staging; storage is caller-owned ----------- */
typedef struct { uint8_t *data; uint32_t blocks; uint32_t reads, writes, syncs; } fun_block_ram;

static inline int fun_block_ram_read_(void *c, uint32_t block, void *data, uint32_t count)
{
    fun_block_ram *r = (fun_block_ram *)c;
    uint8_t *to = (uint8_t *)data; const uint8_t *from = r->data + (size_t)block * FUN_BLOCK_SIZE;
    for (size_t i = 0; i < (size_t)count * FUN_BLOCK_SIZE; ++i) to[i] = from[i];
    ++r->reads; return FUN_BLOCK_OK;
}
static inline int fun_block_ram_write_(void *c, uint32_t block, const void *data, uint32_t count)
{
    fun_block_ram *r = (fun_block_ram *)c;
    const uint8_t *from = (const uint8_t *)data; uint8_t *to = r->data + (size_t)block * FUN_BLOCK_SIZE;
    for (size_t i = 0; i < (size_t)count * FUN_BLOCK_SIZE; ++i) to[i] = from[i];
    ++r->writes; return FUN_BLOCK_OK;
}
static inline int fun_block_ram_sync_(void *c) { ++((fun_block_ram *)c)->syncs; return FUN_BLOCK_OK; }

static inline int fun_block_ram_init(fun_block_device *out, fun_block_ram *r, void *data, uint32_t blocks)
{
    size_t max_blocks = SIZE_MAX / FUN_BLOCK_SIZE;
    if (!out || !r || !data || !blocks || (size_t)blocks > max_blocks)
        return FUN_BLOCK_INVALID;
    *r = (fun_block_ram){(uint8_t *)data, blocks, 0, 0, 0};
    out->context = r; out->block_count = blocks;
    out->read = fun_block_ram_read_; out->write = fun_block_ram_write_; out->sync = fun_block_ram_sync_;
    return FUN_BLOCK_OK;
}
#ifdef __cplusplus
}
#endif
#endif

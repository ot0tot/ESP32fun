/* SPDX-License-Identifier: MIT */
#ifndef FUN_FLASH_H
#define FUN_FLASH_H
#include "fun_runtime.h"
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_FLASH_LAYOUT_VERSION 1u
#define FUN_FLASH_MAX_PARTITIONS 12u
#define FUN_FLASH_NAME_BYTES 16u
#define FUN_FLASH_WORK_BYTES 64u

enum {
    FUN_FLASH_IO = -20, FUN_FLASH_PROTECTED = -21,
    FUN_FLASH_NEEDS_ERASE = -22, FUN_FLASH_VERIFY = -23,
    FUN_FLASH_WEAR_LIMIT = -24
};
enum { FUN_FLASH_BOOT, FUN_FLASH_IMAGE, FUN_FLASH_METADATA,
       FUN_FLASH_SETTINGS, FUN_FLASH_FILESYSTEM, FUN_FLASH_SCRATCH };
enum { FUN_FLASH_READ_ONLY = 0, FUN_FLASH_WRITABLE = 1 };
typedef struct {uint32_t offset,size;} fun_flash_exclusion;

typedef struct {
    uint32_t jedec_id, capacity, page_size, erase_size;
    /* Address/length granularity. Core work buffers are 4-byte aligned;
     * a DMA transport needing stronger alignment must provide its own staging. */
    uint32_t read_alignment, program_alignment;
    /* Backend-supplied physical exclusion, independent of partition labels.
     * Main flash must cover the running image/loader here. Zero size is only
     * appropriate for a device containing no executable/boot/metadata state. */
    uint32_t protected_offset, protected_size;
} fun_flash_geometry;
typedef struct {
    char name[FUN_FLASH_NAME_BYTES];
    uint32_t offset, size, kind, writable;
    /* Erase attempts, including failed attempts, allowed in this open session.
     * Record these externally for wear accounting across resets. */
    uint32_t erase_budget;
} fun_flash_partition;

/* These are transport hooks, not unbounded ROM calls. A hook must consume the
 * shared remaining poll budget and return TIMEOUT before exceeding it. Return
 * success only with its command complete and the device idle. A timeout may
 * leave a physical erase/program in progress; sync must recover that state.
 * All hooks, code, buffers and interrupt handlers must remain usable during any
 * cache/controller transition. Transport ownership must include other clients,
 * caches, radios and cores; this object's lock cannot own those for the backend.
 * No hook may allocate, print, or reenter except to observe a BUSY rejection. */
typedef struct {
    int (*identify)(void *, fun_flash_geometry *, uint32_t *);
    int (*read)(void *, uint32_t, void *, uint32_t, uint32_t *);
    int (*program)(void *, uint32_t, const void *, uint32_t, uint32_t *);
    int (*erase)(void *, uint32_t, uint32_t, uint32_t *);
    int (*sync)(void *, uint32_t *);
    int (*in_isr)(void *); /* Optional only for a serialized main-only caller. */
    void *context;
} fun_flash_backend;

typedef struct {
    fun_flash_backend backend;
    fun_critical_section critical;
    fun_flash_geometry geometry;
    fun_flash_partition partitions[FUN_FLASH_MAX_PARTITIONS];
    uint32_t erases[FUN_FLASH_MAX_PARTITIONS];
    uint32_t configured, ready, busy, needs_sync, count, layout_capacity;
    uint32_t read_words[FUN_FLASH_WORK_BYTES / 4];
    uint32_t program_words[FUN_FLASH_WORK_BYTES / 4];
} fun_flash;

/* Zero-initialize storage. Partition definitions are copied. Version/capacity,
 * full-sector ranges, names, overlap and protected partition kinds are checked.
 * A failed identify can leave configured storage requiring sync/deinit; inspect
 * ready rather than treating a failed open as an initialized device.
 * A critical pair is required for shared access. Without it callers serialize.
 * The backend must additionally serialize every physical-controller user. */
int fun_flash_init(fun_flash *, const fun_flash_backend *, const fun_critical_section *,
                   uint32_t version, uint32_t layout_capacity,
                   const fun_flash_partition *, uint32_t count, uint32_t budget);
int fun_flash_probe(fun_flash *, uint32_t budget);
int fun_flash_sync(fun_flash *, uint32_t budget);
int fun_flash_deinit(fun_flash *, uint32_t budget);

/* Offsets are partition-relative; no public raw-address write/erase API exists.
 * BOOT/IMAGE/METADATA are immutable through this API even if mislabelled writable.
 * Buffers must not overlap the fun_flash object and remain alive/unchanged until
 * return. Program preflights the ENTIRE range for forbidden 0->1 transitions
 * before any program command; successful chunks are then read back byte-for-byte.
 * transferred reports only verified bytes (or complete verified erase blocks).
 * Failure may modify flash beyond that prefix. No multi-page atomicity is claimed.
 * A backend error/verification failure quarantines access until successful sync.
 * Calls are synchronous; budgets bound hook work, not microseconds. CPU blocking,
 * interrupt service and radio quiet time depend on the qualified backend. */
int fun_flash_read(fun_flash *, unsigned partition, uint32_t offset,
                   void *data, uint32_t length, uint32_t budget, uint32_t *transferred);
int fun_flash_program(fun_flash *, unsigned partition, uint32_t offset,
                      const void *data, uint32_t length, uint32_t budget, uint32_t *transferred);
int fun_flash_erase(fun_flash *, unsigned partition, uint32_t offset,
                    uint32_t length, uint32_t budget, uint32_t *transferred);
#ifdef __cplusplus
}
#endif
#endif

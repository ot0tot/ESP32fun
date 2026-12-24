/* SPDX-License-Identifier: MIT
 * Retained crash records: double-slot A/B retained storage for fault,
 * panic, stack-guard and watchdog diagnostics.
 *
 * Fault-handler contract:
 * - fun_crash_record_write() uses no heap, no locks, no console output and no
 *   flash or filesystem access, and keeps stack use tiny so it can run from a
 *   fault or panic path without depending on an intact application stack.
 * - A new record always writes to the inactive slot and seals magic last with
 *   a memory barrier, so an interrupted or corrupt write preserves the last
 *   valid record in the other slot.
 * - Export to the console and persistence to flash/settings
 *   (fun_crash_persist_pending) run only in main context after reboot.
 */
#ifndef FUN_CRASH_H
#define FUN_CRASH_H
#include <stddef.h>
#include <stdint.h>
#include "fun_runtime.h"
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_CRASH_MAGIC UINT32_C(0x43525331) /* "CRS1" */
#define FUN_CRASH_VERSION 1u
#define FUN_CRASH_CONTEXT_WORDS 4u
#define FUN_CRASH_BUILD_ID_MAX 32u

#if defined(__GNUC__)
#define FUN_CRASH_RETAINED __attribute__((section(".noinit"), aligned(4)))
#else
#define FUN_CRASH_RETAINED
#endif

typedef enum {
    FUN_CRASH_NONE = 0,
    FUN_CRASH_PANIC = 1,
    FUN_CRASH_ILLEGAL_INSTR = 2,
    FUN_CRASH_ACCESS_FAULT = 3,
    FUN_CRASH_STACK_GUARD = 4,
    FUN_CRASH_WATCHDOG = 5,
    FUN_CRASH_BROWNOUT = 6,
    FUN_CRASH_SOFTWARE_RESET = 7,
    FUN_CRASH_OTHER = 8
} fun_crash_kind;

typedef enum {
    FUN_RESET_UNKNOWN = 0,
    FUN_RESET_POWER_ON = 1,
    FUN_RESET_SOFTWARE = 2,
    FUN_RESET_WATCHDOG = 3,
    FUN_RESET_BROWNOUT = 4,
    FUN_RESET_DEEP_SLEEP = 5
} fun_crash_reset_class;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;
    uint32_t kind;
    uint32_t reset_class;
    uint32_t raw_reset_reason;
    uint32_t pc;
    uint32_t cause;
    uint32_t fault_addr;
    uint32_t sp;
    uint32_t code;
    uint32_t context[FUN_CRASH_CONTEXT_WORDS];
    char build_id[FUN_CRASH_BUILD_ID_MAX];
    uint32_t crc32;
} fun_crash_record;

typedef struct {
    fun_crash_record slots[2];
    uint32_t exported_sequence;
    uint32_t exported_crc32;
} fun_crash_store;

typedef struct {
    fun_crash_kind kind;
    fun_crash_reset_class reset_class;
    uint32_t raw_reset_reason;
    uint32_t pc;
    uint32_t cause;
    uint32_t fault_addr;
    uint32_t sp;
    uint32_t code;
    uint32_t context[FUN_CRASH_CONTEXT_WORDS];
    const char *build_id;
} fun_crash_input;

typedef int (*fun_crash_persist_fn)(void *user, const fun_crash_record *record);

/* Compute the IEEE CRC-32 of a crash record (excluding the trailing crc32). */
uint32_t fun_crash_record_crc32(const fun_crash_record *record);

/* Validate one crash record slot (magic, version, nonzero sequence, kind,
 * NUL-terminated build_id, and CRC-32). Returns 1 if intact, 0 otherwise. */
int fun_crash_record_valid(const fun_crash_record *record);

/* Explicitly clear both retained slots (main context). */
int fun_crash_store_clear(fun_crash_store *store);

/* Fault-safe write to the inactive slot. Preserves the newest valid record in
 * the other slot if interrupted. Returns FUN_RUNTIME_OK, INVALID or OVERFLOW. */
int fun_crash_record_write(fun_crash_store *store, const fun_crash_input *input);

/* Read the newest intact record across both slots. Returns FUN_RUNTIME_OK,
 * FUN_RUNTIME_EMPTY (no valid record) or FUN_RUNTIME_INVALID. */
int fun_crash_read_latest(const fun_crash_store *store, fun_crash_record *out);

/* Returns 1 if the latest valid record has not yet been persisted/exported. */
int fun_crash_has_pending(const fun_crash_store *store);

/* Main-context helper: if a valid unpersisted record exists, invoke writer()
 * once and mark its sequence exported only if writer() returns 0. Returns
 * FUN_RUNTIME_OK (persisted), FUN_RUNTIME_EMPTY (none pending), or writer's
 * nonzero error code. */
int fun_crash_persist_pending(fun_crash_store *store, fun_crash_persist_fn writer, void *user);

/* Human-readable names for kind and reset class. */
const char *fun_crash_kind_name(uint32_t kind);
const char *fun_crash_reset_name(uint32_t reset_class);

/* Bounded deterministic ASCII formatter (no stdio/heap). Returns formatted
 * length (excluding NUL) on success, or negative FUN_RUNTIME_* on error/short
 * buffer. Always NUL-terminates when capacity > 0. */
int fun_crash_format(const fun_crash_record *record, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif

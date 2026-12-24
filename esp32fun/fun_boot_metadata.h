/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_METADATA_H
#define FUN_BOOT_METADATA_H
#include "fun_runtime.h"
#ifdef __cplusplus
extern "C" {
#endif
#define FUN_BOOT_META_BANK_BYTES 4096u
#define FUN_BOOT_META_RECORD_BYTES 256u
#define FUN_BOOT_META_RECORDS 16u
#define FUN_BOOT_SLOT_NONE UINT32_MAX
enum {FUN_BOOT_META_EMPTY=-70,FUN_BOOT_META_CORRUPT=-71,FUN_BOOT_META_CONFLICT=-72,
      FUN_BOOT_META_STALE=-73,FUN_BOOT_META_FOREIGN=-74,FUN_BOOT_META_WEAR=-75,FUN_BOOT_META_IO=-76};
enum {FUN_BOOT_CONFIRMED=1,FUN_BOOT_PENDING=2,FUN_BOOT_TRIAL=3,FUN_BOOT_INVALID=4};
typedef struct {uint32_t bytes;uint64_t version;uint8_t header_id[64];} fun_boot_slot;
typedef struct {
    uint32_t phase,confirmed,candidate,attempts,limit;
    int32_t last_error;
    fun_boot_slot slots[2];
} fun_boot_state;
/* Offsets are relative to the dedicated 8192-byte metadata region. Read/program
 * hooks get <=64 bytes; erase gets exactly one aligned 4096-byte bank. Every
 * hook must finish its full operation or report error, consuming (never adding)
 * from the shared remaining budget. Sync must settle ambiguous earlier I/O.
 * Caller exclusively owns controller/region/caches/other cores for the context
 * lifetime. These are privileged hooks, not ordinary writable SCRATCH aliases.
 * No heap, console, reentry or implicit watchdog feed; ISR query is pure. */
typedef struct {
    int (*read)(void *,uint32_t,void *,uint32_t,uint32_t *);
    int (*program)(void *,uint32_t,const void *,uint32_t,uint32_t *);
    int (*erase)(void *,uint32_t,uint32_t,uint32_t *);
    int (*sync)(void *,uint32_t *);
    int (*in_isr)(void *);
    void *context;
} fun_boot_metadata_io;
/* Caller-owned, zero-initialized, serialized main/task use on one active CPU.
 * Do not modify fields, buffers, source state or hook objects during calls.
 * Poll budgets bound I/O work, not microseconds. Erase attempts (including failed
 * attempts) are counted per bank per session; accumulate them across restarts.
 * Fixed-width wire encoding is independent of C structure padding. */
typedef struct {
    fun_boot_metadata_io io;
    uint32_t configured,busy,ready,needs_scan,has_state;
    uint32_t chip_id,slot_bytes,erase_limit;
    uint8_t memory_id[16];
    uint64_t sequence;
    uint32_t bank,next_record[2],erases[2],dirty_records,invalid_records;
    fun_boot_state state;
    uint32_t raw_words[64],best_words[64],compare_words[64];
    uint64_t seen_sequences[32];uint32_t seen_offsets[32];
} fun_boot_metadata;
/* Init makes no I/O. Mount never formats. EMPTY means both banks erased and a
 * first explicit commit is allowed. Invalid-only or foreign metadata requires
 * defined recovery/provisioning, not silent erasure. A failed/ambiguous I/O
 * quarantines state until a successful mount/rescan. */
int fun_boot_metadata_init(fun_boot_metadata *,const fun_boot_metadata_io *,uint32_t chip_id,
    const uint8_t memory_id[16],uint32_t slot_bytes,uint32_t erase_limit);
int fun_boot_metadata_mount(fun_boot_metadata *,uint32_t *budget);
/* Trusted primitive: validates record shape, not image signatures or state
 * transitions. The boot manager supplies verified identities/transitions.
 * expected_sequence is zero only for erased media. Complete body readback and
 * sync precede the separate commit-marker program; full record readback follows.
 * On any uncertainty rescan, rather than retrying from a cached old sequence. */
int fun_boot_metadata_commit(fun_boot_metadata *,const fun_boot_state *,uint64_t expected_sequence,uint32_t *budget);
const fun_boot_state *fun_boot_metadata_get_state(const fun_boot_metadata *);
#ifdef __cplusplus
}
#endif
#endif

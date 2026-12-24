/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_UPDATE_H
#define FUN_BOOT_UPDATE_H
#include "fun_boot_manager.h"
#include "fun_flash_layouts.h"
#ifdef __cplusplus
extern "C" {
#endif
#define FUN_BOOT_UPDATE_CHUNK 256u
enum {FUN_BOOT_CHUNK_CRC=-83,FUN_BOOT_DUPLICATE=-84};
/* Replaces additional physical exclusions atomically after validating all of
 * them, without altering the immutable loader exclusion supplied at open.
 * The hook owns the SAME physical device as backend.context. No flash commands,
 * blocking, allocation, console or reentry. The native callback is
 * fun_flash_native_protect (requires boot_manager and an identified controller). */
typedef int (*fun_boot_update_protect)(void *,const fun_flash_exclusion *,uint32_t count);
typedef struct {
    uint32_t ready,active,slot,total,received,phase,confirmed,candidate;
    int32_t last_result;
    uint64_t sequence,read_calls,program_calls,erase_calls;
} fun_boot_update_status;
typedef struct {
    fun_boot_manager manager;
    fun_flash_backend backend;
    fun_flash_geometry geometry;
    fun_boot_update_protect protect;
    const fun_flash_layout *layout;
    uint32_t configured,busy,ready,identified,active,slot,total,received;
    uint32_t erase_limit,erase_attempts[2];
    int32_t last_result;
    uint64_t read_calls,program_calls,erase_calls;
    uint32_t chunk_words[64],work_words[16];
} fun_boot_update;
/* Optional privileged engine, not an ordinary writable fun_flash partition.
 * Initialize zeroed caller storage. The caller already owns a bounded backend,
 * all controller/cache/core users and its immutable 0..64KiB loader exclusion.
 * The backend must support byte read/program, power-of-two pages 4..4096 bytes,
 * uniform 4KiB erase and physical additional exclusions. These conditions are
 * checked before any writes. Choose an explicit 1/2/4MiB reference layout;
 * larger detected flash is allowed, smaller flash is rejected. policy's maximum
 * image length must equal the chosen slot size. No automatic formatting.
 * Callbacks/context/tables are immutable, serialized main/task only, no heap,
 * console, background cores/DMA/radio or implicit watchdog feed. During load all
 * engine/writer/policy state and stack must be protected from destinations.
 * For verification/confirmation only they may instead use safe application SRAM.
 * Poll budgets are shared remaining I/O work, not microseconds or crypto time.
 * Failed init can retain configured state: sync/deinit before closing backend. */
int fun_boot_update_init(fun_boot_update *,const fun_flash_backend *,fun_boot_update_protect,
    uint32_t reference_capacity,const fun_boot_image_policy *,uint32_t trial_limit,
    uint32_t metadata_erase_limit,uint32_t slot_erase_limit,uint32_t *budget);
/* After uncertainty, rescan settles physical I/O, protects BOTH slots, then
 * parses metadata and applies its verified role protections. EMPTY is explicit
 * erased metadata; dirty invalid-only/foreign metadata is recovery. An unfinished
 * active transfer must be aborted first. Reset loses transfer progress: restart
 * with begin (which erases again), never infer resume from partial flash. */
int fun_boot_update_rescan(fun_boot_update *,uint32_t *budget);
/* factory=1 is required exactly when there is no confirmed image. Begin erases
 * ceil(total/4096) inactive blocks; it never touches active/loader/metadata or
 * storage partitions. No image is staged until full physical verification at
 * finish. Bound the erase attempts per slot/session, including failed calls. */
int fun_boot_update_begin(fun_boot_update *,unsigned slot,uint32_t total,unsigned factory,uint32_t *budget);
/* 1..256-byte chunks, IEEE CRC32, sequential offsets. An exact earlier duplicate
 * reads/compares and performs no program/erase. Gaps, partial overlaps, changed
 * duplicates and bad CRC return errors without accepting bytes. A failed fresh
 * program may change a prefix; quarantine forces sync and a clean restart.
 * The input is snapshotted before hooks, preflighted, then programmed in bounded
 * page-aware <=64-byte calls and read back. Only complete verified chunks count.
 * CRC protects transport integrity, not authorization; signed finish does that. */
int fun_boot_update_write(fun_boot_update *,uint32_t offset,const void *,uint32_t bytes,uint32_t crc32,uint32_t *budget);
int fun_boot_update_finish(fun_boot_update *,uint32_t *budget);
/* Abort settles an unfinished transfer but never removes durable PENDING/TRIAL
 * metadata. Finish success means staged, not booted/healthy/confirmed. */
int fun_boot_update_abort(fun_boot_update *,uint32_t *budget);
int fun_boot_update_get_status(fun_boot_update *,fun_boot_update_status *);
int fun_boot_update_select(fun_boot_update *,fun_boot_choice *,uint32_t *budget);
int fun_boot_update_load(fun_boot_update *,const fun_boot_choice *,const fun_boot_writer *,uint32_t *budget);
int fun_boot_update_confirm(fun_boot_update *,const fun_boot_choice *,uint32_t *budget);
/* Deinit only settles/relinquishes THIS context; the caller must then close its
 * native backend. A failed deinit retains ownership for bounded recovery. */
int fun_boot_update_deinit(fun_boot_update *,uint32_t *budget);
#ifdef __cplusplus
}
#endif
#endif

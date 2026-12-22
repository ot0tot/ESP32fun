/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_MANAGER_H
#define FUN_BOOT_MANAGER_H
#include "fun_boot_image.h"
#include "fun_boot_metadata.h"
#ifdef __cplusplus
extern "C" {
#endif
enum {FUN_BOOT_ATTEMPTS=-80,FUN_BOOT_RECOVERY=-81,FUN_BOOT_IDENTITY=-82};
/* Relative reads from exactly one immutable A/B slot. Own both slots and the
 * metadata controller for each call; no slot can change while being verified.
 * This interface deliberately has no slot write/erase operation. */
typedef struct {
    int (*read)(void *,unsigned slot,uint32_t offset,void *,uint32_t length,uint32_t *budget);
    int (*in_isr)(void *);
    void *context;
} fun_boot_slots;
/* A ticket binds a single durable trial transition. It is not an untrusted
 * network message. The actual loader must preserve it in protected handoff
 * SRAM across application startup; a reset invalidates that handoff. */
typedef struct {
    uint32_t slot,trial,bytes,entry;
    uint64_t sequence,version;
    uint8_t header_id[64];
} fun_boot_choice;
typedef struct {
    fun_boot_metadata metadata;
    fun_boot_image image;
    fun_boot_slots slots;
    fun_boot_image_policy policy;
    fun_boot_choice selected;
    uint32_t configured,busy,mounted,selected_valid,reading_slot,trial_limit;
} fun_boot_manager;
/* Zero-initialize. Serialized, main/task only, one CPU. Keep manager, policy
 * tables, hooks, writer and stack outside all application load destinations
 * during load. Verification/confirmation-only users may use safe application SRAM.
 * Init performs no I/O; mount never formats or silently provisions an image.
 * The metadata erase limit is per context/session, not lifetime wear tracking. */
int fun_boot_manager_init(fun_boot_manager *,const fun_boot_metadata_io *,const fun_boot_slots *,
                         const fun_boot_image_policy *,uint32_t trial_limit,uint32_t erase_limit);
int fun_boot_manager_mount(fun_boot_manager *,uint32_t *budget);
/* Explicit factory provisioning or staging of an already written inactive
 * image. Verify signature/payload first, then commit PENDING. Never replace a
 * confirmed slot or a pending/trial image. Update delivery is a separate API. */
int fun_boot_manager_stage(fun_boot_manager *,unsigned slot,uint32_t image_bytes,uint32_t *budget);
/* Each call consumes a durable attempt before returning a trial choice.
 * Repeated calls are repeated attempts, not a status query. Exhaustion or a
 * permanently invalid candidate commits INVALID and verifies the confirmed
 * fallback. Transient I/O failures require recovery rather than an unsafe jump. */
int fun_boot_manager_select(fun_boot_manager *,fun_boot_choice *,uint32_t *budget);
/* Reverify, copy/readback via the trusted writer, and check the selected exact
 * header identity again. Never jumps or starts/feeds/disarms a watchdog. */
int fun_boot_manager_load(fun_boot_manager *,const fun_boot_choice *,const fun_boot_writer *,uint32_t *budget);
/* Called explicitly by a healthy application with its protected loader ticket.
 * Reverify the candidate and durably commit CONFIRMED before the caller may
 * disarm the inherited watchdog. Account for full-image verification in that
 * watchdog deadline; the I/O budget does not bound crypto CPU time. A lost
 * success reply is idempotent only for the immediately following exact record.
 * A confirmed/fallback (trial=0) ticket verifies the current record and image
 * without writing metadata, allowing healthy ordinary boots to disarm too.
 * This API alone does not establish health, proof of execution or ticket
 * authenticity: those are mandatory responsibilities of loader integration. */
int fun_boot_manager_confirm(fun_boot_manager *,const fun_boot_choice *,uint32_t *budget);
#ifdef __cplusplus
}
#endif
#endif

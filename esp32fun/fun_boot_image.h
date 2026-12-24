/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_IMAGE_H
#define FUN_BOOT_IMAGE_H
#include "fun_runtime.h"
#include "third_party/monocypher/monocypher-ed25519.h"
#ifdef __cplusplus
extern "C" {
#endif
#define FUN_BOOT_HEADER_BYTES 512u
#define FUN_BOOT_SIGNED_BYTES 448u
#define FUN_BOOT_MAX_SEGMENTS 16u
#define FUN_BOOT_IO_BYTES 256u
enum {FUN_BOOT_FORMAT=-60,FUN_BOOT_AUTH=-61,FUN_BOOT_RANGE=-62,
      FUN_BOOT_VERSION=-63,FUN_BOOT_DIGEST=-64,FUN_BOOT_IO=-65};
enum {FUN_BOOT_EXECUTE=1,FUN_BOOT_DATA=2};
/* Explicit virtual-to-physical aliases prevent overlapping instruction/data
 * aliases from bypassing exclusions. Whitelist only real application SRAM;
 * exclude caches, MMIO, ROM, loader code/data/workspace and the loader stack.
 * Application stacks/BSS are NOLOAD and must not be payload destinations. */
typedef struct {uint32_t address,physical,bytes,flags;} fun_boot_region;
typedef struct {uint32_t physical,bytes;} fun_boot_exclusion;
typedef struct {uint8_t id[16],public_key[32];} fun_boot_key;
typedef struct {
    uint32_t chip_id,max_image_bytes;
    uint64_t minimum_version,maximum_version;
    uint32_t trial_group,trial_input_hz,trial_timeout_us;
    uint8_t memory_id[16];
    const fun_boot_region *regions;unsigned region_count;
    const fun_boot_exclusion *excluded;unsigned excluded_count;
    const fun_boot_key *keys;unsigned key_count;
} fun_boot_image_policy;
/* The caller owns the source and all other controller clients/cores for the
 * whole call. Each hook completes its entire bounded chunk or returns an error.
 * Hooks may consume but never increase the shared poll budget. Positive errors
 * become FUN_BOOT_IO. No allocation, console, reentry or implicit watchdog feed.
 * The ISR query must be truthful and pure. Budget units bound I/O calls/polls,
 * not cryptographic CPU time. */
typedef struct {
    int (*read)(void *,uint32_t offset,void *,uint32_t length,uint32_t *budget);
    int (*in_isr)(void *);void *context;
} fun_boot_reader;
typedef struct {
    int (*write)(void *,uint32_t address,const void *,uint32_t length,uint32_t *budget);
    void *context;
} fun_boot_writer;
typedef struct {uint32_t address,bytes,offset,flags;} fun_boot_segment;
typedef struct {
    uint32_t entry,payload_bytes,segment_count,loaded;
    uint64_t version;
    uint8_t digest[64],key_id[16];
    fun_boot_segment segments[FUN_BOOT_MAX_SEGMENTS];
} fun_boot_image_info;
/* Zero-initialize, then init once. Serialized, one active CPU, main/task only.
 * For loading, keep context, immutable policy/key tables, buffers and stack in
 * protected loader SRAM, outside every permitted destination. Verification-only
 * calls may use safe application SRAM; they never write a destination. The trusted
 * writer maps validated addresses to SRAM and must not execute partial output.
 * Do not mutate these objects from callbacks, DMA or another core. */
typedef struct {
    uint32_t configured,busy,valid;
    uint8_t header[FUN_BOOT_HEADER_BYTES],io[FUN_BOOT_IO_BYTES];
    crypto_sha512_ctx hash;
    fun_boot_image_info info;
} fun_boot_image;
int fun_boot_image_init(fun_boot_image *);
/* The signed manifest also binds the selected MWDT group/source/period and
 * requires strict inheritance. Policy must match the selector's actual guard.
 * Key IDs are the first 16 bytes of SHA-512(public_key). A key is explicitly
 * pinned in loader policy; no network-supplied key becomes trusted. */
void fun_boot_image_key_id(const uint8_t public_key[32],uint8_t id[16]);
int fun_boot_image_verify(fun_boot_image *,const fun_boot_reader *,uint32_t image_bytes,
    const fun_boot_image_policy *,uint32_t *budget);
/* Verify the complete signed image BEFORE the first write, copy only validated
 * destinations, then hash copied source bytes again before reporting loaded.
 * Source changes/read/write failures leave partial SRAM unexecutable. This call
 * never jumps, confirms a trial, writes boot metadata or starts a watchdog. */
int fun_boot_image_load(fun_boot_image *,const fun_boot_reader *,uint32_t image_bytes,
    const fun_boot_image_policy *,const fun_boot_writer *,uint32_t *budget);
const fun_boot_image_info *fun_boot_image_get_info(const fun_boot_image *);
#ifdef __cplusplus
}
#endif
#endif

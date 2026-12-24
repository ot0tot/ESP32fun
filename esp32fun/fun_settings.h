/* SPDX-License-Identifier: MIT */
#ifndef FUN_SETTINGS_H
#define FUN_SETTINGS_H
#include "fun_flash.h"
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_SETTINGS_KEY_MAX 32u
#define FUN_SETTINGS_VALUE_MAX 256u
#define FUN_SETTINGS_RECORD_BYTES 316u
enum { FUN_SETTINGS_CORRUPT=-30, FUN_SETTINGS_VERSION=-31,
       FUN_SETTINGS_NOT_FOUND=-32, FUN_SETTINGS_BUFFER=-33 };

typedef struct {
    uint8_t key[FUN_SETTINGS_KEY_MAX];
    uint32_t key_length, value_length, offset;
} fun_settings_entry;
typedef struct {
    fun_flash *flash;
    fun_settings_entry *entries;
    uint32_t capacity, count, partition, bank_bytes, active, generation;
    uint32_t schema, tail, sequence, mounted, busy, dirty, configured;
    uint32_t words[FUN_SETTINGS_RECORD_BYTES/4];
} fun_settings;

/* Caller owns object, index and flash for their entire lifetime. Serialize all
 * calls, including other objects and raw flash users of this partition. Main
 * context only: callbacks cannot call settings, allocate or block. Each flash
 * call receives budget; the number of calls is bounded by partition geometry.
 * No heap. Keys are nonempty binary strings; values may be empty. No C strings
 * are required. Inputs/outputs must not overlap the store, flash object or index.
 * The index is an implementation detail, not an enumeration API.
 * Requires a writable SETTINGS partition split into two equal erase-aligned
 * banks, read/program alignment <=4. Other partition kinds are refused.
 * Init/mount NEVER formats or erases. EMPTY means no committed bank. */
int fun_settings_init(fun_settings *, fun_flash *, unsigned partition,
                      fun_settings_entry *, uint32_t capacity);
int fun_settings_mount(fun_settings *, uint32_t expected_schema, uint32_t budget);
/* Explicitly destructive, including an existing schema. Not a migration API.
 * Power loss during format may leave no usable store. */
int fun_settings_format(fun_settings *, uint32_t schema, uint32_t budget);
int fun_settings_get(fun_settings *, const void *key, uint32_t key_length,
                     void *value, uint32_t capacity, uint32_t *length, uint32_t budget);
int fun_settings_put(fun_settings *, const void *key, uint32_t key_length,
                     const void *value, uint32_t length, uint32_t budget);
int fun_settings_delete(fun_settings *, const void *key, uint32_t key_length, uint32_t budget);
int fun_settings_compact(fun_settings *, uint32_t budget);
/* One callback per live key. Old/new buffers are distinct; *new_length starts
 * at VALUE_MAX. Keys are retained. Nonzero callback result aborts without
 * publishing the destination bank. No callback can run after bank activation.
 * A failed migration preserves the old schema; remount before retrying. */
typedef int (*fun_settings_convert)(void *, const void *key, uint32_t key_length,
    const void *old_value, uint32_t old_length, void *new_value, uint32_t *new_length);
int fun_settings_migrate(fun_settings *, uint32_t new_schema,
                          fun_settings_convert, void *, uint32_t budget);
/* Errors after I/O starts invalidate the in-memory mount. Sync flash, then
 * remount: an error can have committed the new value before acknowledgement.
 * A successful put/delete/migrate is durable after reset on the flash backend's
 * documented sync contract. No transaction spans multiple put/delete calls.
 * CRC32 detects accidental corruption, not malicious changes or all bit faults.
 * Physical power-loss and flash reliability remain target qualification work. */
#ifdef __cplusplus
}
#endif
#endif

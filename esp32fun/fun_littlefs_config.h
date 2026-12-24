/* SPDX-License-Identifier: MIT */
#ifndef FUN_LITTLEFS_CONFIG_H
#define FUN_LITTLEFS_CONFIG_H
/* One ABI/configuration for wrapper, application and unchanged upstream code.
 * Buffers and serialization belong to the ESP32fun adapter. */
#if defined(LFS_CONFIG) || defined(LFS_THREADSAFE) || defined(LFS_MALLOC) || defined(LFS_FREE) || defined(LFS_READONLY) || defined(LFS_NO_ASSERT)
#error "Use the pinned ESP32fun LittleFS configuration"
#endif
#define LFS_NO_MALLOC 1
#define LFS_NO_DEBUG 1
#define LFS_NO_WARN 1
#define LFS_NO_ERROR 1
/* Preserve internal assertions without a libc assertion/stdio dependency.
 * A violated internal invariant is a programming fault, not a mount error. */
#define LFS_ASSERT(test) do { if(!(test))__builtin_trap(); } while(0)
#endif

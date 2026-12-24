/* SPDX-License-Identifier: MIT
 * ESP32fun configuration for the pinned FatFs R0.15 sources (ff.c, ff.h,
 * diskio.h from ESP-IDF v5.3.1 components/fatfs/src, unmodified). This file
 * is original: it replaces the ESP-IDF ffconf.h, which depends on sdkconfig
 * and FreeRTOS. Option names and meanings are FatFs's.
 *
 * Profile: one volume over a fun_block_device, FAT12/16/32, 8.3 names only
 * (no LFN, so no Unicode tables), code page 437, no exFAT, no RTC (fixed
 * timestamp), no reentrancy (single owning context), no heap.
 */
#define FFCONF_DEF          80286

#define FF_FS_READONLY      0
#define FF_FS_MINIMIZE      0
#define FF_USE_FIND         0
#define FF_USE_MKFS         1
#define FF_USE_FASTSEEK     0
#define FF_USE_EXPAND       0
#define FF_USE_CHMOD        0
#define FF_USE_LABEL        0
#define FF_USE_FORWARD      0
#define FF_USE_STRFUNC      0
#define FF_PRINT_LLI        0
#define FF_PRINT_FLOAT      0
#define FF_STRF_ENCODE      0

#define FF_CODE_PAGE        437
#define FF_USE_LFN          0
#define FF_MAX_LFN          255
#define FF_LFN_UNICODE      0
#define FF_LFN_BUF          255
#define FF_SFN_BUF          12
#define FF_FS_RPATH         0

#ifndef FF_VOLUMES
#define FF_VOLUMES          1
#endif
#define FF_STR_VOLUME_ID    0
#define FF_VOLUME_STRS      "SD"
#define FF_MULTI_PARTITION  0

#define FF_MIN_SS           512
#define FF_MAX_SS           512
#define FF_LBA64            0
#define FF_MIN_GPT          0x10000000
#define FF_USE_TRIM         0

#define FF_FS_TINY          0
#define FF_FS_EXFAT         0
#define FF_FS_NORTC         1
#define FF_NORTC_MON        1
#define FF_NORTC_MDAY       1
#define FF_NORTC_YEAR       2026
#define FF_FS_NOFSINFO      0
#define FF_FS_LOCK          0
#define FF_FS_REENTRANT     0
#define FF_FS_TIMEOUT       1000
/* ESP-IDF's ff.c adds this option; ESP32fun keeps window buffers static. */
#define FF_USE_DYN_BUFFER   0

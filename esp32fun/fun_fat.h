/* SPDX-License-Identifier: MIT
 * Optional FAT filesystem over a fun_block_device, using the pinned FatFs
 * R0.15 sources in third_party/fatfs (see ffconf.h there for the profile:
 * FAT12/16/32, 8.3 names, no exFAT, no RTC, no reentrancy, no heap).
 *
 * Single-file implementation: exactly one C file of the application defines
 * FUN_FAT_IMPLEMENTATION before including this header; that file then also
 * compiles ff.c. Every other file includes it plainly. Use the FatFs API
 * (f_mount, f_open, f_write, f_sync, ...) on volume "0:".
 *
 * Power loss: FatFs gives no atomicity. A file's data and size are on the
 * card after f_sync()/f_close() returned FR_OK, and fun_block_sync() has
 * confirmed the card is idle (f_sync issues CTRL_SYNC). Data written since the
 * last sync can be lost; allocation can leak lost clusters (repair on a PC).
 * The logger example commits records with f_sync at a fixed interval.
 *
 * All calls for a volume come from one owning context. Device errors after
 * mount surface as FR_DISK_ERR or FR_NOT_READY; reinitialize the card
 * (fun_sd_init), then f_mount again.
 */
#ifndef FUN_FAT_H
#define FUN_FAT_H
#include "fun_block.h"
#include "third_party/fatfs/ff.h"
#include "third_party/fatfs/diskio.h"

/* Attach a block device as FatFs physical drive `volume` (0..FF_VOLUMES-1).
 * The device object must stay valid while mounted. Null detaches. */
int fun_fat_attach(unsigned volume, const fun_block_device *device);
/* Last fun_block_* error seen by the glue for `volume` (0 if none). */
int fun_fat_last_error(unsigned volume);

#ifdef FUN_FAT_IMPLEMENTATION
/* Upstream code is compiled unchanged; silence only what it trips under
 * ESP32fun's -Wall -Wextra -Werror (signed-char hosts). */
#include <string.h>
/* ESP32fun images link no C library: memcpy/memset/memcmp come from the ROM,
 * strchr (used for name validation only) from here. */
static char *fun_fat_strchr_(const char *s, int c)
{
    for (;; ++s) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return 0;
    }
}
#define strchr fun_fat_strchr_
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverflow"
#include "third_party/fatfs/ff.c"
#pragma GCC diagnostic pop
#undef strchr

static const fun_block_device *fun_fat_devices_[FF_VOLUMES];
static int fun_fat_errors_[FF_VOLUMES];

int fun_fat_attach(unsigned volume, const fun_block_device *device)
{
    if (volume >= FF_VOLUMES) return FUN_BLOCK_INVALID;
    fun_fat_devices_[volume] = device;
    fun_fat_errors_[volume] = 0;
    return FUN_BLOCK_OK;
}

int fun_fat_last_error(unsigned volume)
{
    return volume < FF_VOLUMES ? fun_fat_errors_[volume] : FUN_BLOCK_INVALID;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv >= FF_VOLUMES || !fun_fat_devices_[pdrv]) return STA_NOINIT | STA_NODISK;
    if (!fun_fat_devices_[pdrv]->block_count || !fun_fat_devices_[pdrv]->read) return STA_NOINIT;
    return fun_fat_devices_[pdrv]->write ? 0 : STA_PROTECT;
}

/* The block device is initialized by its driver (fun_sd_init) before mount. */
DSTATUS disk_initialize(BYTE pdrv) { return disk_status(pdrv); }

static DRESULT fun_fat_result_(BYTE pdrv, int error)
{
    if (!error) return RES_OK;
    fun_fat_errors_[pdrv] = error;
    if (error == FUN_BLOCK_INVALID) return RES_PARERR;
    if (error == FUN_BLOCK_READONLY) return RES_WRPRT;
    if (error == FUN_BLOCK_STATE || error == FUN_BLOCK_NO_MEDIA) return RES_NOTRDY;
    return RES_ERROR;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv >= FF_VOLUMES || !fun_fat_devices_[pdrv]) return RES_NOTRDY;
    return fun_fat_result_(pdrv, fun_block_read(fun_fat_devices_[pdrv], (uint32_t)sector, buff, count));
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv >= FF_VOLUMES || !fun_fat_devices_[pdrv]) return RES_NOTRDY;
    return fun_fat_result_(pdrv, fun_block_write(fun_fat_devices_[pdrv], (uint32_t)sector, buff, count));
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv >= FF_VOLUMES || !fun_fat_devices_[pdrv]) return RES_NOTRDY;
    const fun_block_device *d = fun_fat_devices_[pdrv];
    switch (cmd) {
    case CTRL_SYNC: return fun_fat_result_(pdrv, fun_block_sync(d));
    case GET_SECTOR_COUNT: *(LBA_t *)buff = d->block_count; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD *)buff = FUN_BLOCK_SIZE; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD *)buff = 1; return RES_OK; /* erase block unknown */
    default: return RES_PARERR;
    }
}
#endif
#endif

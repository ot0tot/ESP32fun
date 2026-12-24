/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_SRAM_H
#define FUN_BOOT_SRAM_H
#include "../fun_flash.h"
/* Private selector writer: only authenticated, policy-validated application
 * SRAM destinations. Serialized main context, one active CPU, IRQs masked on
 * P4, no DMA or competing cache controller. Not a general memory-write API.
 * Chunks are aligned words, 4..256 bytes. Partial output is never executable.
 * Budget bounds words, MMIO accesses and polls; it is not elapsed time.
 * A cache timeout retains its register snapshot/ownership until sync succeeds.
 * Retry the whole authenticated load after recovery, never a partial chunk. */
int fun_boot_sram_write(void *,uint32_t,const void *,uint32_t,uint32_t *);
int fun_boot_sram_sync(uint32_t *);
#endif

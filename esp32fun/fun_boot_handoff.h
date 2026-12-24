/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_HANDOFF_H
#define FUN_BOOT_HANDOFF_H
#include "fun_boot_manager.h"
#ifdef __cplusplus
extern "C" {
#endif
#define FUN_BOOT_HANDOFF_BYTES 160u
typedef struct {uint32_t words[FUN_BOOT_HANDOFF_BYTES/4];} fun_boot_handoff;
/* A single-CPU SRAM mailbox, not authenticated/persistent flash metadata. Place
 * it in the loader's protected BSS so reset invalidates it; never in application
 * payload/BSS/stack. The application uses a checked compiled address from its
 * selector ELF (symbol fun_boot_mailbox) and snapshots it before confirmation.
 * No IRQ/DMA/other CPU may mutate the record. Signature+metadata validation is
 * still mandatory; a CRC alone does not prove health, authority or execution. */
void fun_boot_handoff_invalidate(volatile fun_boot_handoff *);
int fun_boot_handoff_publish(volatile fun_boot_handoff *,const fun_boot_choice *,const uint8_t memory_id[16]);
int fun_boot_handoff_read(const volatile fun_boot_handoff *,fun_boot_choice *,const uint8_t memory_id[16]);
#ifdef __cplusplus
}
#endif
#endif

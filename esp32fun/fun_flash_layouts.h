/* SPDX-License-Identifier: MIT */
#ifndef FUN_FLASH_LAYOUTS_H
#define FUN_FLASH_LAYOUTS_H
#include "fun_flash.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    uint32_t version, capacity, count, protected_prefix;
    fun_flash_partition partitions[7];
} fun_flash_layout;
/* Explicit reference selection. No installation or automatic free-space claim.
 * Generated facts mirror targets/flash-layouts.json and are checked by tests. */
const fun_flash_layout *fun_flash_reference_layout(uint32_t capacity);
#ifdef __cplusplus
}
#endif
#endif

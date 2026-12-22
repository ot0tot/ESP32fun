/* SPDX-License-Identifier: MIT */
#ifndef FUN_FLASH_NATIVE_H
#define FUN_FLASH_NATIVE_H
#include "fun_flash.h"
#ifdef __cplusplus
extern "C" {
#endif
/* SRAM-only, single-active-core SPI1 transport. ESP32/S2/C2/C3/S3 caches must be disabled;
 * C5/C6/H2 isolate/restore external cache buses with cache automation inactive.
 * P4 freezes external L2 cache with bounded acknowledgment, leaving L1 SRAM
 * access intact. Other application CPUs must be inactive.
 * Does not write flash status/configuration or encryption settings. Refuses
 * secure/encrypted targets and unsupported geometry/modes. Applications reserve
 * this controller against legacy ROM clients/radios/DMA for the entire lifetime.
 * Register ownership is held until close succeeds, including after a timeout. */
typedef struct {
    uint32_t opened, busy, identified, capacity, page_size;
    uint32_t protected_offset, protected_size;
    uint32_t saved[10], saved_data[16];
    uint32_t commands, polls;
#if defined(ESP32FUN_ESP32C5) || defined(ESP32FUN_ESP32C6) || defined(ESP32FUN_ESP32H2) || defined(ESP32FUN_ESP32P4)
    uint32_t saved_cache_bus;
#endif
#if defined(ESP32FUN_ESP32P4)
    uint32_t saved_cache_freeze;
#endif
#if FUN_USE_BOOT_MANAGER
    uint32_t exclusion_count;
    fun_flash_exclusion exclusions[2];
#endif
} fun_flash_native;

/* Zero-initialize context. The physical exclusion must include the complete
 * running image/loader; the reference layout's immutable prefix is preferable.
 * This creates hooks; fun_flash_init() performs bounded identity/SFDP discovery.
 * P4 open uses a fixed bounded cache-freeze poll count before any SPI command;
 * a failed acquisition restores cache controls without claiming the SPI owner.
 * Cached flash views and unrelated DMA/radio/ROM clients are outside this
 * SRAM-only lifetime contract. */
int fun_flash_native_open(fun_flash_native *, uint32_t protected_offset,
                          uint32_t protected_size, fun_flash_backend *);
/* Call fun_flash_deinit first. Failed close keeps ownership and saved state for
 * another bounded recovery attempt. Never reset/reuse the context while open. */
int fun_flash_native_close(fun_flash_native *, uint32_t budget);
#if FUN_USE_BOOT_MANAGER
/* Additional physical write exclusions for the privileged boot/update path.
 * The original open-time exclusion is immutable. Set 0..2 disjoint sector
 * ranges after identify; validate the entire replacement before changing it.
 * This makes no flash commands, never weakens the original exclusion and cannot
 * be used while another operation owns the controller. Signature matches the
 * update engine's protection callback; context must be this native object. */
int fun_flash_native_protect(void *context,const fun_flash_exclusion *,uint32_t count);
#endif
#ifdef __cplusplus
}
#endif
#endif

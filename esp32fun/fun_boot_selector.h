/* SPDX-License-Identifier: MIT */
#ifndef FUN_BOOT_SELECTOR_H
#define FUN_BOOT_SELECTOR_H
#include "fun_boot_update.h"
#include "fun_boot_handoff.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const fun_boot_key *keys;
    uint32_t key_count,reference_capacity,input_hz,trial_timeout_us,autoboot_us;
    uint64_t minimum_version,maximum_version;
} fun_boot_selector_config;
/* Serial boot selector: source-only native backend, one CPU, no radios
 * or interrupts, explicit pins/clock/key policy. It requires the application's
 * watchdog_boot policy to cover startup at 60 seconds with require_inherited=0.
 * Commands are bounded ASCII lines; only signed finish stages a candidate.
 * Per-command watchdog ownership is explicit. The trial starts immediately
 * before entry and is strictly adopted by a separately linked application.
 * This interface assumes a trusted serial connection. Commands are unauthenticated.
 * All state/mailbox/stack live in protected loader memory. */
void fun_boot_selector_run(const fun_boot_selector_config *) __attribute__((noreturn));
/* Applications bind this ELF symbol's checked address at build time. Source
 * tools must verify that its full 160 bytes lie in the loader data reservation. */
extern volatile fun_boot_handoff fun_boot_mailbox;
/* Retained diagnostic epoch/complement. Tracks the current boot session,
 * not authentication and not proof of physical power removal. */
extern volatile uint32_t fun_boot_epoch[2];
#ifdef __cplusplus
}
#endif
#endif

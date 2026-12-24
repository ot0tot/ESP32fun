/* SPDX-License-Identifier: MIT */
#ifndef FUN_WATCHDOG_BOOT_H
#define FUN_WATCHDOG_BOOT_H
#include "fun_watchdog_native.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Opt-in startup guard. Define this constant in the application: there is no
 * implicit clock, period or group choice. The input clock has the same contract
 * as fun_watchdog_native_prepare. Startup reserves the entire group, with IRQs
 * masked on one active CPU. The guard covers console setup, constructors and
 * main until explicit confirmation. A fresh direct-ROM guard starts AFTER BSS
 * initialization; an inherited guard also covers the earlier assembly/BSS.
 * require_inherited rejects standalone ROM entry (manual recovery may be needed).
 * This does not select/verify an image or implement A/B rollback metadata. */
typedef struct {
    unsigned group;
    uint32_t input_hz,timeout_us,poll_budget;
    unsigned require_inherited;
} fun_watchdog_boot_config;
extern const fun_watchdog_boot_config fun_watchdog_boot_policy;
typedef struct { unsigned active,inherited;uint32_t timeout_us;int error; } fun_watchdog_boot_status;
fun_watchdog_boot_status fun_watchdog_boot_get_status(void);
/* Call only after the application's health checks AND, for a trial image,
 * durable boot confirmation. Stops the guard; no implicit heartbeat exists.
 * Call before enabling interrupts; other cores must still be parked. */
int fun_watchdog_boot_confirm(void);
/* Optional application hook, called under the guard before GPIO/console setup.
 * Default is empty. No console, heap, interrupts or unbounded initialization. */
void fun_watchdog_boot_before_console(void);
/* Startup internals. Invalid policy or incompatible inheritance calls ROM reset
 * without feeding/disabling an incoming watchdog. No console on failure. */
void fun_watchdog_boot_capture(void);
int fun_watchdog_boot_preserve(unsigned group);
void fun_watchdog_boot_enter(void);
#ifdef __cplusplus
}
#endif
#endif

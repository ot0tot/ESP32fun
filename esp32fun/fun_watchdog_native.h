/* SPDX-License-Identifier: MIT */
#ifndef FUN_WATCHDOG_NATIVE_H
#define FUN_WATCHDOG_NATIVE_H
#include "fun_watchdog.h"
#ifdef __cplusplus
extern "C" {
#endif

/* One active application CPU, main/task context only. Caller reserves the
 * selected group's timers/watchdog and RCC configuration until disarm succeeds.
 * Other CPUs, ROM clients, DMA and ETM must not alter those resources. No group
 * reset is issued; an asserted reset, active timer, watchdog or pending/enabled
 * interrupt is rejected. Group 1 normally leaves TIMG0 available for fun_time;
 * C2 only has group 0. Initialization itself does not touch hardware.
 *
 * Source frequency is caller-declared and must remain stable: APB on ESP32/S2/S3,
 * XTAL on the other targets. Integer MHz from 20 to 80 MHz is accepted. No PLL,
 * CPU or APB frequency is changed or inferred from CPU frequency. P4 requires
 * its pinned HAL's default XTAL/enabled clock state; reserved selectors are not
 * changed. Timing is nominal until checked against an independent reference. */
typedef struct {
    uint32_t configured, group, input_hz, poll_budget;
    int (*isr_query)(void *context);
    void *query_context;
    uint32_t owned, busy, bus_saved, snapshot, programmed, armed;
    uint32_t saved_bus, saved_clock, saved_key;
    uint32_t saved[6], expected[6];
    uint64_t reads, writes;
} fun_watchdog_native;

/* Zero-initialize context. A truthful, pure ISR query is mandatory, including
 * on targets whose interrupt port is not yet implemented. A constant false
 * query is only valid for a main-only application with interrupts never enabled.
 * poll_budget bounds MMIO reads per hook (64..65536); writes are statically
 * bounded. Native timeouts are at least 1000 us, with a nominal 1 MHz tick.
 * Native arm claims ownership, snapshots registers and starts a system-reset
 * stage. Failed arm/feed may leave hardware active and ownership held. Explicit
 * supervisor stop restores prior inactive configuration/clocks/key and releases
 * ownership; failed stop keeps the snapshot for a bounded retry. Never reset or
 * reuse this context until stop succeeds. Restart reacquires a fresh snapshot. */
int fun_watchdog_native_prepare(fun_watchdog_native *n, unsigned group,
    uint32_t input_hz, uint32_t poll_budget, int (*isr_query)(void *),
    void *query_context, fun_watchdog_backend *backend);
/* Explicit loader/application handoff. The caller must own the selected group
 * exclusively and pass the exact original timeout. Adopt validates an already
 * running, locked, native-compatible system-reset watchdog using reads only:
 * it never feeds, restarts, unlocks or changes clocks. The elapsed deadline is
 * preserved; timeout_us is the original period, NOT remaining time. Failure
 * leaves hardware and ownership unchanged. On success, backend.disarm disables
 * the inherited watchdog and preserves its other configuration/clocks/key as
 * the inactive baseline. This is not authentication of a boot selector. */
int fun_watchdog_native_adopt(fun_watchdog_native *n, uint32_t timeout_us);
#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: MIT */
#ifndef FUN_TIME_H
#define FUN_TIME_H
#include "fun_interrupts.h"
#if !FUN_USE_TIME
#error "Enable the time feature when using fun_time.h"
#endif
#ifndef FUN_TIME_XTAL_DEFAULT_HZ
#if defined(ESP32FUN_ESP32) && defined(FUN_ESP32_XTAL_MHZ)
#define FUN_TIME_XTAL_DEFAULT_HZ (FUN_ESP32_XTAL_MHZ*1000000u)
#elif defined(FUN_TIME_XTAL_HZ_PRIMARY)
#define FUN_TIME_XTAL_DEFAULT_HZ FUN_TIME_XTAL_HZ_PRIMARY
#else
#define FUN_TIME_XTAL_DEFAULT_HZ 40000000u
#endif
#endif
#ifndef FUN_DEMO_XTAL_HZ
#define FUN_DEMO_XTAL_HZ FUN_TIME_XTAL_DEFAULT_HZ
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define FUN_TIME_ALARMS 8u
#define FUN_TIME_TICK_US 1000u
typedef void (*fun_alarm_callback)(void *context, uint64_t occurrences);
typedef struct {
    uint64_t interrupts, ticks, missed_ticks, guard_interrupts, maximum_lateness_us;
    uint32_t input_hz;
    int error;
} fun_time_statistics;
typedef struct {
    uint64_t expirations, callbacks, coalesced, cancelled;
    unsigned armed, pending;
} fun_alarm_statistics;
/* Main context, globally masked, after fun_irq_init(). Owns TIMG0/T0 and one
 * CPU line until deinit. Existing timer/watchdog/IRQ activity returns BUSY,
 * including T1 and LACT activity on ESP32/S2. No other group client may share clocks.
 * xtal_hz must describe the board crystal, divisible by 1 MHz. Time starts at
 * zero; no CPU clock assumption. Timer interrupt service must not be absent
 * for half the native hardware wrap interval (54 bits, or 64 on ESP32/S2). No
 * implicit sleep-time continuity claim. Use the explicit suspend/compensate
 * pair below for a stopped clock. Software uint64_t overflow returns an error.
 * C2 accepts 26/40 MHz; C6 accepts 40 MHz; H2 accepts 32 MHz. The supplied
 * value must match the physical crystal, not the CPU/PLL clock. S2 uses its
 * 40 MHz crystal; its level-interrupt bit differs from the newer timers.
 * Classic ESP32 accepts a declared 24/26/40 MHz crystal and derives APB from
 * live XTAL/PLL fields. It refuses unsupported, fractional-MHz or <2 MHz inputs.
 * It never substitutes rounded ROM frequency bookkeeping. Keep core 1 parked
 * and all clock configuration unchanged while owned. A detected change latches
 * STATE, disables timer alarms and preserves the caller's time output; cleanup
 * and a fresh init are required. input_hz records the selected timer input.
 * C6/H2 require
 * exclusive/quiescent ETM clients: timer ETM is isolated while owned, then
 * restored. Functional clock, bus enable and reset fields are distinct. */
int fun_time_init(uint32_t xtal_hz, unsigned cpu_line, unsigned priority);
/* Pending occurrences are cancelled/accounted before releasing ownership;
 * statistics remain readable until the next init. */
int fun_time_deinit(void);
/* One-microsecond counter resolution. ISR/main-safe, bounded latch wait;
 * preserves output on error. Handles native counter wrap and 64-bit overflow. */
int fun_time_now(uint64_t *microseconds);
/* Narrow sleep integration: initialized main context with global IRQs already
 * masked, outside poll callbacks. prepare stops and samples TIMG0/T0 and its
 * comparator; compensate adds elapsed RTC microseconds, rebases the native
 * sample, coalesces due alarms and restarts the tick. Zero compensates a failed
 * entry. Keep IRQs masked between these calls. now/poll/alarm changes return
 * BUSY while suspended. No callbacks run here, and planned sleep does not add
 * missed service ticks. Overflow latches an error, requiring deinit/reinit. */
int fun_time_sleep_prepare(void);
int fun_time_sleep_compensate(uint64_t slept_us);
/* Main context. Deadlines are absolute microseconds since init. Period zero
 * means one shot; nonzero periods must be >= 1000 us. The 1 kHz service tick
 * makes alarms due at the first tick at/after their deadline. IRQ masking and
 * slow main dispatch add lateness. Expirations coalesce in one bounded slot;
 * callback receives their count. No callbacks execute in interrupt context. */
int fun_time_alarm_set(unsigned slot, uint64_t deadline, uint64_t period,
                       fun_alarm_callback callback, void *context);
int fun_time_alarm_cancel(unsigned slot);
/* Fair bounded main-context dispatch. Cancellation clears unclaimed pending
 * work; callbacks may cancel/rearm alarms. Recursive poll/deinit returns BUSY.
 * APIs are single-core; there is no implicit multicore synchronization. */
int fun_time_poll(unsigned budget, unsigned *called);
int fun_time_statistics_get(fun_time_statistics *statistics);
int fun_time_alarm_statistics_get(unsigned slot, fun_alarm_statistics *statistics);
#ifdef __cplusplus
}
#endif
#endif

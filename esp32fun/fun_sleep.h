/*
 * SPDX-FileCopyrightText: 2015-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* ROM function interface esp32c3.rom.ld for esp32c3
 *
 *
 * Generated from ./interface-esp32c3.yml md5sum 93b28a9e1fe42d212018eb4336849208
 *
 * Compatible with ROM where ECO version equal or greater to 0.
 *
 * THIS FILE WAS AUTOMATICALLY GENERATED. DO NOT EDIT.
 */
/* The generated ROM-binding preamble above is preserved attribution to the
 * referenced ROM map, not a claim that this header was generated. */
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* C3 light-sleep sequencing adapts ESP-IDF v5.3.1 rtc_sleep.c; register
 * facts follow its rtc_cntl_reg.h. Changes: retained conservative domains,
 * bounded waits, resource/hooks rollback and explicit fun_time compensation.
 * ESP32fun portable contracts are MIT. See docs/upstream-files.json. */
/* SPDX-License-Identifier: MIT
 * Sleep and wakeup, header-only.
 *
 * Contract
 * - fun_sleep_deep() starts a new boot on success and never returns. On
 *   failure it returns an error with every completed suspend hook resumed
 *   in reverse order and the wake configuration it wrote removed.
 * - Sleep is refused with FUN_RUNTIME_BUSY while any listed fun_resource has
 *   an owner, so an active DMA transfer, flash write or update that claims its
 *   resource blocks sleep instead of being cut off. No hook runs in that case.
 * - Suspend hooks run in list order. A hook returning nonzero stops entry;
 *   the hooks that already succeeded are resumed in reverse and that code is
 *   returned. Resume runs only on a failed entry; after deep sleep the
 *   application restarts and reinitializes its peripherals.
 * - GPIO wake is level triggered. If a requested level is already present at
 *   entry, FUN_SLEEP_WAKE_PENDING is returned without sleeping, unless
 *   FUN_SLEEP_ALLOW_PENDING asks to enter anyway (the chip then wakes at once).
 * - Deep sleep keeps a small checked record in RTC fast memory: the cycle
 *   count, the requested and measured sleep time, and FUN_SLEEP_USER_BYTES of
 *   caller data. fun_sleep_wake_get() reports it after a deep-sleep reset and
 *   discards it after any other reset. Nothing else in SRAM survives.
 * - Measured sleep time comes from the RTC slow timer, calibrated against the
 *   crystal immediately before entry. It is an estimate with the RC slow
 *   clock's drift, not an independent reference.
 * - C3 light sleep requires the time feature and an initialized fun_time.
 *   It retains SRAM/peripherals and compensates the stopped timer from the
 *   calibrated RTC. All hooks resume on return. Other targets refuse it.
 * - Pads named in hold_mask keep their output level through deep sleep. The
 *   hold is released by fun_sleep_wake_get() on the next boot.
 * - With the native USB console in use, entry detaches USB (D+ pull-up
 *   released) so the host sees the board leave; it enumerates again at wake.
 *
 * Targets: ESP32-C3 deep sleep with RTC timer and GPIO0-GPIO5 level wake.
 * Every other target returns FUN_SLEEP_UNSUPPORTED from the entry calls.
 * Register access goes through FUN_SLEEP_READ/FUN_SLEEP_WRITE so the host
 * model can drive the same code.
 */
#ifndef FUN_SLEEP_H
#define FUN_SLEEP_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "fun_runtime.h"
#ifndef FUN_SLEEP_HOST_MODEL
#include "esp32fun.h"
#include "fun_async.h"
#if FUN_USE_TIME
#include "fun_time.h"
#elif defined(ESP32FUN_ESP32C3) && FUN_USE_INTERRUPTS
#include "fun_interrupts.h"
#endif
#define FUN_SLEEP_RESOURCE_OWNED(r) ((r)->owner != 0)
#else
#define FUN_SLEEP_RESOURCE_OWNED(r) fun_sleep_model_owned(r)
#endif
#ifdef __cplusplus
extern "C" {
#endif

enum {
    FUN_SLEEP_UNSUPPORTED = -40,  /* mode or wake source not available here */
    FUN_SLEEP_WAKE_PENDING = -41, /* a requested GPIO level is already present */
    FUN_SLEEP_REJECTED = -42      /* the chip refused or did not enter sleep */
};
enum {
    FUN_SLEEP_CAUSE_RESET = 0,    /* not a deep-sleep wake: no record */
    FUN_SLEEP_CAUSE_TIMER = 1,
    FUN_SLEEP_CAUSE_GPIO = 2,
    FUN_SLEEP_CAUSE_OTHER = 3     /* deep-sleep reset with another wake cause */
};
#define FUN_SLEEP_ALLOW_PENDING 1u
#define FUN_SLEEP_USER_BYTES 64u
/* Longest timer request: the C3 RTC timer has 48 bits, but one hour bounds
 * the drift of an uncalibrated-during-sleep RC clock to something useful. */
#define FUN_SLEEP_TIMER_MAX_US 3600000000ull
#define FUN_SLEEP_TIMER_MIN_US 1000ull

typedef struct {
    uint64_t timer_us;   /* 0: no timer wake; else FUN_SLEEP_TIMER_MIN_US..MAX */
    uint32_t gpio_mask;  /* pins that wake the chip */
    uint32_t gpio_high;  /* subset of gpio_mask that wakes on high; others on low */
    uint32_t hold_mask;  /* output pads held through deep sleep; not wake pins */
    unsigned flags;      /* FUN_SLEEP_ALLOW_PENDING */
} fun_sleep_request;

typedef struct {
    int (*suspend)(void *context);  /* 0 to continue; nonzero refuses sleep */
    void (*resume)(void *context);  /* undo suspend after a failed entry */
    void *context;
} fun_sleep_hook;

typedef struct {
    unsigned cause;         /* FUN_SLEEP_CAUSE_* */
    uint32_t gpio_status;   /* pins that reported the wake (bit n = GPIO n) */
    uint32_t cycles;        /* consecutive deep sleeps ending in this boot */
    uint64_t requested_us;  /* timer request of the last sleep, 0 if none */
    uint64_t slept_us;      /* RTC-timer estimate of the last sleep */
    int record_valid;       /* the retained record passed its check */
    uint8_t user[FUN_SLEEP_USER_BYTES];
} fun_sleep_wake_info;

/* ---- Portable part ---------------------------------------------------- */

typedef struct {
    uint32_t magic, cycles, hold_mask, period_q19;
    uint32_t requested_lo, requested_hi, entry_lo, entry_hi;
    uint8_t user[FUN_SLEEP_USER_BYTES];
    uint32_t check;
} fun_sleep_record;
#define FUN_SLEEP_RECORD_MAGIC 0x534c5031u /* "SLP1" */

static inline uint32_t fun_sleep_crc32(const void *data, size_t size)
{
    const uint8_t *p = (const uint8_t *)data; uint32_t crc = 0xffffffffu;
    while (size--) {
        crc ^= *p++;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
static inline void fun_sleep_record_seal(fun_sleep_record *r)
{ r->check = fun_sleep_crc32(r, offsetof(fun_sleep_record, check)); }
static inline int fun_sleep_record_ok(const fun_sleep_record *r)
{ return r->magic == FUN_SLEEP_RECORD_MAGIC && r->check == fun_sleep_crc32(r, offsetof(fun_sleep_record, check)); }

/* valid_gpio: pins this target can wake from; valid_hold: pins it can hold. */
static inline int fun_sleep_validate(const fun_sleep_request *r, uint32_t valid_gpio, uint32_t valid_hold)
{
    if (!r || (r->flags & ~FUN_SLEEP_ALLOW_PENDING)) return FUN_RUNTIME_INVALID;
    if (!r->timer_us && !r->gpio_mask) return FUN_RUNTIME_INVALID; /* would never wake */
    if (r->timer_us && (r->timer_us < FUN_SLEEP_TIMER_MIN_US || r->timer_us > FUN_SLEEP_TIMER_MAX_US))
        return FUN_RUNTIME_OVERFLOW;
    if (r->gpio_high & ~r->gpio_mask) return FUN_RUNTIME_INVALID;
    if (r->gpio_mask & ~valid_gpio) return FUN_SLEEP_UNSUPPORTED;
    if (r->hold_mask & ~valid_hold) return FUN_SLEEP_UNSUPPORTED;
    if (r->hold_mask & r->gpio_mask) return FUN_RUNTIME_INVALID;
    return FUN_RUNTIME_OK;
}
/* Wake pins whose level is already the requested one. */
static inline uint32_t fun_sleep_pending(const fun_sleep_request *r, uint32_t levels)
{ return r->gpio_mask & ~(levels ^ r->gpio_high); }

/* Refuses with BUSY before any hook runs if a resource is owned. Otherwise runs
 * hooks in order; *completed counts the hooks that succeeded. */
static inline int fun_sleep_suspend(fun_resource *const *resources, unsigned resource_count,
                                    const fun_sleep_hook *hooks, unsigned hook_count, unsigned *completed)
{
    *completed = 0;
    if ((resource_count && !resources) || (hook_count && !hooks)) return FUN_RUNTIME_INVALID;
    for (unsigned i = 0; i < resource_count; ++i) {
        if (!resources[i]) return FUN_RUNTIME_INVALID;
        if (FUN_SLEEP_RESOURCE_OWNED(resources[i])) return FUN_RUNTIME_BUSY;
    }
    for (unsigned i = 0; i < hook_count; ++i) if (!hooks[i].suspend || !hooks[i].resume) return FUN_RUNTIME_INVALID;
    for (unsigned i = 0; i < hook_count; ++i) {
        int result = hooks[i].suspend(hooks[i].context);
        if (result) return result > 0 ? FUN_RUNTIME_BUSY : result;
        ++*completed;
    }
    return FUN_RUNTIME_OK;
}
static inline void fun_sleep_resume(const fun_sleep_hook *hooks, unsigned completed)
{ while (completed) { --completed; hooks[completed].resume(hooks[completed].context); } }

/* RTC slow-clock period as microseconds in Q13.19, as IDF's rtc_clk_cal(). */
static inline int fun_sleep_period_from_cal(uint32_t xtal_cycles, uint32_t slow_cycles, uint32_t xtal_mhz,
                                            uint32_t *period_q19)
{
    if (!slow_cycles || !xtal_mhz || !xtal_cycles) return FUN_RUNTIME_TIMEOUT;
    uint64_t period = ((uint64_t)xtal_cycles << 19) / ((uint64_t)slow_cycles * xtal_mhz);
    /* Accept 50-500 kHz: anything else is a failed or wrong calibration. */
    if (period < (2ull << 19) || period > (20ull << 19)) return FUN_RUNTIME_STATE;
    *period_q19 = (uint32_t)period;
    return FUN_RUNTIME_OK;
}
static inline uint64_t fun_sleep_us_to_ticks(uint64_t us, uint32_t period_q19)
{ return (us << 19) / period_q19; } /* us <= 2^32 by validation: no overflow */
static inline uint64_t fun_sleep_ticks_to_us(uint64_t ticks, uint32_t period_q19)
{   /* Split so a 48-bit count times a 24-bit period never overflows 64 bits. */
    return (ticks >> 19) * period_q19 + (((ticks & 0x7ffffu) * period_q19) >> 19);
}

/* ---- ESP32-C3 backend ------------------------------------------------- */
#if defined(ESP32FUN_ESP32C3) || defined(FUN_SLEEP_HOST_MODEL)
#ifndef FUN_SLEEP_READ
#define FUN_SLEEP_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SLEEP_WRITE(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (v))
#endif
#ifndef FUN_SLEEP_RTC_RECORD
/* RTC fast memory (8 KiB at 0x50000000); the linker places nothing here. */
#define FUN_SLEEP_RTC_RECORD ((fun_sleep_record *)(uintptr_t)0x50001f00u)
#endif
#ifndef FUN_SLEEP_SPIN
#define FUN_SLEEP_SPIN() __asm__ volatile ("nop")
#endif
#ifndef FUN_SLEEP_BARRIER
#if defined(FUN_SLEEP_HOST_MODEL)
#define FUN_SLEEP_BARRIER() ((void)0)
#else
#define FUN_SLEEP_BARRIER() __asm__ volatile ("fence iorw,iorw" ::: "memory")
#endif
#endif
#define FUN_SLEEP_C3_RTC 0x60008000u
#define FUN_SLEEP_C3_OPTIONS0 FUN_SLEEP_C3_RTC
#define FUN_SLEEP_C3_SLP_TIMER0 (FUN_SLEEP_C3_RTC + 0x04u)
#define FUN_SLEEP_C3_SLP_TIMER1 (FUN_SLEEP_C3_RTC + 0x08u)
#define FUN_SLEEP_C3_TIME_UPDATE (FUN_SLEEP_C3_RTC + 0x0cu)
#define FUN_SLEEP_C3_TIME_LOW (FUN_SLEEP_C3_RTC + 0x10u)
#define FUN_SLEEP_C3_TIME_HIGH (FUN_SLEEP_C3_RTC + 0x14u)
#define FUN_SLEEP_C3_STATE0 (FUN_SLEEP_C3_RTC + 0x18u)
#define FUN_SLEEP_C3_RESET_STATE (FUN_SLEEP_C3_RTC + 0x38u)
#define FUN_SLEEP_C3_WAKEUP_STATE (FUN_SLEEP_C3_RTC + 0x3cu)
#define FUN_SLEEP_C3_INT_RAW (FUN_SLEEP_C3_RTC + 0x44u)
#define FUN_SLEEP_C3_INT_CLR (FUN_SLEEP_C3_RTC + 0x4cu)
#define FUN_SLEEP_C3_EXT_WAKEUP_CONF (FUN_SLEEP_C3_RTC + 0x64u)
#define FUN_SLEEP_C3_SLP_REJECT_CONF (FUN_SLEEP_C3_RTC + 0x68u)
#define FUN_SLEEP_C3_CLK_CONF (FUN_SLEEP_C3_RTC + 0x70u)
#define FUN_SLEEP_C3_SDIO_CONF (FUN_SLEEP_C3_RTC + 0x78u)
#define FUN_SLEEP_C3_BIAS_CONF (FUN_SLEEP_C3_RTC + 0x7cu)
#define FUN_SLEEP_C3_REGULATOR (FUN_SLEEP_C3_RTC + 0x80u)
#define FUN_SLEEP_C3_DIG_PWC (FUN_SLEEP_C3_RTC + 0x88u)
#define FUN_SLEEP_C3_DIG_ISO (FUN_SLEEP_C3_RTC + 0x8cu)
#define FUN_SLEEP_C3_RTC_WDT_CONFIG (FUN_SLEEP_C3_RTC + 0x90u)
#define FUN_SLEEP_C3_STORE6 (FUN_SLEEP_C3_RTC + 0xc0u) /* ROM wake-stub entry */
#define FUN_SLEEP_C3_PAD_HOLD (FUN_SLEEP_C3_RTC + 0xd0u)     /* GPIO0-5 */
#define FUN_SLEEP_C3_DIG_PAD_HOLD (FUN_SLEEP_C3_RTC + 0xd4u) /* GPIO6-21 */
#define FUN_SLEEP_C3_WAKEUP_CAUSE (FUN_SLEEP_C3_RTC + 0xf8u)
#define FUN_SLEEP_C3_GPIO_WAKEUP (FUN_SLEEP_C3_RTC + 0x110u)
#define FUN_SLEEP_C3_GPIO_IN 0x6000403cu
#define FUN_SLEEP_C3_USB_CONF0 0x60043018u /* USB_SERIAL_JTAG_CONF0 */
#define FUN_SLEEP_C3_UART_STATUS 0x6000001cu
#define FUN_SLEEP_C3_UART_FSM 0x6000006cu
#define FUN_SLEEP_C3_TIMG0_CAL (0x6001f000u + 0x68u)
#define FUN_SLEEP_C3_TIMG0_CAL1 (0x6001f000u + 0x6cu)
#define FUN_SLEEP_C3_TIMG0_CAL2 (0x6001f000u + 0x80u)
#define FUN_SLEEP_C3_WAKE_GPIO 0x3fu      /* GPIO0-GPIO5 */
#define FUN_SLEEP_C3_HOLD_GPIO 0x3fffffu  /* GPIO0-GPIO21 */
#define FUN_SLEEP_C3_TRIG_GPIO (1u << 2)
#define FUN_SLEEP_C3_TRIG_TIMER (1u << 3)
#define FUN_SLEEP_C3_RESET_DEEP_SLEEP 5u
#define FUN_SLEEP_C3_CAL_CYCLES 1024u
#define FUN_SLEEP_C3_DBIAS_1V10 23u
#include "fun_sleep_c3_transport.h"

#if defined(FUN_SLEEP_HOST_MODEL)
#ifndef FUN_SLEEP_SAVE
#define FUN_SLEEP_SAVE() (0u)
#define FUN_SLEEP_RESTORE(t) ((void)(t))
#endif
#ifndef FUN_SLEEP_IN_ISR
#define FUN_SLEEP_IN_ISR() (0)
#endif
#elif FUN_USE_INTERRUPTS
#ifndef FUN_SLEEP_SAVE
#define FUN_SLEEP_SAVE() fun_irq_save()
#define FUN_SLEEP_RESTORE(t) fun_irq_restore(t)
#endif
#ifndef FUN_SLEEP_IN_ISR
#define FUN_SLEEP_IN_ISR() fun_irq_in_handler()
#endif
#else
static inline uintptr_t fun_sleep_irq_save_(void)
{
    uintptr_t state;
    __asm__ volatile("csrrci %0, mstatus, 8\n fence iorw, iorw" : "=r"(state) :: "memory");
    return state & 8u;
}
static inline void fun_sleep_irq_restore_(uintptr_t token)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    if (token & 8u) __asm__ volatile("csrsi mstatus, 8" ::: "memory");
    else __asm__ volatile("csrci mstatus, 8" ::: "memory");
}
#ifndef FUN_SLEEP_SAVE
#define FUN_SLEEP_SAVE() fun_sleep_irq_save_()
#define FUN_SLEEP_RESTORE(t) fun_sleep_irq_restore_(t)
#endif
#ifndef FUN_SLEEP_IN_ISR
#define FUN_SLEEP_IN_ISR() (0)
#endif
#endif

/* The C3 has no TIME_VALID flag: RTC_CNTL_INT_RAW bit 4 is reserved, and
 * RTC_CNTL_TIME_UPDATE is write-trigger (WT). TIME_LOW/HIGH are latched
 * shadow registers, so polling them without re-writing TIME_UPDATE cannot
 * observe a later slow-clock tick. Re-trigger periodically within the bounded
 * spin budget so a call inside the same ~7 us tick catches the next edge; a
 * slow clock that never advances returns TIMEOUT. */
#ifndef FUN_SLEEP_C3_LATCH_SPINS
#define FUN_SLEEP_C3_LATCH_SPINS 8000u
#endif
static inline int fun_sleep_c3_rtc_read(uint64_t *out)
{
    uint32_t before = FUN_SLEEP_READ(FUN_SLEEP_C3_TIME_LOW);
    unsigned attempts = FUN_SLEEP_C3_LATCH_SPINS >= 64u ? 4u : 1u;
    uint32_t window = FUN_SLEEP_C3_LATCH_SPINS / attempts;
    if (!window) window = 1u;
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIME_UPDATE, 1u << 31);
        FUN_SLEEP_BARRIER();
        for (uint32_t spin = 0; spin < window; ++spin) {
            uint32_t low = FUN_SLEEP_READ(FUN_SLEEP_C3_TIME_LOW);
            if (low != before) {
                uint32_t high = FUN_SLEEP_READ(FUN_SLEEP_C3_TIME_HIGH) & 0xffffu;
                if (FUN_SLEEP_READ(FUN_SLEEP_C3_TIME_LOW) == low) {
                    *out = low | ((uint64_t)high << 32);
                    return FUN_RUNTIME_OK;
                }
            }
            FUN_SLEEP_SPIN();
        }
    }
    return FUN_RUNTIME_TIMEOUT;
}

/* RC slow clock against the 40 MHz crystal, using TIMG0's calibration unit
 * (independent of the T0 timer that fun_time owns). Bounded by the hardware
 * timeout, about 7.5 ms for 1,024 cycles at 136 kHz. */
static inline int fun_sleep_c3_calibrate(uint32_t *period_q19)
{
    uint32_t orig_cfg = FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL);
    uint32_t orig_cal2 = FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL2);
    uint32_t cfg = orig_cfg;
    if (cfg & (1u << 12)) {
        /* Continuous cycling is the reset default: let the running cycle end
         * (shortest timeout) and take the unit over, as IDF's rtc_clk_cal(). */
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL2, 1u << 7);
        for (uint32_t spin = 0; spin < 1000000u; ++spin) {
            if ((FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL) & (1u << 15)) || (FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL2) & 1u)) break;
            FUN_SLEEP_SPIN();
        }
    }
    cfg &= ~((1u << 12) | (3u << 13) | (0x7fffu << 16) | (1u << 31)); /* clk_sel 0: RC slow */
    cfg |= FUN_SLEEP_C3_CAL_CYCLES << 16;
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL, cfg);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL2, (FUN_SLEEP_C3_CAL_CYCLES << 10) << 7);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL, cfg | (1u << 31));
    uint32_t value = 0;
    for (uint32_t spin = 0; spin < 1000000u; ++spin) {
        if (FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL) & (1u << 15)) {
            value = FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL1) >> 7; break;
        }
        if (FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL2) & 1u) break;
        FUN_SLEEP_SPIN();
    }
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL, orig_cfg & ~(1u << 31));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL2, orig_cal2);
    return fun_sleep_period_from_cal(value, FUN_SLEEP_C3_CAL_CYCLES, 40u, period_q19);
}

static inline void fun_sleep_c3_hold(uint32_t mask, int enable)
{
    uint32_t low = FUN_SLEEP_READ(FUN_SLEEP_C3_PAD_HOLD), high = FUN_SLEEP_READ(FUN_SLEEP_C3_DIG_PAD_HOLD);
    if (enable) { low |= mask & 0x3fu; high |= mask & ~0x3fu; }
    else { low &= ~(mask & 0x3fu); high &= ~(mask & ~0x3fu); }
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_PAD_HOLD, low);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PAD_HOLD, high);
}

/* Everything fun_sleep_deep() changes before SLEEP_EN, so a refused entry
 * puts each register back exactly as it was. */
typedef struct {
    uint32_t gpio, ext, pad_hold, dig_hold, pwc, wake, timer0, timer1, usb;
    uint32_t store6, reject, state0;
} fun_sleep_c3_saved;
static inline void fun_sleep_c3_save(fun_sleep_c3_saved *s)
{
    s->gpio = FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_WAKEUP); s->ext = FUN_SLEEP_READ(FUN_SLEEP_C3_EXT_WAKEUP_CONF);
    s->pad_hold = FUN_SLEEP_READ(FUN_SLEEP_C3_PAD_HOLD); s->dig_hold = FUN_SLEEP_READ(FUN_SLEEP_C3_DIG_PAD_HOLD);
    s->pwc = FUN_SLEEP_READ(FUN_SLEEP_C3_DIG_PWC); s->wake = FUN_SLEEP_READ(FUN_SLEEP_C3_WAKEUP_STATE);
    s->timer0 = FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_TIMER0); s->timer1 = FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_TIMER1);
    s->usb = FUN_SLEEP_READ(FUN_SLEEP_C3_USB_CONF0); s->store6 = FUN_SLEEP_READ(FUN_SLEEP_C3_STORE6);
    s->reject = FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_REJECT_CONF); s->state0 = FUN_SLEEP_READ(FUN_SLEEP_C3_STATE0);
}
static inline void fun_sleep_c3_restore(const fun_sleep_c3_saved *s)
{
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_STATE0, s->state0 & ~(1u << 31));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_WAKEUP_STATE, s->wake);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER1, s->timer1 & ~(1u << 16));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER0, s->timer0);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_REJECT_CONF, s->reject);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_STORE6, s->store6);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, s->gpio & ~0x7fu);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_EXT_WAKEUP_CONF, s->ext);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_PAD_HOLD, s->pad_hold);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PAD_HOLD, s->dig_hold);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PWC, s->pwc);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_USB_CONF0, s->usb);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_INT_CLR, 3u | (1u << 10));
}

static inline int fun_sleep_deep(const fun_sleep_request *request, fun_resource *const *resources,
                                 unsigned resource_count, const fun_sleep_hook *hooks, unsigned hook_count,
                                 const void *user, size_t user_bytes)
{
    int result = fun_sleep_validate(request, FUN_SLEEP_C3_WAKE_GPIO, FUN_SLEEP_C3_HOLD_GPIO);
    if (result) return result;
    if (user_bytes > FUN_SLEEP_USER_BYTES || (user_bytes && !user)) return FUN_RUNTIME_INVALID;
    if (FUN_SLEEP_IN_ISR()) return FUN_RUNTIME_BUSY;
    uintptr_t irq_token = FUN_SLEEP_SAVE();
    unsigned completed = 0;
    int record_written = 0;
    /* An enabled RTC watchdog keeps counting in deep sleep and would reset the
     * chip before a long timer wake; the caller must stop or hand it over. */
    if (FUN_SLEEP_READ(FUN_SLEEP_C3_RTC_WDT_CONFIG) & (1u << 31)) { FUN_SLEEP_RESTORE(irq_token); return FUN_RUNTIME_BUSY; }
    if (fun_sleep_pending(request, FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_IN)) && !(request->flags & FUN_SLEEP_ALLOW_PENDING)) {
        FUN_SLEEP_RESTORE(irq_token);
        return FUN_SLEEP_WAKE_PENDING;
    }
    result = fun_sleep_suspend(resources, resource_count, hooks, hook_count, &completed);
    if (result) { fun_sleep_resume(hooks, completed); FUN_SLEEP_RESTORE(irq_token); return result; }
    uint32_t period;
    result = fun_sleep_c3_calibrate(&period);
    if (result) { fun_sleep_resume(hooks, completed); FUN_SLEEP_RESTORE(irq_token); return result; }

    /* Retained record: count consecutive cycles across deep-sleep boots. */
    fun_sleep_record *record = FUN_SLEEP_RTC_RECORD, next;
    uint32_t reset = FUN_SLEEP_READ(FUN_SLEEP_C3_RESET_STATE) & 0x3fu;
    memset(&next, 0, sizeof(next));
    next.cycles = (reset == FUN_SLEEP_C3_RESET_DEEP_SLEEP && fun_sleep_record_ok(record)) ? record->cycles + 1u : 1u;
    next.magic = FUN_SLEEP_RECORD_MAGIC; next.hold_mask = request->hold_mask; next.period_q19 = period;
    next.requested_lo = (uint32_t)request->timer_us; next.requested_hi = (uint32_t)(request->timer_us >> 32);
    if (user_bytes) memcpy(next.user, user, user_bytes);

    fun_sleep_c3_saved saved;
    fun_sleep_c3_save(&saved);
    uint32_t pwc = saved.pwc, triggers = 0;
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_STORE6, 0); /* no ROM wake stub: boot normally */
    if (request->gpio_mask) {
        uint32_t gpio = (FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_WAKEUP) & ~0x7fu) | (1u << 7); /* pin clock */
        for (unsigned pin = 0; pin < 6; ++pin) {
            if (!(request->gpio_mask & (1u << pin))) continue;
            unsigned shift = 23u - 3u * pin;
            gpio &= ~(7u << shift);
            gpio |= (((request->gpio_high >> pin) & 1u) ? 5u : 4u) << shift; /* high/low level */
            gpio |= 1u << (31 - pin);
        }
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, gpio | (1u << 6)); /* clear old status */
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, gpio);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_EXT_WAKEUP_CONF, FUN_SLEEP_READ(FUN_SLEEP_C3_EXT_WAKEUP_CONF) | (1u << 31));
        triggers |= FUN_SLEEP_C3_TRIG_GPIO;
    }
    fun_sleep_c3_hold(request->hold_mask, 1);
    uint64_t now;
    result = fun_sleep_c3_rtc_read(&now);
    if (result) { fun_sleep_c3_restore(&saved); fun_sleep_resume(hooks, completed); FUN_SLEEP_RESTORE(irq_token); return result; }
    next.entry_lo = (uint32_t)now; next.entry_hi = (uint32_t)(now >> 32);
    fun_sleep_record_seal(&next);
    *record = next;
    record_written = 1;
    if (request->timer_us) {
        uint64_t target = now + fun_sleep_us_to_ticks(request->timer_us, period);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER0, (uint32_t)target);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER1, (uint32_t)(target >> 32) & 0xffffu);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_INT_CLR, 1u << 10);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER1, FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_TIMER1) | (1u << 16));
        triggers |= FUN_SLEEP_C3_TRIG_TIMER;
    }
    /* Power down the digital domain (deep sleep); keep RTC fast memory. */
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PWC, pwc | (1u << 31) | (1u << 16));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_WAKEUP_STATE,
                    (FUN_SLEEP_READ(FUN_SLEEP_C3_WAKEUP_STATE) & ~(0x1ffffu << 15)) | (triggers << 15));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_REJECT_CONF, 0);
    if (saved.usb & (1u << 14)) {
        /* Detach USB-Serial-JTAG: override the pad pulls with D+ released so
         * the host sees a disconnect, rather than a device that stops
         * answering. The reset at wake restores the pull-up and the host
         * enumerates the board again. Console output ends here. */
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_USB_CONF0, (saved.usb | (1u << 8)) & ~((1u << 9) | (1u << 11)));
        for (uint32_t spin = 0; spin < 200000u; ++spin) FUN_SLEEP_SPIN(); /* a few ms */
    }
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_INT_CLR, 3u);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_STATE0, saved.state0 | (1u << 31));
    /* Deep sleep powers the CPU down within microseconds. Still running after
     * this bounded wait, or a reject flag, means it did not happen. */
    for (uint32_t spin = 0; spin < 4000000u; ++spin) {
        if (FUN_SLEEP_READ(FUN_SLEEP_C3_INT_RAW) & 2u) break;
        FUN_SLEEP_SPIN();
    }
    fun_sleep_c3_restore(&saved);
    if (record_written) record->magic = 0;
    fun_sleep_resume(hooks, completed);
    FUN_SLEEP_RESTORE(irq_token);
    return FUN_SLEEP_REJECTED;
}

/* Call once early in main. Classifies the reset, returns the retained record
 * after a deep-sleep wake, releases pad holds and clears wake status. */
static inline int fun_sleep_wake_get(fun_sleep_wake_info *info)
{
    if (!info) return FUN_RUNTIME_INVALID;
    memset(info, 0, sizeof(*info));
    fun_sleep_record *record = FUN_SLEEP_RTC_RECORD;
    uint32_t reset = FUN_SLEEP_READ(FUN_SLEEP_C3_RESET_STATE) & 0x3fu;
    uint32_t gpio = FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_WAKEUP);
    int result = FUN_RUNTIME_OK;
    if (reset == FUN_SLEEP_C3_RESET_DEEP_SLEEP) {
        uint32_t cause = FUN_SLEEP_READ(FUN_SLEEP_C3_WAKEUP_CAUSE) & 0x1ffffu;
        info->cause = (cause & FUN_SLEEP_C3_TRIG_GPIO) ? FUN_SLEEP_CAUSE_GPIO :
                      (cause & FUN_SLEEP_C3_TRIG_TIMER) ? FUN_SLEEP_CAUSE_TIMER : FUN_SLEEP_CAUSE_OTHER;
        info->gpio_status = gpio & 0x3fu;
        if (fun_sleep_record_ok(record)) {
            uint64_t entry = record->entry_lo | ((uint64_t)record->entry_hi << 32), now = 0;
            result = fun_sleep_c3_rtc_read(&now);
            if (!result) {
                info->record_valid = 1;
                info->cycles = record->cycles;
                info->requested_us = record->requested_lo | ((uint64_t)record->requested_hi << 32);
                uint64_t ticks = (now - entry) & UINT64_C(0xffffffffffff);
                info->slept_us = ticks <= UINT64_C(0x7fffffffffff) ? fun_sleep_ticks_to_us(ticks, record->period_q19) : 0;
                memcpy(info->user, record->user, FUN_SLEEP_USER_BYTES);
            } else {
                record->magic = 0; /* unknown sleep time: the next entry restarts counting */
            }
            /* Release holds and clear wake configuration even when the RTC
             * read fails; report the error after cleanup. */
            fun_sleep_c3_hold(record->hold_mask, 0);
        }
    } else {
        record->magic = 0; /* a stale record never outlives another reset */
    }
    /* Wake configuration is single use: disable GPIO/timer wake and clear status. */
    uint32_t idle = gpio & ~(0x3fu << 26) & ~0x7fu; /* no enables, no status, no clear */
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, idle | (1u << 6));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, idle);
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER1, FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_TIMER1) & ~(1u << 16));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PWC, FUN_SLEEP_READ(FUN_SLEEP_C3_DIG_PWC) & ~(1u << 31));
    return result;
}
#else
static inline int fun_sleep_deep(const fun_sleep_request *request, fun_resource *const *resources,
                                 unsigned resource_count, const fun_sleep_hook *hooks, unsigned hook_count,
                                 const void *user, size_t user_bytes)
{
    (void)request; (void)resources; (void)resource_count; (void)hooks; (void)hook_count; (void)user; (void)user_bytes;
    return FUN_SLEEP_UNSUPPORTED;
}
static inline int fun_sleep_wake_get(fun_sleep_wake_info *info)
{ if (!info) return FUN_RUNTIME_INVALID; memset(info, 0, sizeof(*info)); return FUN_SLEEP_UNSUPPORTED; }
#endif

/* Main context, single core. Listing the same guards/hooks as deep sleep gives
 * the same preflight/rollback contract. When used by fun_sleep_coord_idle(),
 * let the coordinator own its guards/hooks and pass empty lists here.
 * slept_us (optional) is written only on success. This conservative C3 path
 * keeps XTAL/PLL, SRAM, flash supply and peripheral state powered; it does not
 * claim minimum sleep current. UART TX drains before entry. USB D+ is detached
 * and reattached, so the host may need to reopen its CDC port after wake.
 * If the analog transport cannot close because an ADC/analog-I2C client is
 * still active, it stays open and every later call returns BUSY until reset.
 * A failed RTC read after wake latches a fun_time error (deinit/init). */
static inline int fun_sleep_light(const fun_sleep_request *request,
                                  fun_resource *const *resources, unsigned resource_count,
                                  const fun_sleep_hook *hooks, unsigned hook_count, uint64_t *slept_us)
{
#if (defined(ESP32FUN_ESP32C3) || defined(FUN_SLEEP_HOST_MODEL)) && FUN_USE_TIME
    int result = fun_sleep_validate(request, FUN_SLEEP_C3_WAKE_GPIO, FUN_SLEEP_C3_HOLD_GPIO);
    if (result) return result;
    if (fun_irq_in_handler()) return FUN_RUNTIME_BUSY;
    fun_critical_token token = fun_irq_save();
    unsigned completed = 0, suspended = 0, programmed = 0, bias_saved = 0, have_entry = 0, bus_started = 0;
    static fun_sleep_c3_transport bus;
    uint64_t entry = 0, elapsed = 0, now;
    uint32_t period;
    fun_sleep_c3_saved saved;
    uint32_t options = FUN_SLEEP_READ(FUN_SLEEP_C3_OPTIONS0);
    uint32_t clock = FUN_SLEEP_READ(FUN_SLEEP_C3_CLK_CONF);
    uint32_t sdio = FUN_SLEEP_READ(FUN_SLEEP_C3_SDIO_CONF);
    uint32_t reject = FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_REJECT_CONF);
    uint32_t timer0 = FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_TIMER0);
    uint32_t state = FUN_SLEEP_READ(FUN_SLEEP_C3_STATE0);
    uint32_t calibration = FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL);
    uint32_t calibration2 = FUN_SLEEP_READ(FUN_SLEEP_C3_TIMG0_CAL2);
    unsigned calibrated = 0;
    uint32_t bias = FUN_SLEEP_READ(FUN_SLEEP_C3_BIAS_CONF);
    uint32_t regulator = FUN_SLEEP_READ(FUN_SLEEP_C3_REGULATOR);
    uint8_t rtc_bias = 0, dig_bias = 0;
    /* RC slow clock only: calibrating a different source would corrupt time.
     * Existing wake owners and a running RTC watchdog must be handed over. */
    if ((clock >> 30) != 0u) { result = FUN_SLEEP_UNSUPPORTED; goto done; }
    /* Best-effort observable analog/ADC veto before hooks. Caller resources
     * must still cover quiescent RF/ADC services that hardware cannot reveal. */
    if (bus.opened || fun_sleep_c3_transport_observed_busy()) { result = FUN_RUNTIME_BUSY; goto done; }
    if ((FUN_SLEEP_READ(FUN_SLEEP_C3_RTC_WDT_CONFIG) & (1u << 31)) ||
        (FUN_SLEEP_READ(FUN_SLEEP_C3_SLP_TIMER1) & (1u << 16)) ||
        (FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_WAKEUP) & (0x3fu << 26)) ||
        (state & (1u << 31)) || (calibration & (1u << 31))) { result = FUN_RUNTIME_BUSY; goto done; }
    if (fun_sleep_pending(request, FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_IN)) && !(request->flags & FUN_SLEEP_ALLOW_PENDING)) {
        result = FUN_SLEEP_WAKE_PENDING; goto done;
    }
    result = fun_sleep_suspend(resources, resource_count, hooks, hook_count, &completed);
    if (result) goto done;
    result = fun_time_now(&now); /* reject an uninitialized/faulted clock */
    if (result) goto done;
    calibrated = 1;
    result = fun_sleep_c3_calibrate(&period);
    if (result) goto done;
    /* Bounded UART0 drain, including the final shift-register character. */
    for (unsigned spin = 0; ; ++spin) {
        if (!(FUN_SLEEP_READ(FUN_SLEEP_C3_UART_STATUS) & (0x3ffu << 16)) &&
            !(FUN_SLEEP_READ(FUN_SLEEP_C3_UART_FSM) & 0xf0u)) break;
        if (spin == 1000000u) { result = FUN_RUNTIME_TIMEOUT; goto done; }
        FUN_SLEEP_SPIN();
    }
    bus_started = 1;
    result = fun_sleep_c3_transport_open(&bus);
    if (result) goto done;
    fun_sleep_c3_save(&saved); programmed = 1;
    /* Active and sleep voltage controls are distinct on C3. Never assume
     * ROM/prior firmware left safe sleep controls merely because the CPU is
     * running. Match pinned IDF's XTAL-on no-drop configuration, preserving
     * any active DBIAS above the nominal 1.1 V minimum. Only sleep fields
     * are changed; regulator/BIAS_CONF and full analog bytes are restored. */
    rtc_bias = FUN_SLEEP_ANALOG_READ(5); dig_bias = FUN_SLEEP_ANALOG_READ(7);
    uint8_t rtc_active = FUN_SLEEP_ANALOG_READ(4) & 31u;
    uint8_t dig_active = FUN_SLEEP_ANALOG_READ(6) & 31u;
    uint8_t rtc_target = (rtc_bias & 0xe0u) | (rtc_active < FUN_SLEEP_C3_DBIAS_1V10 ? FUN_SLEEP_C3_DBIAS_1V10 : rtc_active);
    uint8_t dig_target = (dig_bias & 0xe0u) | (dig_active < FUN_SLEEP_C3_DBIAS_1V10 ? FUN_SLEEP_C3_DBIAS_1V10 : dig_active);
    bias_saved = 1;
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_REGULATOR, (regulator & ~(1u << 30)) | (1u << 31));
    uint32_t sleep_bias = (bias & ~((15u << 22) | (15u << 18) | (1u << 17) |
                                  (1u << 16) | (1u << 15) | (1u << 14) | 0xffu)) | (1u << 8) | 254u;
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_BIAS_CONF, sleep_bias);
    FUN_SLEEP_ANALOG_WRITE(5, rtc_target); FUN_SLEEP_ANALOG_WRITE(7, dig_target);
    FUN_SLEEP_BARRIER();
    if (FUN_SLEEP_ANALOG_READ(5) != rtc_target || FUN_SLEEP_ANALOG_READ(7) != dig_target ||
        FUN_SLEEP_READ(FUN_SLEEP_C3_BIAS_CONF) != sleep_bias ||
        FUN_SLEEP_READ(FUN_SLEEP_C3_REGULATOR) != ((regulator & ~(1u << 30)) | (1u << 31))) {
        result = FUN_RUNTIME_STATE; goto done;
    }
    /* Retain digital SRAM, CPU and peripheral registers; clear force-PD as
     * well as state-machine power-down enables. No flash/clock mux changes. */
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PWC,
        (saved.pwc & ~((1u << 31) | (1u << 29) | (1u << 28) | (1u << 21) |
                       (1u << 19) | (1u << 15) | (1u << 13) | (1u << 3))) | (1u << 16) | (1u << 4));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_OPTIONS0,
        (options & ~((1u << 12) | (1u << 10) | (1u << 8))) | (1u << 13) | (1u << 11) | (1u << 9));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_CLK_CONF,
        (clock & ~((1u << 27) | (1u << 25))) | (1u << 28) | (1u << 26) | (1u << 16));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SDIO_CONF, sdio & ~(1u << 21));
    uint32_t triggers = 0;
    if (request->gpio_mask) {
        uint32_t gpio = (saved.gpio & ~((0x3fu << 26) | 0x7fu)) | (1u << 7);
        for (unsigned pin = 0; pin < 6; ++pin) {
            if (!(request->gpio_mask & (1u << pin))) continue;
            unsigned shift = 23u - 3u * pin;
            gpio = (gpio & ~(7u << shift)) | ((((request->gpio_high >> pin) & 1u) ? 5u : 4u) << shift);
            gpio |= 1u << (31u - pin);
        }
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, gpio | (1u << 6));
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, gpio);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_EXT_WAKEUP_CONF, saved.ext | (1u << 31));
        triggers |= FUN_SLEEP_C3_TRIG_GPIO;
    }
    fun_sleep_c3_hold(request->hold_mask, 1);
    /* An explicit detach is needed on C3: USB Serial/JTAG does not support
     * light sleep. Restore the same pad/pull configuration after wake. */
    if (saved.usb & (1u << 14)) {
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_USB_CONF0, (saved.usb | (1u << 8)) & ~((1u << 9) | (1u << 11)));
        for (unsigned spin = 0; spin < 200000u; ++spin) FUN_SLEEP_SPIN();
    }
    result = fun_time_sleep_prepare();
    if (result) goto done;
    suspended = 1;
    result = fun_sleep_c3_rtc_read(&entry);
    if (result) goto done;
    have_entry = 1;
    if (request->timer_us) {
        uint64_t target = entry + fun_sleep_us_to_ticks(request->timer_us, period);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER0, (uint32_t)target);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER1, ((uint32_t)(target >> 32) & 0xffffu) | (1u << 16));
        triggers |= FUN_SLEEP_C3_TRIG_TIMER;
    }
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_WAKEUP_STATE, (saved.wake & ~(0x1ffffu << 15)) | (triggers << 15));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_REJECT_CONF, 1u << 30);
    if (fun_sleep_pending(request, FUN_SLEEP_READ(FUN_SLEEP_C3_GPIO_IN)) && !(request->flags & FUN_SLEEP_ALLOW_PENDING)) {
        result = FUN_SLEEP_WAKE_PENDING; goto done;
    }
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_INT_CLR, 3u | (1u << 10));
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_STATE0, state | (1u << 1)); /* reject cause clear */
    FUN_SLEEP_BARRIER();
    FUN_SLEEP_WRITE(FUN_SLEEP_C3_STATE0, state | (1u << 31));
    FUN_SLEEP_BARRIER();
    /* CPU stalls in real sleep. This bounds a failed entry, not the elapsed
     * sleep duration: the loop is not executing while the CPU is gated. */
    result = FUN_SLEEP_REJECTED;
    for (unsigned spin = 0; spin < 4000000u; ++spin) {
        uint32_t raw = FUN_SLEEP_READ(FUN_SLEEP_C3_INT_RAW);
        if (raw & 3u) { result = (raw & 2u) ? FUN_SLEEP_REJECTED : FUN_RUNTIME_OK; break; }
        FUN_SLEEP_SPIN();
    }
done:
    FUN_SLEEP_BARRIER();
    if (calibrated) {
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL, calibration & ~(1u << 31));
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_TIMG0_CAL2, calibration2);
    }
    if (programmed) {
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_STATE0, state & ~(1u << 31));
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER1, saved.timer1 & ~(1u << 16));
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_TIMER0, timer0);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_WAKEUP_STATE, saved.wake);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, saved.gpio | (1u << 6));
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_GPIO_WAKEUP, saved.gpio);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_EXT_WAKEUP_CONF, saved.ext);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_PAD_HOLD, saved.pad_hold);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PAD_HOLD, saved.dig_hold);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_DIG_PWC, saved.pwc);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SDIO_CONF, sdio);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_CLK_CONF, clock);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_OPTIONS0, options);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_SLP_REJECT_CONF, reject);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_USB_CONF0, saved.usb);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_INT_CLR, 3u | (1u << 10));
    }
    if (bias_saved) {
        FUN_SLEEP_ANALOG_WRITE(5, rtc_bias); FUN_SLEEP_ANALOG_WRITE(7, dig_bias);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_BIAS_CONF, bias);
        FUN_SLEEP_WRITE(FUN_SLEEP_C3_REGULATOR, regulator);
        FUN_SLEEP_BARRIER();
        if (FUN_SLEEP_ANALOG_READ(5) != rtc_bias || FUN_SLEEP_ANALOG_READ(7) != dig_bias ||
            FUN_SLEEP_READ(FUN_SLEEP_C3_BIAS_CONF) != bias || FUN_SLEEP_READ(FUN_SLEEP_C3_REGULATOR) != regulator)
            result = FUN_RUNTIME_STATE;
    }
    if (bus_started) {
        int closed = fun_sleep_c3_transport_close(&bus);
        if (closed) result = closed;
    }
    if (suspended) {
        FUN_SLEEP_BARRIER();
        /* Include register and analog-bias recovery in the RTC interval.
         * Only the final CDC-to-timer-restart boundary remains uncounted. */
        if (have_entry) {
            int stamp = fun_sleep_c3_rtc_read(&now);
            if (stamp) { elapsed = UINT64_MAX; result = stamp; }
            else {
                uint64_t ticks = (now - entry) & UINT64_C(0xffffffffffff);
                if (ticks > UINT64_C(0x7fffffffffff)) { elapsed = UINT64_MAX; result = FUN_RUNTIME_STATE; }
                else elapsed = fun_sleep_ticks_to_us(ticks, period);
            }
        }
        int compensate = fun_time_sleep_compensate(elapsed);
        if (compensate && !result) result = compensate;
    }
    fun_sleep_resume(hooks, completed);
    FUN_SLEEP_BARRIER();
    fun_irq_restore(token);
    if (!result && slept_us) *slept_us = elapsed;
    return result;
#else
    (void)request; (void)resources; (void)resource_count; (void)hooks; (void)hook_count; (void)slept_us;
    return FUN_SLEEP_UNSUPPORTED;
#endif
}

#ifdef __cplusplus
}
#endif
#endif

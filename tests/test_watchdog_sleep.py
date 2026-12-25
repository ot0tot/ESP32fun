"""Host C regression tests for watchdog, C6 clock, systimer, C3 sleep, and S3 PSRAM."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
ESP32FUN = ROOT / 'esp32fun'


def _compile_and_run(folder: Path, name: str, code: str, extra_args=()):
    compiler = os.environ.get('CC') or shutil.which('gcc')
    if not compiler:
        raise RuntimeError('host compiler required')
    src = folder / f'{name}.c'
    exe = folder / (f'{name}.exe' if os.name == 'nt' else name)
    src.write_text(code, encoding='utf-8', newline='\n')
    cmd = [
        compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-I', str(ESP32FUN), *extra_args, str(src), '-o', str(exe),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise AssertionError(f'compile failed for {name}:\n{res.stdout}\n{res.stderr}')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    if run.returncode != 0:
        raise AssertionError(f'test binary failed for {name} (rc={run.returncode}):\n{run.stdout}\n{run.stderr}')


WATCHDOG_TEST = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ESP32FUN_ESP32P4 1
#define FUN_ARCH_XTENSA 0

typedef struct { uint32_t addr; uint32_t val; } reg_entry;
static reg_entry regs[64];
static unsigned reg_count;

static reg_entry *find_reg(uint32_t addr) {
    for (unsigned i = 0; i < reg_count; ++i) {
        if (regs[i].addr == addr) return &regs[i];
    }
    assert(reg_count < 64u);
    regs[reg_count].addr = addr;
    regs[reg_count].val = 0;
    return &regs[reg_count++];
}
static uint32_t mock_read(uint32_t addr) { return find_reg(addr)->val; }
static void mock_write(uint32_t addr, uint32_t val) {
    if (addr == 0x500c2048u) val &= ~0x400000u; /* CONF_UPDATE is write-triggered */
    find_reg(addr)->val = val;
}

#define FUN_WDT_READ(a) mock_read(a)
#define FUN_WDT_WRITE(a, v) mock_write(a, v)
#define FUN_WDT_SAVE() (0u)
#define FUN_WDT_RESTORE(t) ((void)(t))

#include "fun_watchdog_native.c"

static int not_isr(void *ctx) { (void)ctx; return 0; }

int main(void) {
    /* Verify P4 uses HP_RST_EN1 (0x500e60c4), not HP_RST_EN0 (0x500e60c0). */
    assert(resets[0] == 0x500e60c4u);
    assert(resets[1] == 0x500e60c4u);

    fun_watchdog_native n = {0};
    fun_watchdog_backend b = {0};
    assert(fun_watchdog_native_prepare(&n, 0, 40000000u, 128u, not_isr, 0, &b) == 0);

    /* Bus clock initially off, reset deasserted, foreign INT_ENA triggers preflight failure. */
    find_reg(0x500e60c4u)->val = 0u;
    find_reg(0x500e60c0u)->val = 0x40u; /* unrelated HP_RST_EN0 bit must not interfere */
    find_reg(0x500e601cu)->val = 0u;
    find_reg(0x500e6094u)->val = 0x40000000u;
    find_reg(0x500c2070u)->val = 1u;

    uint32_t actual = 0;
    int rc = b.arm(b.context, 5000u, &actual);
    assert(rc == FUN_RUNTIME_BUSY);
    assert(owners[0] == 0);
    assert(n.owned == 0);
    assert(find_reg(0x500e601cu)->val == 0u); /* bus clock rolled back */

    /* Reset bit set in HP_RST_EN1 must fail arm() and keep owners[0] clear. */
    find_reg(0x500c2070u)->val = 0u;
    find_reg(0x500e60c4u)->val = 0x40u;
    rc = b.arm(b.context, 5000u, &actual);
    assert(rc == FUN_RUNTIME_STATE);
    assert(owners[0] == 0);
    assert(n.owned == 0);

    /* Once hardware is clean, arm/feed/disarm succeeds on the same instance. */
    find_reg(0x500e60c4u)->val = 0u;
    rc = b.arm(b.context, 5000u, &actual);
    assert(rc == 0 && actual == 5000u && owners[0] == &n && n.armed == 1);
    assert(b.feed(b.context) == 0);
    assert(b.disarm(b.context) == 0);
    assert(owners[0] == 0 && n.owned == 0);
    assert(find_reg(0x500e601cu)->val == 0u);
    return 0;
}
"""


WATCHDOG_C3_ROLLBACK_TEST = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>

#define ESP32FUN_ESP32C3 1
#define FUN_ARCH_XTENSA 0

typedef struct { uint32_t addr; uint32_t val; } reg_entry;
static reg_entry regs[64];
static unsigned reg_count;
static uint32_t write_addrs[64];
static uint32_t write_vals[64];
static unsigned write_count;

static int inject_reset_after_clock_write;
static int drop_clock_enable_read;
static int stick_clock_enable;
static int stick_bus_enable;

static reg_entry *find_reg(uint32_t addr) {
    for (unsigned i = 0; i < reg_count; ++i) {
        if (regs[i].addr == addr) return &regs[i];
    }
    assert(reg_count < 64u);
    regs[reg_count].addr = addr;
    regs[reg_count].val = 0;
    return &regs[reg_count++];
}
static uint32_t mock_read(uint32_t addr) {
    uint32_t val = find_reg(addr)->val;
    if (addr == 0x6001f0fcu && drop_clock_enable_read) {
        val &= ~0x20000000u;
    }
    return val;
}
static void mock_write(uint32_t addr, uint32_t val) {
    if (write_count < 64u) {
        write_addrs[write_count] = addr;
        write_vals[write_count] = val;
        ++write_count;
    }
    if (addr == 0x6001f048u) val &= ~0x400000u; /* CONF_UPDATE is write-triggered */
    if (addr == 0x6001f0fcu && stick_clock_enable) val |= 0x20000000u;
    if (addr == 0x600c0010u && stick_bus_enable) val |= 0x2000u;
    find_reg(addr)->val = val;
    if (addr == 0x6001f0fcu && inject_reset_after_clock_write && (val & 0x20000000u)) {
        find_reg(0x600c0018u)->val = 0x2000u; /* fail subsequent clock_guard() */
    }
}

#define FUN_WDT_READ(a) mock_read(a)
#define FUN_WDT_WRITE(a, v) mock_write(a, v)
#define FUN_WDT_SAVE() (0u)
#define FUN_WDT_RESTORE(t) ((void)(t))

#include "fun_watchdog_native.c"

static int not_isr(void *ctx) { (void)ctx; return 0; }

static void reset_hw(void) {
    reg_count = 0u;
    write_count = 0u;
    inject_reset_after_clock_write = 0;
    drop_clock_enable_read = 0;
    stick_clock_enable = 0;
    stick_bus_enable = 0;
    find_reg(0x600c0010u)->val = 0u;         /* bus clock initially off */
    find_reg(0x600c0018u)->val = 0u;         /* reset deasserted */
    find_reg(0x6001f0fcu)->val = 0x00000005u;/* bit 29 clear, preserve other bits */
}

int main(void) {
    assert(clock_writes[0] == 0x20000000u);
    assert(clocks[0] == 0x6001f0fcu);

    fun_watchdog_native n = {0};
    fun_watchdog_backend b = {0};
    assert(fun_watchdog_native_prepare(&n, 0, 40000000u, 64u, not_isr, 0, &b) == 0);

    /* 1. clock_guard() fails after clocks[0] write: restore clocks[0] before bus_clocks[0]. */
    reset_hw();
    inject_reset_after_clock_write = 1;
    uint32_t actual = 0;
    assert(b.arm(b.context, 5000u, &actual) == FUN_RUNTIME_STATE);
    assert(find_reg(0x6001f0fcu)->val == 0x00000005u);
    assert(find_reg(0x600c0010u)->val == 0u);
    assert(owners[0] == 0 && n.owned == 0 && n.bus_saved == 0 && n.snapshot == 0);
    /* Write order: enable bus, enable clock, restore clock, disable bus. */
    assert(write_count == 4u);
    assert(write_addrs[0] == 0x600c0010u && write_vals[0] == 0x2000u);
    assert(write_addrs[1] == 0x6001f0fcu && write_vals[1] == 0x20000005u);
    assert(write_addrs[2] == 0x6001f0fcu && write_vals[2] == 0x00000005u);
    assert(write_addrs[3] == 0x600c0010u && write_vals[3] == 0u);

    /* 2. update(clocks[0]) times out after writing clocks[0]: rollback succeeds. */
    reset_hw();
    drop_clock_enable_read = 1;
    assert(b.arm(b.context, 5000u, &actual) == FUN_RUNTIME_TIMEOUT);
    assert(find_reg(0x6001f0fcu)->val == 0x00000005u);
    assert(find_reg(0x600c0010u)->val == 0u);
    assert(owners[0] == 0 && n.owned == 0 && n.bus_saved == 0 && n.snapshot == 0);

    /* 3. Failed clocks[0] rollback keeps owners[0] held and bus_clocks[0] enabled. */
    reset_hw();
    inject_reset_after_clock_write = 1;
    stick_clock_enable = 1;
    assert(b.arm(b.context, 5000u, &actual) == FUN_RUNTIME_STATE);
    assert(owners[0] == &n && n.owned == 1 && n.programmed == 0 && n.snapshot == 1 && n.bus_saved == 1);
    assert(find_reg(0x600c0010u)->val == 0x2000u);
    assert(b.arm(b.context, 5000u, &actual) == FUN_RUNTIME_BUSY);

    /* Clearing the fault lets disarm() finish rollback and release ownership. */
    stick_clock_enable = 0;
    assert(b.disarm(b.context) == 0);
    assert(find_reg(0x6001f0fcu)->val == 0x00000005u);
    assert(find_reg(0x600c0010u)->val == 0u);
    assert(owners[0] == 0 && n.owned == 0);

    /* 4. Failed bus_clocks[0] rollback restores clocks[0] but keeps owners[0] held. */
    reset_hw();
    inject_reset_after_clock_write = 1;
    stick_bus_enable = 1;
    assert(b.arm(b.context, 5000u, &actual) == FUN_RUNTIME_STATE);
    assert(find_reg(0x6001f0fcu)->val == 0x00000005u);
    assert(owners[0] == &n && n.owned == 1 && n.programmed == 0 && n.snapshot == 1 && n.bus_saved == 1);
    assert(b.arm(b.context, 5000u, &actual) == FUN_RUNTIME_BUSY);

    stick_bus_enable = 0;
    assert(b.disarm(b.context) == 0);
    assert(find_reg(0x600c0010u)->val == 0u);
    assert(owners[0] == 0 && n.owned == 0);
    return 0;
}
"""


C6_CLOCK_TEST = r"""
#include <assert.h>
#include <stdint.h>

#define ESP32FUN_ESP32C6 1

static uint32_t r_sysclk, r_cpu, r_ahb, r_apb, r_pll_en;
static uint32_t reported_mhz;

static uint32_t mock_read(uint32_t addr) {
    switch (addr) {
        case 0x60096110u: return r_sysclk;
        case 0x60096118u: return r_cpu;
        case 0x6009611cu: return r_ahb;
        case 0x60096120u: return r_apb;
        case 0x60096128u: return r_pll_en;
        default: assert(0 && "unexpected register read"); return 0;
    }
}
static void mock_write(uint32_t addr, uint32_t val) {
    switch (addr) {
        case 0x60096110u: r_sysclk = val; break;
        case 0x60096118u: r_cpu = val; break;
        case 0x6009611cu: r_ahb = val; break;
        case 0x60096120u: r_apb = val; break;
        default: assert(0 && "unexpected register write"); break;
    }
}
static void mock_set_mhz(uint32_t mhz) { reported_mhz = mhz; }

#define FUN_CLOCK_READ(a) mock_read(a)
#define FUN_CLOCK_WRITE(a, v) mock_write(a, v)
#include "fun_clock_max.h"

int main(void) {
    fun_clock_state s = {0};

    /* Bad HS_DIV_NUM (not 2 => PLL root != 160 MHz) must be rejected. */
    r_sysclk = (1u << 8); /* HS_DIV_NUM = 1 */
    r_cpu = (1u << 16);   /* PCR_CPU_HS_120M_FORCE set */
    r_pll_en = 1u;
    assert(fun_clock_set_mhz(&s, 160u, 40u, 16u, mock_set_mhz) == FUN_CLOCK_STATE);
    assert(reported_mhz == 0u);

    /* Valid HS_DIV_NUM = 2 with PCR_CPU_HS_120M_FORCE set. */
    r_sysclk = (2u << 8);
    assert(fun_clock_set_mhz(&s, 160u, 40u, 16u, mock_set_mhz) == FUN_CLOCK_OK);
    assert(!(r_cpu & (1u << 16)));
    assert(((r_cpu >> 8) & 0xffu) == 0u);
    assert(((r_ahb >> 8) & 0xffu) == 3u);
    assert((r_apb & 0xff00u) == 0u);
    assert(((r_sysclk >> 16) & 3u) == 1u);
    assert(reported_mhz == 160u);

    /* Restore puts bit 16 back without touching any unmapped C6 PCR register. */
    assert(fun_clock_restore(&s, 16u, mock_set_mhz) == FUN_CLOCK_OK);
    assert(r_cpu & (1u << 16));
    assert(reported_mhz == 40u);
    return 0;
}
"""


SYSTIMER_TEST = r"""
#include <assert.h>
#include <stdint.h>

#define ESP32FUN_ESP32C6 1

static uint32_t r_clk, r_fclk, r_conf, r_op;
static unsigned read_seq;
static unsigned save_calls, restore_calls;

static uint32_t mock_read(uint32_t addr) {
    if (addr == 0x60096054u) return r_clk;
    if (addr == 0x60096058u) return r_fclk;
    if (addr == 0x6000a000u) return r_conf;
    if (addr == 0x6000a004u) return r_op;
    if (addr == 0x6000a040u) {
        /* First attempt tears across 32-bit carry: hi1=0, hi2=1. Second succeeds: hi=1. */
        static const uint32_t his[] = { 0u, 1u, 1u, 1u };
        assert(read_seq < 4u);
        return his[read_seq++];
    }
    if (addr == 0x6000a044u) {
        return read_seq <= 2u ? 0xffffffffu : 2u;
    }
    assert(0);
    return 0;
}
static void mock_write(uint32_t addr, uint32_t val) {
    if (addr == 0x60096054u) r_clk = val;
    else if (addr == 0x60096058u) r_fclk = val;
    else if (addr == 0x6000a000u) r_conf = val;
    else if (addr == 0x6000a004u) r_op = (1u << 29);
    else assert(0);
}
static uintptr_t mock_save(void) { ++save_calls; return 0x123u; }
static void mock_restore(uintptr_t t) { assert(t == 0x123u); ++restore_calls; }

#define FUN_SYSTIMER_READ(a) mock_read(a)
#define FUN_SYSTIMER_WRITE(a, v) mock_write(a, v)
#define FUN_SYSTIMER_SAVE() mock_save()
#define FUN_SYSTIMER_RESTORE(t) mock_restore(t)
#include "fun_systimer.h"

int main(void) {
    r_fclk = (1u << 20); /* RC_FAST selected initially */
    assert(fun_systimer_init() == FUN_SYSTIMER_OK);
    assert((r_fclk & (1u << 20)) == 0u);
    assert((r_fclk & (1u << 22)) != 0u);

    uint64_t ticks = 0;
    assert(fun_systimer_ticks(&ticks, 16u) == FUN_SYSTIMER_OK);
    assert(ticks == ((UINT64_C(1) << 32) | 2u));
    assert(save_calls == 1u && restore_calls == 1u);
    return 0;
}
"""


SLEEP_TEST = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define FUN_SLEEP_HOST_MODEL 1

typedef struct { uint32_t addr, val; } reg_entry;
static reg_entry regs[64];
static unsigned reg_count;
static uint64_t rtc_now;
static unsigned update_count;
static unsigned same_tick_updates;
static int force_rtc_timeout;
static int mock_in_isr;
static unsigned save_calls, restore_calls;

static int fun_sleep_model_owned(const void *r) { (void)r; return 0; }
typedef struct { int owner; } fun_resource;
static uint8_t mock_record_buf[256];

static reg_entry *find_reg(uint32_t addr) {
    for (unsigned i = 0; i < reg_count; ++i) {
        if (regs[i].addr == addr) return &regs[i];
    }
    assert(reg_count < 64u);
    regs[reg_count].addr = addr;
    regs[reg_count].val = 0;
    return &regs[reg_count++];
}
static uint32_t mock_read(uint32_t addr) {
    if (addr == 0x6001f068u) return find_reg(addr)->val | (1u << 15); /* cal ready */
    if (addr == 0x6001f06cu) return (300000u << 7); /* valid cal value (~136 kHz) */
    if (addr == 0x60008044u) return 2u; /* reject flag so deep sleep returns */
    return find_reg(addr)->val;
}
static void mock_write(uint32_t addr, uint32_t val) {
    if (addr == 0x6000800cu && (val & (1u << 31))) {
        ++update_count;
        if (!force_rtc_timeout) {
            if (same_tick_updates > 0u) {
                --same_tick_updates;
            } else {
                ++rtc_now;
                find_reg(0x60008010u)->val = (uint32_t)rtc_now;
                find_reg(0x60008014u)->val = (uint32_t)(rtc_now >> 32) & 0xffffu;
            }
        }
        return;
    }
    find_reg(addr)->val = val;
}

#define FUN_SLEEP_READ(a) mock_read(a)
#define FUN_SLEEP_WRITE(a, v) mock_write(a, v)
#define FUN_SLEEP_RTC_RECORD ((fun_sleep_record *)(void *)mock_record_buf)
#define FUN_SLEEP_SPIN() ((void)0)
#define FUN_SLEEP_SAVE() (++save_calls, 0x77u)
#define FUN_SLEEP_RESTORE(t) do { assert((t) == 0x77u); ++restore_calls; } while (0)
#define FUN_SLEEP_IN_ISR() (mock_in_isr)
#include "fun_sleep.h"

int main(void) {
    fun_sleep_record *rec = FUN_SLEEP_RTC_RECORD;
    /* 1. 48-bit rollover in fun_sleep_wake_get(). */
    uint64_t entry = (UINT64_C(1) << 48) - 100u;
    rtc_now = 99u; /* next update latches 100 */
    find_reg(FUN_SLEEP_C3_TIME_LOW)->val = (uint32_t)entry;
    find_reg(FUN_SLEEP_C3_TIME_HIGH)->val = (uint32_t)(entry >> 32);
    find_reg(FUN_SLEEP_C3_RESET_STATE)->val = FUN_SLEEP_C3_RESET_DEEP_SLEEP;
    find_reg(FUN_SLEEP_C3_WAKEUP_CAUSE)->val = FUN_SLEEP_C3_TRIG_TIMER;
    memset(rec, 0, sizeof(*rec));
    rec->magic = FUN_SLEEP_RECORD_MAGIC;
    rec->cycles = 3u;
    rec->period_q19 = 10u << 19; /* 10 us/tick */
    rec->requested_lo = 2000u;
    rec->entry_lo = (uint32_t)entry;
    rec->entry_hi = (uint32_t)(entry >> 32);
    fun_sleep_record_seal(rec);

    fun_sleep_wake_info info;
    assert(fun_sleep_wake_get(&info) == FUN_RUNTIME_OK);
    assert(info.record_valid == 1);
    assert(info.cycles == 3u);
    assert(info.slept_us == 2000u); /* 200 ticks * 10 us */

    /* 2. fun_sleep_c3_rtc_read() re-triggers TIME_UPDATE when first latch matches before. */
    same_tick_updates = 2u;
    update_count = 0u;
    find_reg(FUN_SLEEP_C3_TIME_LOW)->val = 100u;
    rtc_now = 100u;
    uint64_t out = 0;
    assert(fun_sleep_c3_rtc_read(&out) == FUN_RUNTIME_OK);
    assert(out == 101u);
    assert(update_count == 3u);

    /* 3. fun_sleep_deep() refuses in ISR context. */
    fun_sleep_request req = { .timer_us = 10000u };
    mock_in_isr = 1;
    assert(fun_sleep_deep(&req, 0, 0, 0, 0, 0, 0) == FUN_RUNTIME_BUSY);
    mock_in_isr = 0;

    /* 4. fun_sleep_deep() preserves prior record if rtc_read times out before writing. */
    find_reg(FUN_SLEEP_C3_STORE6)->val = 0x11112222u;
    find_reg(FUN_SLEEP_C3_SLP_TIMER0)->val = 0x33334444u;
    find_reg(FUN_SLEEP_C3_SLP_REJECT_CONF)->val = 0x55556666u;
    find_reg(FUN_SLEEP_C3_STATE0)->val = 0x000000a0u;
    find_reg(FUN_SLEEP_C3_TIMG0_CAL)->val = 0x00000004u;
    find_reg(FUN_SLEEP_C3_TIMG0_CAL2)->val = 0x00000088u;
    rec->magic = FUN_SLEEP_RECORD_MAGIC;
    force_rtc_timeout = 1;
    save_calls = restore_calls = 0u;
    assert(fun_sleep_deep(&req, 0, 0, 0, 0, 0, 0) == FUN_RUNTIME_TIMEOUT);
    assert(save_calls == 1u && restore_calls == 1u);
    assert(rec->magic == FUN_SLEEP_RECORD_MAGIC);
    assert(find_reg(FUN_SLEEP_C3_STORE6)->val == 0x11112222u);
    assert(find_reg(FUN_SLEEP_C3_SLP_TIMER0)->val == 0x33334444u);
    assert(find_reg(FUN_SLEEP_C3_SLP_REJECT_CONF)->val == 0x55556666u);
    assert(find_reg(FUN_SLEEP_C3_STATE0)->val == 0x000000a0u);
    assert(find_reg(FUN_SLEEP_C3_TIMG0_CAL)->val == 0x00008004u); /* mock_read returns bit 15 ready */
    assert(find_reg(FUN_SLEEP_C3_TIMG0_CAL2)->val == 0x00000088u);

    /* 5. Rejected entry after writing record clears magic and restores regs. */
    force_rtc_timeout = 0;
    assert(fun_sleep_deep(&req, 0, 0, 0, 0, 0, 0) == FUN_SLEEP_REJECTED);
    assert(rec->magic == 0u);
    assert(find_reg(FUN_SLEEP_C3_STORE6)->val == 0x11112222u);
    assert(find_reg(FUN_SLEEP_C3_SLP_TIMER0)->val == 0x33334444u);
    assert(find_reg(FUN_SLEEP_C3_SLP_REJECT_CONF)->val == 0x55556666u);
    assert(find_reg(FUN_SLEEP_C3_STATE0)->val == 0x000000a0u);
    return 0;
}
"""


PSRAM_STUB_HEADER = r"""
#ifndef ESP32FUN_H
#define ESP32FUN_H
#include <stddef.h>
#include <stdint.h>
#define FUN_BIT(n) (UINT32_C(1) << (n))
extern uint32_t mock_psram_read(uint32_t addr);
extern void mock_psram_write(uint32_t addr, uint32_t val);
typedef struct { uint32_t addr; } mock_reg_ref;
#define FUN_REG(addr) (*mock_psram_reg_ptr(addr))
extern volatile uint32_t *mock_psram_reg_ptr(uint32_t addr);
#endif
"""

PSRAM_TEST = r"""
#include <assert.h>
#include <stdint.h>

#define ESP32FUN_ESP32S3 1

typedef struct { uint32_t addr, val; } reg_entry;
static reg_entry regs[64];
static unsigned reg_count;
static unsigned save_calls, restore_calls, wb_calls, inv_calls;
static uint32_t fake_id;

volatile uint32_t *mock_psram_reg_ptr(uint32_t addr) {
    for (unsigned i = 0; i < reg_count; ++i) {
        if (regs[i].addr == addr) return &regs[i].val;
    }
    assert(reg_count < 64u);
    regs[reg_count].addr = addr;
    regs[reg_count].val = 0;
    return &regs[reg_count++].val;
}

static uint32_t mock_efuse_spiconfig(void) { return 0u; }
static uint32_t mock_efuse_wp(void) { return 28u; }
static void mock_select_qio(uint8_t wp, uint32_t cfg) { (void)wp; (void)cfg; }
static void mock_set_op_mode(int spi, int mode) { (void)spi; (void)mode; }
static void mock_cmd_cfg(int spi, void *c) { (void)spi; (void)c; }
static void mock_cmd_start(int spi, uint8_t *rx, uint16_t rx_bytes, uint8_t cs, int a) {
    (void)spi; (void)cs; (void)a;
    if (rx && rx_bytes >= 3u) {
        rx[0] = (uint8_t)(fake_id & 0xffu);
        rx[1] = (uint8_t)((fake_id >> 8) & 0xffu);
        rx[2] = (uint8_t)((fake_id >> 16) & 0xffu);
    }
}
static void mock_wb(void) { ++wb_calls; }
static void mock_inv(void) { ++inv_calls; }

#define FUN_PSRAM_SAVE() (++save_calls, 0x55u)
#define FUN_PSRAM_RESTORE(t) do { assert((t) == 0x55u); ++restore_calls; } while (0)
#include "fun_psram.h"

/* Override ROM wrappers in a second test via fun_psram_set_divider directly. */
int main(void) {
    /* Verify core 1 parked check on SYSTEM_CORE_1_CONTROL_0 (0x600c0000). */
    *mock_psram_reg_ptr(0x600c0000u) = 2u; /* CLKGATE_EN=1, RUNSTALL=0, RESETING=0 => running */
    fun_psram p = { .initialized = 1, .divider = 4u };
    assert(fun_psram_set_divider(&p, 2u) == FUN_RUNTIME_BUSY);
    assert(save_calls == 1u && restore_calls == 1u);
    assert(p.divider == 4u);

    /* init also refuses while core 1 is running. */
    fun_psram p2 = {0};
    assert(fun_psram_init(&p2, 2u) == FUN_RUNTIME_BUSY);

    /* Suppress unused mock warnings */
    (void)mock_efuse_spiconfig; (void)mock_efuse_wp; (void)mock_select_qio;
    (void)mock_set_op_mode; (void)mock_cmd_cfg; (void)mock_cmd_start;
    (void)mock_wb; (void)mock_inv;
    return 0;
}
"""

PSRAM_ROLLBACK_TEST = r"""
#include <assert.h>
#include <stdint.h>

#define ESP32FUN_ESP32S3 1

typedef struct { uint32_t addr, val; } reg_entry;
static reg_entry regs[64];
static unsigned reg_count;
static uint32_t fake_id;

volatile uint32_t *mock_psram_reg_ptr(uint32_t addr) {
    for (unsigned i = 0; i < reg_count; ++i) {
        if (regs[i].addr == addr) return &regs[i].val;
    }
    assert(reg_count < 64u);
    regs[reg_count].addr = addr;
    regs[reg_count].val = 0;
    return &regs[reg_count++].val;
}

static uint32_t mock_efuse_spiconfig(void) { return 0u; }
static uint32_t mock_efuse_wp(void) { return 28u; }
static void mock_select_qio(uint8_t wp, uint32_t cfg) { (void)wp; (void)cfg; }
static void mock_set_op_mode(int spi, int mode) { (void)spi; (void)mode; }
static void mock_cmd_cfg(int spi, void *c) { (void)spi; (void)c; }
static void mock_cmd_start(int spi, uint8_t *rx, uint16_t rx_bytes, uint8_t cs, int a) {
    (void)spi; (void)cs; (void)a;
    if (rx && rx_bytes >= 3u) {
        rx[0] = (uint8_t)(fake_id & 0xffu);
        rx[1] = (uint8_t)((fake_id >> 8) & 0xffu);
        rx[2] = (uint8_t)((fake_id >> 16) & 0xffu);
    }
}

#include "targets/psram_esp32s3.h"

static uintptr_t mock_rom_lookup(uintptr_t address) {
    if (address == FUN_PSRAM_ROM_EFUSE_SPICONFIG) return (uintptr_t)mock_efuse_spiconfig;
    if (address == FUN_PSRAM_ROM_EFUSE_WP_PAD) return (uintptr_t)mock_efuse_wp;
    if (address == FUN_PSRAM_ROM_SELECT_QIO_PINS) return (uintptr_t)mock_select_qio;
    if (address == FUN_PSRAM_ROM_SPI_SET_OP_MODE) return (uintptr_t)mock_set_op_mode;
    if (address == FUN_PSRAM_ROM_SPI_CMD_CONFIG) return (uintptr_t)mock_cmd_cfg;
    if (address == FUN_PSRAM_ROM_SPI_CMD_START) return (uintptr_t)mock_cmd_start;
    return 0u;
}
#define FUN_PSRAM_SAVE() (0u)
#define FUN_PSRAM_RESTORE(t) ((void)(t))
#define FUN_PSRAM_ROM_(type, address) ((type)mock_rom_lookup(address))
#include "fun_psram.h"

int main(void) {
    /* Core 1 parked (reset + stalled). */
    *mock_psram_reg_ptr(0x600c0000u) = 5u;
    *mock_psram_reg_ptr(FUN_PSRAM_DCACHE_CTRL) = 0u;
    *mock_psram_reg_ptr(FUN_PSRAM_CS1_IOMUX) = 0x3000u;
    *mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_SMEM_AC) = 0x00000a50u;
    *mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_CORE_CLK_SEL) = 0x13u;
    *mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(1) + FUN_PSRAM_CORE_CLK_SEL) = 0x22u;
    *mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_SRAM_CLK) = 0x80000000u;
    *mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(1) + FUN_PSRAM_CLOCK) = 0x00010001u;

    /* Absent PSRAM (bad KGD byte). */
    fake_id = 0x0000ffffu;
    fun_psram p = {0};
    assert(fun_psram_init(&p, 2u) == FUN_PSRAM_ABSENT);
    assert(p.initialized == 0);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_CS1_IOMUX) == 0x3000u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_SMEM_AC) == 0x00000a50u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_CORE_CLK_SEL) == 0x13u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(1) + FUN_PSRAM_CORE_CLK_SEL) == 0x22u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_SRAM_CLK) == 0x80000000u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(1) + FUN_PSRAM_CLOCK) == 0x00010001u);

    /* Unsupported 8 MB size (valid KGD 0x5d, EID 0x26). */
    fake_id = 0x00265d0du;
    assert(fun_psram_init(&p, 2u) == FUN_RUNTIME_INVALID);
    assert(p.initialized == 0);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_CS1_IOMUX) == 0x3000u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(0) + FUN_PSRAM_SRAM_CLK) == 0x80000000u);
    assert(*mock_psram_reg_ptr(FUN_PSRAM_SPI_BASE(1) + FUN_PSRAM_CLOCK) == 0x00010001u);
    return 0;
}
"""


class WatchdogClocksSleepPsram(unittest.TestCase):
    def test_watchdog_p4_resets_and_arm_rollback(self):
        with tempfile.TemporaryDirectory() as td:
            _compile_and_run(Path(td), 'wdt_test', WATCHDOG_TEST, extra_args=('-DFUN_USE_WATCHDOG=1',))

    def test_watchdog_c3_clock_preflight_rollback(self):
        with tempfile.TemporaryDirectory() as td:
            _compile_and_run(Path(td), 'wdt_c3_rollback', WATCHDOG_C3_ROLLBACK_TEST, extra_args=('-DFUN_USE_WATCHDOG=1',))

    def test_c6_clock_120m_force_and_update(self):
        with tempfile.TemporaryDirectory() as td:
            _compile_and_run(Path(td), 'c6_clock_test', C6_CLOCK_TEST)

    def test_systimer_func_clk_sel_and_tear_retry(self):
        with tempfile.TemporaryDirectory() as td:
            _compile_and_run(Path(td), 'systimer_test', SYSTIMER_TEST)

    def test_c3_sleep_rollover_isr_and_rollback(self):
        with tempfile.TemporaryDirectory() as td:
            _compile_and_run(Path(td), 'sleep_test', SLEEP_TEST)

    def test_s3_psram_core1_guard_and_rollback(self):
        with tempfile.TemporaryDirectory() as td:
            folder = Path(td)
            (folder / 'esp32fun.h').write_text(PSRAM_STUB_HEADER, encoding='utf-8', newline='\n')
            shutil.copyfile(ESP32FUN / 'fun_psram.h', folder / 'fun_psram.h')
            _compile_and_run(folder, 'psram_test', PSRAM_TEST, extra_args=('-I', str(folder)))
            _compile_and_run(folder, 'psram_rollback', PSRAM_ROLLBACK_TEST, extra_args=('-I', str(folder)))


if __name__ == '__main__':
    unittest.main()

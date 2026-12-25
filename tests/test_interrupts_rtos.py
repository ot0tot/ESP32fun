"""Host-model C and target-assembly tests for RTOS and interrupt fixes (#7, #8)."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / "esp32fun"


def host_cc():
    compiler = os.environ.get("CC") or shutil.which("gcc")
    if not compiler:
        raise unittest.SkipTest("host GCC required")
    return compiler


def run_host_c(code, extra_flags=()):
    compiler = host_cc()
    with tempfile.TemporaryDirectory() as folder:
        src = Path(folder) / "test.c"
        exe = Path(folder) / ("test.exe" if os.name == "nt" else "test")
        src.write_text(code, encoding="utf-8", newline="\n")
        cmd = [
            compiler,
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-DFUN_RUNTIME_HOST_MODEL=1",
            "-DFUN_USE_INTERRUPTS=1",
            "-I",
            str(RUNTIME),
            *extra_flags,
            str(src),
            "-o",
            str(exe),
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        if proc.returncode != 0:
            raise AssertionError(f"gcc failed:\n{proc.stderr}")
        res = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
        return res.stdout


class InterruptDispatcherTests(unittest.TestCase):
    def test_plic_c6_threshold_full_8bit_and_settling(self):
        code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t regs_thresh, regs_clock, regs_enable, regs_type, regs_clear, regs_pending;
static uint32_t regs_matrix[128], regs_priority[32], regs_status[4];
static uint32_t fake_mie, fake_mstatus;
static uintptr_t fake_vector;
static unsigned status_reads;
static unsigned status_mode; /* 0: clear on read 1 then reassert; 1: always 1; 2: clear on read 5 */
static uint32_t active_source;
static unsigned handler_calls;
static uint32_t thresh_in_isr;
const uint32_t fun_irq_vector[32] = {0};

static uint32_t *reg_ptr(uint32_t a) {
    if (a == 0x20001090u) return &regs_thresh;
    if (a == 0x60010140u) return &regs_clock;
    if (a == 0x20001000u) return &regs_enable;
    if (a == 0x20001004u) return &regs_type;
    if (a == 0x20001008u) return &regs_clear;
    if (a == 0x2000100cu) return &regs_pending;
    if (a >= 0x60010000u && a < 0x60010000u + 4u * 77u) return &regs_matrix[(a - 0x60010000u) / 4u];
    if (a >= 0x20001010u && a < 0x20001090u) return &regs_priority[(a - 0x20001010u) / 4u];
    if (a >= 0x60010134u && a < 0x60010134u + 16u) return &regs_status[(a - 0x60010134u) / 4u];
    assert(0 && "unexpected register address");
    return &regs_pending;
}

static uint32_t mock_read(uint32_t a) {
    if (a >= 0x60010134u && a < 0x60010134u + 16u) {
        ++status_reads;
        uint32_t bit = UINT32_C(1) << (active_source % 32u);
        if (status_mode == 0) return status_reads == 1u ? 0u : bit;
        if (status_mode == 1) return bit;
        if (status_mode == 2) return status_reads == 5u ? 0u : bit;
    }
    return *reg_ptr(a);
}

static void mock_write(uint32_t a, uint32_t v) { *reg_ptr(a) = v; }

#define FUN_IRQ_READ(a) mock_read(a)
#define FUN_IRQ_WRITE(a, v) mock_write(a, v)
#define FUN_IRQ_VECTOR_GET() (fake_vector)
#define FUN_IRQ_VECTOR_SET(v) (fake_vector = (uintptr_t)(v))
#define FUN_IRQ_MIE_GET() (fake_mie)
#define FUN_IRQ_MIE_WRITE(v) (fake_mie = (uint32_t)(v))

#include "fun_interrupts.h"
fun_critical_token fun_irq_save(void) { uint32_t old = fake_mstatus; fake_mstatus = 0u; return old; }
void fun_irq_restore(fun_critical_token t) { fake_mstatus = (uint32_t)t; }
#include "fun_interrupts.c"

static void dummy_isr(void *ctx) { (void)ctx; thresh_in_isr = regs_thresh; ++handler_calls; }

int main(void) {
    /* Pre-seed upper nibble of 8-bit PLIC_MXINT_THRESH_REG. */
    regs_thresh = 0x10u;
    assert(fun_irq_init() == FUN_RUNTIME_OK);
    assert(regs_thresh == FUN_IRQ_IDLE_THRESHOLD);

    active_source = FUN_IRQ_TIMER_SOURCE;
    assert(fun_irq_bind(active_source, 5u, 3u, dummy_isr, 0, 0) == FUN_RUNTIME_OK);

    /* Case 1: clears on read 1, re-asserts on read 2..32. Must break at 1 and not fault. */
    status_reads = 0;
    status_mode = 0;
    regs_thresh = 0x51u; /* dirty upper nibble again */
    fun_irq_dispatch(0x80000005u);
    assert(status_reads == 1u);
    assert(thresh_in_isr == 4u); /* upper nibble cleared during dispatch */
    assert(regs_thresh == 0x51u); /* restored after dispatch */
    fun_irq_statistics st;
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == 0u);
    assert(regs_enable & (1u << 5));

    /* Case 2: clears on read 5. Must break at 5 and not fault. */
    status_reads = 0;
    status_mode = 2;
    fun_irq_dispatch(0x80000005u);
    assert(status_reads == 5u);
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == 0u);
    assert(regs_enable & (1u << 5));

    /* Case 3: stuck high for all 32 reads. Must fault and disable line. */
    status_reads = 0;
    status_mode = 1;
    fun_irq_dispatch(0x80000005u);
    assert(status_reads == 32u);
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == FUN_IRQ_FAULT_STUCK);
    assert(st.last_fault_line == 5u);
    assert(!(regs_enable & (1u << 5)));

    /* Deinit restores original threshold including bit 4. */
    assert(fun_irq_unbind(5u) == FUN_RUNTIME_OK);
    assert(fun_irq_deinit() == FUN_RUNTIME_OK);
    assert(regs_thresh == 0x10u);
    puts("OK");
    return 0;
}
"""
        out = run_host_c(code, ("-DESP32FUN_ESP32C6=1",))
        self.assertEqual(out.strip(), "OK")

    def test_intc_c3_threshold_stays_4bit(self):
        code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t regs_thresh, regs_clock, regs_enable, regs_type, regs_clear, regs_pending;
static uint32_t regs_matrix[64], regs_priority[32], regs_status[2];
static uint32_t fake_mstatus;
static uintptr_t fake_vector;
const uint32_t fun_irq_vector[32] = {0};

static uint32_t *reg_ptr(uint32_t a) {
    if (a == 0x600c2194u) return &regs_thresh;
    if (a == 0x600c2100u) return &regs_clock;
    if (a == 0x600c2104u) return &regs_enable;
    if (a == 0x600c2108u) return &regs_type;
    if (a == 0x600c210cu) return &regs_clear;
    if (a == 0x600c2110u) return &regs_pending;
    if (a >= 0x600c2000u && a < 0x600c2000u + 4u * 62u) return &regs_matrix[(a - 0x600c2000u) / 4u];
    if (a >= 0x600c2114u && a < 0x600c2194u) return &regs_priority[(a - 0x600c2114u) / 4u];
    if (a >= 0x600c20f8u && a < 0x600c2100u) return &regs_status[(a - 0x600c20f8u) / 4u];
    assert(0 && "unexpected register address");
    return &regs_pending;
}

#define FUN_IRQ_READ(a) (*reg_ptr(a))
#define FUN_IRQ_WRITE(a, v) (*reg_ptr(a) = (uint32_t)(v))
#define FUN_IRQ_VECTOR_GET() (fake_vector)
#define FUN_IRQ_VECTOR_SET(v) (fake_vector = (uintptr_t)(v))

#include "fun_interrupts.h"
fun_critical_token fun_irq_save(void) { uint32_t old = fake_mstatus; fake_mstatus = 0u; return old; }
void fun_irq_restore(fun_critical_token t) { fake_mstatus = (uint32_t)t; }
#include "fun_interrupts.c"

int main(void) {
    regs_thresh = 0xf0u;
    assert(fun_irq_init() == FUN_RUNTIME_OK);
    assert(regs_thresh == 0xf0u);
    assert(fun_irq_deinit() == FUN_RUNTIME_OK);
    puts("OK");
    return 0;
}
"""
        out = run_host_c(code, ("-DESP32FUN_ESP32C3=1",))
        self.assertEqual(out.strip(), "OK")

    def test_clic_ip_clear_semantics_and_settling(self):
        code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t clic_cfg, clic_thresh, clic_clock;
static uint32_t clic_ctrl[64], clic_matrix[84], clic_status[4];
static uint32_t fake_mstatus;
static uintptr_t fake_vector;
const uint32_t fun_irq_vector[32] = {0};
static unsigned ip_set_writes, ip_clear_writes, status_reads, status_mode;
static unsigned active_source;
const uint32_t fun_clic_vector[1] = {0};

static uint32_t *reg_ptr(uint32_t a) {
    if (a == 0x20800000u) return &clic_cfg;
    if (a == 0x60010170u) return &clic_clock;
    if (a >= 0x20801000u && a < 0x20801000u + 4u * 64u) return &clic_ctrl[(a - 0x20801000u) / 4u];
    if (a >= 0x60010000u && a < 0x60010000u + 4u * 84u) return &clic_matrix[(a - 0x60010000u) / 4u];
    if (a >= 0x60010150u && a < 0x60010160u) return &clic_status[(a - 0x60010150u) / 4u];
    assert(0 && "unexpected register address");
    return &clic_cfg;
}

static uint32_t mock_read(uint32_t a) {
    if (a >= 0x60010150u && a < 0x60010160u) {
        ++status_reads;
        uint32_t bit = UINT32_C(1) << (active_source % 32u);
        if (status_mode == 0) return status_reads == 1u ? 0u : bit;
        return bit;
    }
    return *reg_ptr(a);
}

static void mock_write(uint32_t a, uint32_t v) {
    if (a >= 0x20801000u && a < 0x20801000u + 4u * 64u) {
        unsigned idx = (a - 0x20801000u) / 4u;
        if (idx == 16u + 5u) {
            if (v & 1u) ++ip_set_writes;
            else ++ip_clear_writes;
        }
        /* Hardware model for standard CLIC: write 0 clears IP, write 1 sets IP. */
        clic_ctrl[idx] = v;
        return;
    }
    *reg_ptr(a) = v;
}

#define FUN_IRQ_READ(a) mock_read(a)
#define FUN_IRQ_WRITE(a, v) mock_write(a, v)
#define FUN_IRQ_VECTOR_GET() (fake_vector)
#define FUN_IRQ_VECTOR_SET(v) (fake_vector = (uintptr_t)(v))
#define FUN_IRQ_THRESHOLD_GET() (clic_thresh)
#define FUN_IRQ_THRESHOLD_SET(v) (clic_thresh = (uint32_t)(v))

#include "fun_interrupts.h"
fun_critical_token fun_irq_save(void) { uint32_t old = fake_mstatus; fake_mstatus = 0u; return old; }
void fun_irq_restore(fun_critical_token t) { fake_mstatus = (uint32_t)t; }
#include "fun_interrupts_clic.c"

static void dummy_isr(void *ctx) { (void)ctx; }

int main(void) {
    /* Pre-seed IP on line 5 before init. */
    clic_ctrl[16u + 5u] = CLIC_IP | CLIC_IE;
    assert(fun_irq_init() == FUN_RUNTIME_OK);
    assert((clic_ctrl[16u + 5u] & (CLIC_IP | CLIC_IE)) == 0u);
    assert(ip_set_writes == 0u);

    /* Edge-triggered bind/dispatch/unbind must never write 1 to CLIC_IP. */
    ip_set_writes = 0u;
    ip_clear_writes = 0u;
    assert(fun_irq_bind(FUN_IRQ_GPIO_SOURCE, 5u, 3u, dummy_isr, 0, FUN_IRQ_EDGE) == FUN_RUNTIME_OK);
    assert(ip_set_writes == 0u);
    assert((clic_ctrl[16u + 5u] & CLIC_IP) == 0u);
    assert((clic_ctrl[16u + 5u] & CLIC_IE) != 0u);

    /* Simulate a stale edge IP before dispatch; ack_edge must clear it to 0. */
    clic_ctrl[16u + 5u] |= CLIC_IP;
    fun_irq_dispatch(0x80000000u | (16u + 5u));
    assert(ip_set_writes == 0u);
    assert((clic_ctrl[16u + 5u] & CLIC_IP) == 0u);

    assert(fun_irq_unbind(5u) == FUN_RUNTIME_OK);
    assert(ip_set_writes == 0u);
    assert((clic_ctrl[16u + 5u] & CLIC_IP) == 0u);

    /* Level-triggered settling: transient re-assertion must not fault. */
    active_source = FUN_IRQ_TIMER_SOURCE;
    assert(fun_irq_bind(active_source, 5u, 3u, dummy_isr, 0, 0) == FUN_RUNTIME_OK);
    status_reads = 0;
    status_mode = 0;
    fun_irq_dispatch(0x80000000u | (16u + 5u));
    assert(status_reads == 1u);
    fun_irq_statistics st;
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == 0u);
    assert((clic_ctrl[16u + 5u] & CLIC_IE) != 0u);

    /* Level-triggered stuck high: faults after 32 reads and clears IE. */
    status_reads = 0;
    status_mode = 1;
    fun_irq_dispatch(0x80000000u | (16u + 5u));
    assert(status_reads == 32u);
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == FUN_IRQ_FAULT_STUCK);
    assert((clic_ctrl[16u + 5u] & CLIC_IE) == 0u);

    assert(fun_irq_unbind(5u) == FUN_RUNTIME_OK);
    assert(fun_irq_deinit() == FUN_RUNTIME_OK);
    assert((clic_ctrl[16u + 5u] & CLIC_IP) == 0u);
    puts("OK");
    return 0;
}
"""
        out = run_host_c(code, ("-DESP32FUN_ESP32C5=1",))
        self.assertEqual(out.strip(), "OK")

    def test_xtensa_settling_breaks_on_clear(self):
        code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t rom_enabled, rom_vpri, clock_reg, enabled_reg;
static uint32_t matrix_reg[99], table_reg[64], status_reg[4];
static uint32_t fake_ps, fake_vec;
static unsigned status_reads, status_mode, active_source;
void fun_irq_xtensa_entry(void *line) { (void)line; }

static uint32_t *reg_ptr(uint32_t a) {
    if (a == 0x600c219cu) return &clock_reg;
    if (a == 0x3fceffb8u) return &rom_enabled;
    if (a == 0x3fceffbcu) return &rom_vpri;
    if (a >= 0x600c2000u && a < 0x600c2000u + 4u * 99u) return &matrix_reg[(a - 0x600c2000u) / 4u];
    if (a >= 0x3fceff00u && a < 0x3fceff00u + 4u * 64u) return &table_reg[(a - 0x3fceff00u) / 4u];
    if (a >= 0x600c20f0u && a < 0x600c20f0u + 16u) return &status_reg[(a - 0x600c20f0u) / 4u];
    return &status_reg[0];
}

static uint32_t mock_read(uint32_t a) {
    if (a == 0x600c20f0u || a == 0x600c20f4u || a == 0x600c20f8u) {
        ++status_reads;
        uint32_t bit = UINT32_C(1) << (active_source % 32u);
        if (status_mode == 0) return status_reads == 1u ? 0u : bit;
        return bit;
    }
    return *reg_ptr(a);
}

#define FUN_IRQ_READ(a) mock_read(a)
#define FUN_IRQ_WRITE(a, v) (*reg_ptr(a) = (uint32_t)(v))
#define FUN_XTENSA_ATTACH(line, fn, arg) ((void)0, (rom_handler)0)
#define FUN_XTENSA_OFF(mask) (rom_enabled &= ~(uint32_t)(mask), enabled_reg &= ~(uint32_t)(mask))
#define FUN_XTENSA_ON(mask) (rom_enabled |= (uint32_t)(mask), enabled_reg |= (uint32_t)(mask))
#define FUN_XTENSA_ENABLED_GET() (enabled_reg)
#define FUN_XTENSA_ENABLED_SET(v) (enabled_reg = (uint32_t)(v))
#define FUN_XTENSA_CLEAR(line) ((void)(line))
#define FUN_XTENSA_VECTOR_GET() (fake_vec)
#define FUN_XTENSA_CORE_GET() (0u)

#include "fun_interrupts.h"
fun_critical_token fun_irq_save(void) { uint32_t old = fake_ps; fake_ps = 0u; return old; }
void fun_irq_restore(fun_critical_token t) { fake_ps = (uint32_t)t; }
#include "fun_interrupts_xtensa.c"

static void dummy_isr(void *ctx) { (void)ctx; }

int main(void) {
    fake_vec = FUN_IRQ_ROM_VECTORS;
    assert(fun_irq_init() == FUN_RUNTIME_OK);
    active_source = FUN_IRQ_TIMER_SOURCE;
    /* Find a level-1 level-triggered line. */
    unsigned line = 0;
    for (unsigned i = 0; i < 32; ++i) {
        if ((FUN_IRQ_LEVEL1_MASK & (1u << i)) && !(FUN_IRQ_EDGE_MASK & (1u << i))) {
            line = i;
            break;
        }
    }
    assert(fun_irq_bind(active_source, line, 1u, dummy_isr, 0, 0) == FUN_RUNTIME_OK);
    status_reads = 0;
    status_mode = 0;
    fun_irq_xtensa_dispatch((void *)(uintptr_t)line);
    assert(status_reads == 1u);
    fun_irq_statistics st;
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == 0u);
    assert(rom_enabled & (1u << line));

    status_reads = 0;
    status_mode = 1;
    fun_irq_xtensa_dispatch((void *)(uintptr_t)line);
    assert(status_reads == 32u);
    assert(fun_irq_statistics_get(&st) == FUN_RUNTIME_OK);
    assert(st.faults == FUN_IRQ_FAULT_STUCK);
    assert(!(rom_enabled & (1u << line)));
    puts("OK");
    return 0;
}
"""
        # Provide the exact S3 register addresses from runtime_esp32s3.h via a quick probe.
        s3 = (RUNTIME / "targets" / "runtime_esp32s3.h").read_text(encoding="utf-8")
        rom_en = re.search(r"#define FUN_IRQ_ROM_ENABLED\s+(0x[0-9a-fA-F]+u?)", s3).group(1)
        rom_vpri = re.search(r"#define FUN_IRQ_ROM_VPRI_ENABLED\s+(0x[0-9a-fA-F]+u?)", s3).group(1)
        rom_tbl = re.search(r"#define FUN_IRQ_ROM_TABLE\s+(0x[0-9a-fA-F]+u?)", s3).group(1)
        src_stat = re.search(r"#define FUN_IRQ_SOURCE_STATUS\s+(0x[0-9a-fA-F]+u?)", s3).group(1)
        matrix = re.search(r"#define FUN_IRQ_MATRIX\s+(0x[0-9a-fA-F]+u?)", s3).group(1)
        irq_clock = re.search(r"#define FUN_IRQ_CLOCK\s+(0x[0-9a-fA-F]+u?)", s3).group(1)
        code = (
            code.replace("0x600c219cu", irq_clock)
            .replace("0x3fceffb8u", rom_en)
            .replace("0x3fceffbcu", rom_vpri)
            .replace("0x3fceff00u", rom_tbl)
            .replace("0x600c20f0u", src_stat)
            .replace("0x600c20f4u", f"({src_stat} + 4u)")
            .replace("0x600c20f8u", f"({src_stat} + 8u)")
            .replace("0x600c2000u", matrix)
        )
        out = run_host_c(code, ("-DESP32FUN_ESP32S3=1",))
        self.assertEqual(out.strip(), "OK")


class TickStartClockGateTests(unittest.TestCase):
    def test_c5_shared_clock_reset_and_func_clock(self):
        code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "targets/rtos_tick_esp32c5.h"

#define FUN_RUNTIME_OK 0
#define FUN_RUNTIME_BUSY -1
#define FUN_RUNTIME_STATE -2
#define configTICK_RATE_HZ 1000u

static volatile uint32_t fake_mem[16];
static int gated_read_seen;
static uint32_t mem_index(uint32_t a) {
    if (a == FUN_RTOS_TICK_CLOCK) return 0;
    if (a == FUN_RTOS_TICK_FUNC_CLOCK) return 1;
    if (a == FUN_RTOS_TICK_CONF) {
        if (!(fake_mem[0] & FUN_RTOS_TICK_CLOCK_MASK) ||
            (fake_mem[0] & FUN_RTOS_TICK_RESET_MASK) ||
            !(fake_mem[1] & FUN_RTOS_TICK_FUNC_CLOCK_SET)) {
            gated_read_seen = 1;
        }
        return 2;
    }
    if (a == FUN_RTOS_TICK_TARGET0_CONF) return 3;
    if (a == FUN_RTOS_TICK_COMP0_LOAD) return 4;
    if (a == FUN_RTOS_TICK_INT_ENA) {
        if (!(fake_mem[0] & FUN_RTOS_TICK_CLOCK_MASK) ||
            (fake_mem[0] & FUN_RTOS_TICK_RESET_MASK) ||
            !(fake_mem[1] & FUN_RTOS_TICK_FUNC_CLOCK_SET)) {
            gated_read_seen = 1;
        }
        return 5;
    }
    if (a == FUN_RTOS_TICK_INT_CLR) return 6;
    assert(0);
    return 7;
}
#define FUN_RTOS_REG(a) (fake_mem[mem_index(a)])
#include "freertos_tick_port.h"

int main(void) {
    gated_read_seen = 0;
    fake_mem[0] = FUN_RTOS_TICK_RESET_MASK; /* clock off, reset asserted */
    fake_mem[1] = 0u;
    fake_mem[2] = 0u;
    fake_mem[5] = 0u;
    assert(fun_rtos_tick_start_() == FUN_RUNTIME_OK);
    assert(!gated_read_seen);
    assert((fake_mem[0] & FUN_RTOS_TICK_CLOCK_MASK) != 0u);
    assert((fake_mem[0] & FUN_RTOS_TICK_RESET_MASK) == 0u);
    assert((fake_mem[1] & FUN_RTOS_TICK_FUNC_CLOCK_SET) != 0u);
    assert((fake_mem[2] & FUN_RTOS_TICK_CONF_TARGET0_EN) != 0u);

    /* Clocked & busy -> BUSY with no state change. */
    gated_read_seen = 0;
    fake_mem[0] = FUN_RTOS_TICK_CLOCK_MASK;
    fake_mem[1] = FUN_RTOS_TICK_FUNC_CLOCK_SET;
    fake_mem[2] = FUN_RTOS_TICK_CONF_TARGET0_EN;
    fake_mem[5] = 0u;
    assert(fun_rtos_tick_start_() == FUN_RUNTIME_BUSY);
    assert(!gated_read_seen);
    assert(fake_mem[0] == FUN_RTOS_TICK_CLOCK_MASK);

    /* Clock gated & busy -> enables before reading, restores original state. */
    gated_read_seen = 0;
    fake_mem[0] = FUN_RTOS_TICK_RESET_MASK | 0x4u;
    fake_mem[1] = 0x100u;
    fake_mem[2] = FUN_RTOS_TICK_CONF_TARGET0_EN;
    fake_mem[5] = 0u;
    assert(fun_rtos_tick_start_() == FUN_RUNTIME_BUSY);
    assert(!gated_read_seen);
    assert(fake_mem[0] == (FUN_RTOS_TICK_RESET_MASK | 0x4u));
    assert(fake_mem[1] == 0x100u);

    /* Active clock with FUNC_CLOCK_CLEAR pre-set & busy -> leaves func clock untouched. */
    gated_read_seen = 0;
    fake_mem[0] = FUN_RTOS_TICK_CLOCK_MASK;
    fake_mem[1] = FUN_RTOS_TICK_FUNC_CLOCK_SET | FUN_RTOS_TICK_FUNC_CLOCK_CLEAR | 0x100u;
    fake_mem[2] = FUN_RTOS_TICK_CONF_TARGET0_EN;
    fake_mem[5] = 0u;
    assert(fun_rtos_tick_start_() == FUN_RUNTIME_BUSY);
    assert(!gated_read_seen);
    assert(fake_mem[0] == FUN_RTOS_TICK_CLOCK_MASK);
    assert(fake_mem[1] == (FUN_RTOS_TICK_FUNC_CLOCK_SET | FUN_RTOS_TICK_FUNC_CLOCK_CLEAR | 0x100u));

    /* Active clock with FUNC_CLOCK_CLEAR pre-set & free -> clears source select after busy check. */
    gated_read_seen = 0;
    fake_mem[0] = FUN_RTOS_TICK_CLOCK_MASK;
    fake_mem[1] = FUN_RTOS_TICK_FUNC_CLOCK_SET | FUN_RTOS_TICK_FUNC_CLOCK_CLEAR | 0x100u;
    fake_mem[2] = 0u;
    fake_mem[5] = 0u;
    assert(fun_rtos_tick_start_() == FUN_RUNTIME_OK);
    assert(!gated_read_seen);
    assert(fake_mem[0] == FUN_RTOS_TICK_CLOCK_MASK);
    assert(fake_mem[1] == (FUN_RTOS_TICK_FUNC_CLOCK_SET | 0x100u));
    assert((fake_mem[2] & FUN_RTOS_TICK_CONF_TARGET0_EN) != 0u);

    puts("OK");
    return 0;
}
"""
        out = run_host_c(code)
        self.assertEqual(out.strip(), "OK")

    def test_tick_port_enables_clocks_before_busy_read_on_all_branches(self):
        src = (RUNTIME / "freertos_tick_port.h").read_text(encoding="utf-8")
        # All three branches must gate busy reads behind saved_clock/saved_reset checks.
        self.assertEqual(src.count("int was_active ="), 3)
        self.assertEqual(src.count("fun_rtos_tick_clk_restore_(saved_clock, saved_reset)"), 3)
        self.assertNotIn("FUN_RTOS_TICK_INT_CLR_WRITE", src)


class AssemblyAndSourceChecks(unittest.TestCase):
    def test_freertos_xtensa_uses_per_level_excsave_and_rfi5(self):
        src = (RUNTIME / "freertos_xtensa.S").read_text(encoding="utf-8")
        for level in range(2, 8):
            offset = hex(0x180 + (level - 2) * 0x40)
            self.assertIn(f"vector {offset},fun_rtos_level{level},EXCSAVE{level}", src)
            self.assertIn(f"save_entry {level},EPC{level},EPS{level},EXCSAVE{level}", src)
        self.assertIn("wsr a2,EPC5", src)
        self.assertIn("wsr a2,EPS5", src)
        self.assertIn("wsr a1,EXCSAVE5", src)
        self.assertIn("rsr a0,EXCSAVE5", src)
        self.assertIn("rfi 5", src)
        self.assertNotIn("rfe\n", src)
        save_block = src.split("fun_rtos_save:")[1].split("fun_rtos_restore:")[0]
        for reg in ("EXCSAVE1", "EXCSAVE2", "EXCSAVE3"):
            self.assertNotIn(f"wsr a0,{reg}", save_block)
            self.assertNotIn(f"wsr a1,{reg}", save_block)
            self.assertNotIn(f"wsr a2,{reg}", save_block)
        port_h = (RUNTIME / "freertos_xtensa_port.h").read_text(encoding="utf-8")
        self.assertIn("!(frame[FUN_XT_PS / 4] & 15u)", port_h)

    def test_startup_xtensa_cpenable_guards(self):
        src = (RUNTIME / "startup_xtensa.S").read_text(encoding="utf-8")
        self.assertIn("#if defined(ESP32FUN_ESP32S3)", src)
        self.assertIn("movi a0, 9", src)
        self.assertIn("#elif defined(ESP32FUN_ESP32)", src)
        self.assertIn("movi a0, 1", src)
        code = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
        code = re.sub(r"//.*", "", code)
        self.assertNotIn("ESP32S2", code)

    def test_clic_vectors_check_mcause_before_sp(self):
        clic_s = (RUNTIME / "interrupt_clic.S").read_text(encoding="utf-8")
        vec_block = clic_s.split("fun_clic_vector:")[1].split("fun_clic_entry:")[0]
        self.assertIn("csrrw t0,mscratch,t0", vec_block)
        self.assertLess(vec_block.index("bltz t0,1f"), vec_block.index("j _trap"))
        self.assertNotIn("addi sp,sp", vec_block)

        rtos_h = (RUNTIME / "fun_freertos.h").read_text(encoding="utf-8")
        rtos_vec = rtos_h.split("fun_rtos_vector:")[1].split("fun_rtos_save:")[0]
        self.assertIn("csrrw t0,mscratch,t0", rtos_vec)
        self.assertLess(rtos_vec.index("csrr t0,mcause"), rtos_vec.index("addi sp,sp,-144"))

    def test_vportyield_guards_yield_counter(self):
        rtos_h = (RUNTIME / "fun_freertos.h").read_text(encoding="utf-8")
        body = rtos_h.split("void vPortYield(void)")[1].split("static void fun_rtos_yield_isr_")[0]
        self.assertLess(body.index("fun_irq_save()"), body.index("++fun_rtos_yields_"))
        self.assertLess(body.index("++fun_rtos_yields_"), body.index("fun_irq_restore("))


if __name__ == "__main__":
    unittest.main()

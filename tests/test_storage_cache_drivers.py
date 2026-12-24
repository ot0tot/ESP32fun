# SPDX-License-Identifier: MIT
"""Host C unit tests for Issues #9 and #12 (cache, crash, multicore, storage, heap, PWM)."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
INC = str(ROOT / 'esp32fun')


def _compile_and_run(name, source_code, extra_flags=()):
    compiler = os.environ.get('CC') or shutil.which('gcc')
    if not compiler:
        raise RuntimeError('host GCC required for storage/cache driver tests')
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        src = folder / f'{name}.c'
        exe = folder / (f'{name}.exe' if os.name == 'nt' else name)
        src.write_text(source_code, encoding='utf-8', newline='\n')
        cmd = [compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
               '-I', INC, *extra_flags, str(src), '-o', str(exe)]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            raise AssertionError(f'Compile failed for {name}:\n{res.stdout}\n{res.stderr}')
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
        if run.returncode != 0:
            raise AssertionError(f'Test {name} failed (rc={run.returncode}):\n{run.stdout}\n{run.stderr}')


class StorageCacheDriverTests(unittest.TestCase):
    def test_sd_soft_transport_clears_bulk_pointers(self):
        code = r'''
#include <assert.h>
#include <string.h>
#include <stdint.h>
#define FUN_BUS_H
typedef struct {
    unsigned clock, mosi, miso, select, mode;
    uint32_t half_period_us;
} fun_spi;
static inline int fun_spi_init(fun_spi *s) { (void)s; return 0; }
static inline uint8_t fun_spi_transfer(fun_spi *s, uint8_t out) { (void)s; return out; }
static inline void fun_digital_write(unsigned pin, int high) { (void)pin; (void)high; }
#include "fun_sd_spi.h"

int main(void)
{
    fun_sd_transport t;
    memset(&t, 0x55, sizeof(t));
    fun_sd_soft soft = { .bus = { 1, 2, 3, 4, 0, 0 }, .slow_half_us = 2, .fast_half_us = 1 };
    assert(fun_sd_soft_transport(&t, &soft) == 0);
    assert(t.context == &soft);
    assert(t.exchange != NULL);
    assert(t.select != NULL);
    assert(t.speed != NULL);
    assert(t.receive == NULL);
    assert(t.send == NULL);
    return 0;
}
'''
        _compile_and_run('sd_soft', code, ('-DFUN_RUNTIME_HOST_MODEL',))

    def test_block_window_readonly_and_ram_init(self):
        code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fun_block.h"

int main(void)
{
    static uint8_t storage[4 * FUN_BLOCK_SIZE];
    fun_block_ram ram;
    fun_block_device dev, ro_win, rw_win, ro_child;
    fun_block_window w_ro, w_rw, w_child;

    assert(fun_block_ram_init(&dev, &ram, storage, 0) == FUN_BLOCK_INVALID);
    assert(fun_block_ram_init(&dev, &ram, storage, 4) == FUN_BLOCK_OK);
    assert(dev.write != NULL);

    /* read_only=1 must leave out->write NULL. */
    assert(fun_block_window_init(&ro_win, &w_ro, &dev, 1, 2, 1) == FUN_BLOCK_OK);
    assert(ro_win.write == NULL);
    uint8_t buf[FUN_BLOCK_SIZE];
    memset(buf, 0xaa, sizeof(buf));
    assert(fun_block_write(&ro_win, 0, buf, 1) == FUN_BLOCK_READONLY);

    /* read_only=0 over writable parent stays writable. */
    assert(fun_block_window_init(&rw_win, &w_rw, &dev, 1, 2, 0) == FUN_BLOCK_OK);
    assert(rw_win.write != NULL);
    assert(fun_block_write(&rw_win, 0, buf, 1) == FUN_BLOCK_OK);

    /* read_only=0 over read-only parent must also have write == NULL. */
    assert(fun_block_window_init(&ro_child, &w_child, &ro_win, 0, 1, 0) == FUN_BLOCK_OK);
    assert(ro_child.write == NULL);
    return 0;
}
'''
        _compile_and_run('block_window', code, ('-DFUN_RUNTIME_HOST_MODEL',))

    def test_heap_free_neighbor_corruption_and_canary_requested(self):
        code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fun_memory.h"

int main(void)
{
    static uint8_t backing[1024] __attribute__((aligned(8)));
    fun_heap heap;
    void *a = NULL, *b = NULL, *c = NULL;
    size_t largest = 0;

    /* 1. Forward coalesce must validate successor block before relinking. */
    assert(fun_heap_init(&heap, backing, sizeof(backing), FUN_MEMORY_INTERNAL, FUN_HEAP_CANARY) == FUN_RUNTIME_OK);
    assert(fun_heap_alloc(&heap, 32, 8, &a) == FUN_RUNTIME_OK);
    assert(fun_heap_alloc(&heap, 32, 8, &b) == FUN_RUNTIME_OK);
    assert(fun_heap_alloc(&heap, 32, 8, &c) == FUN_RUNTIME_OK);
    assert(fun_heap_free(&heap, b) == FUN_RUNTIME_OK);

    /* Corrupt C's guard (two slots ahead of A when B is free). */
    fun_heap_block_ *blk_c = (fun_heap_block_ *)((uint8_t *)c - FUN_HEAP_HEADER_);
    uint32_t bad_guard = blk_c->guard ^ 0xdeadbeefu;
    blk_c->guard = bad_guard;

    assert(fun_heap_free(&heap, a) == FUN_RUNTIME_STATE);
    assert(heap.corrupt == 1);
    assert(blk_c->guard == bad_guard); /* must NOT have been re-sealed */

    /* 2. fun_heap_valid_ must subtract 4 canary bytes from usable limit. */
    assert(fun_heap_init(&heap, backing, sizeof(backing), FUN_MEMORY_INTERNAL, FUN_HEAP_CANARY) == FUN_RUNTIME_OK);
    assert(fun_heap_alloc(&heap, 16, 8, &a) == FUN_RUNTIME_OK);
    fun_heap_block_ *blk_a = (fun_heap_block_ *)((uint8_t *)a - FUN_HEAP_HEADER_);
    uint32_t size = blk_a->size & ~7u;
    /* Forge requested into the 4-byte canary tail and re-seal guard. */
    blk_a->requested = size - FUN_HEAP_HEADER_ - 1u;
    uint32_t off_a = (uint32_t)((uint8_t *)blk_a - backing);
    fun_heap_seal_(&heap, off_a);
    assert(fun_heap_valid_(&heap, off_a, 0) == 0);
    assert(fun_heap_check(&heap, &largest) == FUN_RUNTIME_STATE);
    assert(heap.corrupt == 1);
    return 0;
}
'''
        _compile_and_run('heap_guard', code, ('-DFUN_RUNTIME_HOST_MODEL',))

    def test_pwm_timer_uint64_truncation(self):
        code = r'''
#include <assert.h>
#include <stdint.h>
#define ESP32FUN_ESP32C3 1
#define FUN_TARGET_NAME "esp32c3"
#define FUN_ARCH_XTENSA 0
#define FUN_PWM_SUPPORTED 1
#define FUN_PWM_BITS 14u
#define FUN_PWM_CHANNELS 6u
#define FUN_PWM_DIV_MAX 0x3ffffu
#define FUN_PWM_DIV_SHIFT 4u
#define FUN_PWM_TIMER_GLOBAL 0u
#define FUN_PWM_TIMER_RESET 0u
#define FUN_PWM_TIMER_UPDATE 0u
#define FUN_PWM_CLOCK_SELECT_MASK 0u
#define FUN_PWM_CLOCK_SELECT 0u
#define FUN_PWM_CONF_CLOCK 0u
#define FUN_PWM_BUS_ENABLE 0u
#define FUN_PWM_BUS_RESET_MASK 0u
#define FUN_PWM_SIGNAL 0u
#define FUN_PWM_CHANNEL_STRIDE 0x14u
static uint32_t fake_reg;
static int reg_touched;
static inline volatile uint32_t *fake_reg_fn(uintptr_t a) { (void)a; reg_touched = 1; return &fake_reg; }
#define FUN_REG(a) (*fake_reg_fn(a))
#define FUN_BIT(n) (UINT32_C(1) << (n))
#define FUN_PWM_BUS_CLOCK 0u
#define FUN_PWM_BUS_RESET 0u
#define FUN_PWM_CONF 0u
#define FUN_PWM_TIMER_BASE 0u
#define FUN_PWM_CHANNEL_BASE 0u
#define FUN_GPIO_OUTPUT_SELECT(p) (*fake_reg_fn(p))
#define FUN_OUTPUT 1
static inline int fun_pin_mode(unsigned p, int m) { (void)p; (void)m; return 0; }
/* Choose source so divider64 = ((33554440 * 256) + 1) / 2 = 0x100000400,
 * which truncates to 0x400 (valid!) if cast to uint32_t before checking. */
#define FUN_PWM_SOURCE_HZ 33554440u
#define ESP32FUN_H
#include "fun_pwm.h"

int main(void)
{
    reg_touched = 0;
    assert(fun_pwm_timer(0, 1, 1) == -2);
    assert(reg_touched == 0);
    assert(fun_pwm_duty(NULL, 0, 0) == -1);
    assert(fun_pwm_bind(NULL) == -1);
    return 0;
}
'''
        _compile_and_run('pwm_overflow', code, ('-DFUN_RUNTIME_HOST_MODEL',))

    def test_retained_writeback_wraparound_irq_and_sync_ops(self):
        code = r'''
#include <assert.h>
#include <stdint.h>
#include "targets/boot_sram_p4.h"

static uint32_t reg_ctrl, reg_map, reg_addr, reg_size, reg_lock;
static int irq_depth, irq_save_calls, irq_restore_calls;
static int force_timeout;
static uint32_t ops_seen[4], maps_seen[4];
static int op_count;

static volatile uint32_t *mock_reg(uint32_t a)
{
    static uint32_t dummy;
    if (a == FUN_SRAM_CTRL) return &reg_ctrl;
    if (a == FUN_SRAM_MAP) return &reg_map;
    if (a == FUN_SRAM_ADDR) return &reg_addr;
    if (a == FUN_SRAM_SIZE) return &reg_size;
    if (a == FUN_SRAM_LOCK) return &reg_lock;
    return &dummy;
}
static void mock_write_ctrl(uint32_t v)
{
    reg_ctrl = v;
    uint32_t op = v & FUN_SRAM_OPS;
    if (op) {
        if (op_count < 4) { ops_seen[op_count] = op; maps_seen[op_count] = reg_map; }
        ++op_count;
        if (!force_timeout) reg_ctrl = (v & ~FUN_SRAM_OPS) | FUN_SRAM_DONE;
    }
}
static uint32_t mock_irq_save(void) { ++irq_save_calls; return (uint32_t)(irq_depth++); }
static void mock_irq_restore(uint32_t s) { ++irq_restore_calls; assert(irq_depth > 0); --irq_depth; (void)s; }

/* Intercept writes to FUN_SRAM_CTRL to emulate hardware DONE bit. */
struct ctrl_proxy { int dummy; };
#define FUN_RETAINED_REG_(a) (*mock_reg(a))
#define FUN_RETAINED_IRQ_SAVE_() mock_irq_save()
#define FUN_RETAINED_IRQ_RESTORE_(s) mock_irq_restore(s)
#define FUN_RETAINED_POLLS 16u
#define FUN_RETAINED_BARRIER_() do { if (reg_ctrl & FUN_SRAM_OPS) mock_write_ctrl(reg_ctrl); } while (0)
#include "fun_retained.h"

int main(void)
{
    /* 1. Wraparound must be rejected without touching registers or IRQs. */
    reg_ctrl = 0x00u; reg_map = 0xaa; reg_addr = 0x1111; reg_size = 0x2222; reg_lock = 0;
    assert(fun_retained_writeback((const void *)(uintptr_t)FUN_SRAM_BEGIN, UINT32_MAX) == FUN_RUNTIME_INVALID);
    assert(fun_retained_writeback((const void *)(uintptr_t)(FUN_SRAM_END - 4u), 8u) == FUN_RUNTIME_INVALID);
    assert(irq_save_calls == 0);
    assert(op_count == 0);

    /* 2. Out-of-range pointer is a no-op (0). */
    assert(fun_retained_writeback((const void *)(uintptr_t)(FUN_SRAM_BEGIN + FUN_SRAM_UNCACHED), 64u) == 0);
    assert(irq_save_calls == 0);

    /* 3. Busy lock returns FUN_RUNTIME_BUSY and restores IRQs. */
    reg_lock = 1u;
    assert(fun_retained_writeback((const void *)(uintptr_t)FUN_SRAM_BEGIN, 64u) == FUN_RUNTIME_BUSY);
    assert(irq_save_calls == 1 && irq_restore_calls == 1 && irq_depth == 0);
    reg_lock = 0u;

    /* 4. Normal writeback restores registers and IRQs. */
    op_count = 0;
    assert(fun_retained_writeback((const void *)(uintptr_t)(FUN_SRAM_BEGIN + 16u), 64u) == 0);
    assert(op_count == 1 && ops_seen[0] == FUN_SRAM_WRITEBACK && maps_seen[0] == FUN_SRAM_DATA_MAP);
    assert(reg_map == 0xaa && reg_addr == 0x1111 && reg_size == 0x2222);
    assert(irq_depth == 0);

    /* 5. writeback_invalidate runs WB then INV on data map. */
    op_count = 0;
    assert(fun_retained_writeback_invalidate((const void *)(uintptr_t)FUN_SRAM_BEGIN, 128u) == 0);
    assert(op_count == 2);
    assert(ops_seen[0] == FUN_SRAM_WRITEBACK && maps_seen[0] == FUN_SRAM_DATA_MAP);
    assert(ops_seen[1] == FUN_SRAM_INVALIDATE && maps_seen[1] == FUN_SRAM_DATA_MAP);
    assert(reg_map == 0xaa && reg_addr == 0x1111 && reg_size == 0x2222);

    /* 6. sync_icache runs data WB then inst INV. */
    op_count = 0;
    assert(fun_retained_sync_icache((const void *)(uintptr_t)FUN_SRAM_BEGIN, 4u) == 0);
    assert(op_count == 2);
    assert(ops_seen[0] == FUN_SRAM_WRITEBACK && maps_seen[0] == FUN_SRAM_DATA_MAP);
    assert(ops_seen[1] == FUN_SRAM_INVALIDATE && maps_seen[1] == FUN_SRAM_INST_MAP);
    assert(reg_map == 0xaa && reg_addr == 0x1111 && reg_size == 0x2222);

    /* 7. Timeout leaves sync regs un-restored, but still restores IRQs. */
    force_timeout = 1;
    op_count = 0;
    assert(fun_retained_writeback((const void *)(uintptr_t)FUN_SRAM_BEGIN, 64u) == FUN_RUNTIME_TIMEOUT);
    assert(reg_map == FUN_SRAM_DATA_MAP && reg_addr == FUN_SRAM_BEGIN && reg_size == FUN_SRAM_ALIGN);
    assert(irq_depth == 0);
    return 0;
}
'''
        _compile_and_run('retained_p4', code, ('-DESP32FUN_ESP32P4', '-DFUN_RUNTIME_HOST_MODEL'))

    def test_crash_error_propagation_and_exported_crc_collision(self):
        code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fun_runtime.h"

static int mock_wb_result;
static int mock_wb_calls;
#define FUN_RETAINED_H
static inline int fun_retained_writeback(const volatile void *data, uint32_t bytes)
{
    (void)data; (void)bytes;
    ++mock_wb_calls;
    return mock_wb_result;
}
#include "fun_crash.c"

static int fake_writer(void *user, const fun_crash_record *rec)
{
    (void)user; (void)rec;
    return 0;
}

int main(void)
{
    fun_crash_store store;
    memset(&store, 0, sizeof(store));
    fun_crash_input in = {
        .kind = FUN_CRASH_PANIC,
        .reset_class = FUN_RESET_WATCHDOG,
        .pc = 0x1111u,
        .build_id = "test-build"
    };

    /* 1. Writeback failure must propagate on write, clear, and persist. */
    mock_wb_result = FUN_RUNTIME_TIMEOUT;
    assert(fun_crash_record_write(&store, &in) == FUN_RUNTIME_TIMEOUT);
    assert(fun_crash_store_clear(&store) == FUN_RUNTIME_TIMEOUT);
    mock_wb_result = 0;
    assert(fun_crash_record_write(&store, &in) == FUN_RUNTIME_OK);
    mock_wb_result = FUN_RUNTIME_BUSY;
    assert(fun_crash_persist_pending(&store, fake_writer, NULL) == FUN_RUNTIME_BUSY);

    /* 2. Exported CRC must bind record.crc32, not just sequence. */
    mock_wb_result = 0;
    memset(&store, 0, sizeof(store));
    assert(fun_crash_record_write(&store, &in) == FUN_RUNTIME_OK);
    assert(fun_crash_has_pending(&store) == 1);
    assert(fun_crash_persist_pending(&store, fake_writer, NULL) == FUN_RUNTIME_OK);
    assert(fun_crash_has_pending(&store) == 0);

    /* Simulate SRAM corruption of both slots while exported_* survives. */
    memset(store.slots, 0, sizeof(store.slots));
    in.pc = 0x2222u;
    assert(fun_crash_record_write(&store, &in) == FUN_RUNTIME_OK);
    assert(store.slots[0].sequence == 1u);
    assert(fun_crash_has_pending(&store) == 1);
    return 0;
}
'''
        _compile_and_run('crash_store', code, ('-DFUN_RUNTIME_HOST_MODEL',))

    def test_multicore_host_model(self):
        code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fun_multicore.h"

static void dummy_worker(void *arg)
{
    fun_worker *w = (fun_worker *)arg;
    fun_worker_beat(w);
}

int main(void)
{
    fun_core_lock lock;
    assert(fun_core_lock_init(&lock) == FUN_RUNTIME_OK);
    fun_core_lock_take(&lock, 0);
    fun_core_lock_give(&lock, 0);

    uint32_t storage[4];
    fun_mailbox box;
    assert(fun_mailbox_init(&box, storage, sizeof(uint32_t), 4) == FUN_RUNTIME_OK);
    assert(fun_mailbox_count(&box) == 0);
    for (uint32_t i = 1; i <= 4; ++i)
        assert(fun_mailbox_send(&box, &i) == FUN_RUNTIME_OK);
    uint32_t extra = 99;
    assert(fun_mailbox_send(&box, &extra) == FUN_RUNTIME_FULL);
    for (uint32_t i = 1; i <= 4; ++i) {
        uint32_t out = 0;
        assert(fun_mailbox_receive(&box, &out) == FUN_RUNTIME_OK);
        assert(out == i);
    }
    uint32_t out = 0;
    assert(fun_mailbox_receive(&box, &out) == FUN_RUNTIME_EMPTY);

    /* Worker lifecycle and defensive NULL/underflow guards. */
    assert(fun_worker_check(NULL) == FUN_RUNTIME_INVALID);
    assert(fun_worker_stack_used(NULL) == 0u);
    assert(fun_worker_alive(NULL, 0, 100) == FUN_RUNTIME_INVALID);
    fun_worker w;
    memset(&w, 0, sizeof(w));
    static uint32_t stack[FUN_WORKER_MIN_STACK / 4u] __attribute__((aligned(16)));
    assert(fun_worker_prepare_(&w, dummy_worker, &w, stack, sizeof(stack)) == FUN_RUNTIME_OK);
    assert(fun_worker_check(&w) == FUN_RUNTIME_OK);
    fun_worker_run_(&w);
    assert(w.starts == 1u && w.returns == 1u && w.heartbeat == 1u && w.state == FUN_WORKER_RETURNED);

    /* Tiny stack_words must not underflow fun_worker_stack_used. */
    w.stack_words = 4u;
    assert(fun_worker_check(&w) == FUN_RUNTIME_INVALID);
    assert(fun_worker_stack_used(&w) == 0u);
    return 0;
}
'''
        _compile_and_run('multicore_host', code, ('-DFUN_RUNTIME_HOST_MODEL',))


if __name__ == '__main__':
    unittest.main()

"""Host regression tests for DMA/flash SRAM bounds, flash native, boot selector startup, settings failover, and OTA session safety."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
ESP32FUN = ROOT / "esp32fun"
TARGETS = ESP32FUN / "targets"


def find_cc():
    compiler = os.environ.get("CC") or shutil.which("gcc")
    if not compiler:
        raise RuntimeError("host gcc required")
    return compiler


def run_c_test(folder, name, code, extra_args=(), sources=()):
    source = folder / f"{name}.c"
    source.write_text(code, encoding="utf-8", newline="\n")
    ext = ".exe" if os.name == "nt" else ""
    exe = folder / f"{name}{ext}"
    cmd = [
        find_cc(), "-std=c11", "-Wall", "-Wextra", "-Wno-unused-function",
        "-static-libgcc",
        "-I", str(ESP32FUN), "-I", str(TARGETS),
        *extra_args, str(source), *[str(s) for s in sources], "-o", str(exe),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"Compile failed for {name}:\n{res.stderr}\n{res.stdout}")
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    return run.returncode, run.stdout, run.stderr


# Contiguous .data arena bracketed by real linker-symbol names for host tests.
ARENA_ASM = r'''
__asm__(
    ".data\n"
    ".balign 16\n"
    ".globl __fun_data_start\n__fun_data_start:\n"
    ".globl test_arena\ntest_arena:\n"
    ".space 2048\n"
    ".globl __noinit_end\n__noinit_end:\n"
    ".globl __stack_bottom\n__stack_bottom:\n"
    ".globl __stack_top\n__stack_top:\n"
    ".text\n"
);
extern unsigned char test_arena[2048];
'''

DMA_STUBS = r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define FUN_BIT(n) (1u << (n))
static unsigned fake_cpu_mhz = 160u;
static unsigned fake_cycle = 0u;
static inline unsigned fun_cpu_mhz(void) { return fake_cpu_mhz; }
static inline unsigned fun_cycle_count(void) { return ++fake_cycle; }
#define ESP32FUN_ESP32C3 1
#define FUN_ARCH_XTENSA 0
#define FUN_REG(a) fake_reg_slot
static volatile uint32_t fake_reg_slot;
#define FUN_GDMA_RAW 0x3fu
#define FUN_GDMA_ERRORS 0u
#define FUN_GDMA_TX_EOF FUN_BIT(0)
#define FUN_GDMA_RX_EOF FUN_BIT(1)
#define FUN_GDMA_OUT_PERIPHERAL fake_reg_slot
#define FUN_GDMA_OUT_LINK fake_reg_slot
#define FUN_GDMA_IN_PERIPHERAL fake_reg_slot
#define FUN_GDMA_IN_LINK fake_reg_slot
static inline void fun_dma_reset(void) {}
static inline int fun_dma_wait(unsigned wanted, unsigned timeout_us, unsigned flags) {
    (void)wanted; (void)timeout_us; (void)flags; return 0;
}
#define FUN_RMT_RX_CONF1 fake_reg_slot
#define FUN_RMT_REG(o) fake_reg_slot
#define FUN_ADC_REG(o) fake_reg_slot
#define FUN_GDMA_REG(o) fake_reg_slot
#define FUN_GPIO_BASE 0u
#define FUN_GPIO_OUTPUT_SELECT(p) fake_reg_slot
#define FUN_GPIO_ENABLE_FROM_REG 0u
#define FUN_OUTPUT 1
#define FUN_INPUT 0
static inline int fun_pin_mode(unsigned p, unsigned m) { (void)p; (void)m; return 0; }
static inline void fun_digital_write(unsigned p, unsigned v) { (void)p; (void)v; }
#define ESP32FUN_H
#define FUN_ASYNC_DMA_HOST_MODEL 1
#define FUN_DMA_HOST_FENCE 1
'''


class DmaBoundsAndOverlapTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_dma_ram_uses_linker_symbols(self):
        code = DMA_STUBS + ARENA_ASM + r'''
#include "fun_dma_buffer.h"
static _Alignas(16) unsigned char outside_buf[64];
int main(void) {
    int fails = 0;
#ifdef FUN_DMA_RAM_START
    printf("FAIL: FUN_DMA_RAM_START still defined (%#x)\n", (unsigned)FUN_DMA_RAM_START);
    fails++;
#endif
    if (!fun_dma_ram(test_arena, 16)) {
        printf("FAIL: linker-symbol DRAM buffer rejected\n");
        fails++;
    }
    if (fun_dma_ram(outside_buf, 16)) {
        printf("FAIL: buffer outside linker symbols accepted\n");
        fails++;
    }
    if (fun_dma_ram(test_arena + 1, 16)) {
        printf("FAIL: unaligned buffer accepted\n");
        fails++;
    }
    if (fun_dma_ram(test_arena + 2040, 16)) {
        printf("FAIL: buffer past __noinit_end accepted\n");
        fails++;
    }
    return fails ? 1 : 0;
}
'''
        rc, out, err = run_c_test(self.folder, "dma_sym", code)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")

    def test_async_dma_context_overlap_checks(self):
        code = DMA_STUBS + ARENA_ASM + r'''
#include "fun_dma_buffer.h"
#define FUN_UART1_REG(o) fake_reg_slot
#define FUN_UHCI_REG(o) fake_reg_slot
#define FUN_UART_DMA_ENGINE_ERRORS 0u
#define FUN_UART_DMA_ERRORS 0u
static inline unsigned fun_uart_dma_status(void) { return 0; }
static inline int fun_uart_dma_sync(void) { return 0; }
static inline void fun_uart_dma_start_receive(fun_dma_desc *d) { (void)d; }
#define FUN_UART_DMA_H
#include "fun_async_uart_dma.h"
#include "fun_async_adc_dma.h"
#include "fun_async_rmt_dma.h"

static _Alignas(16) unsigned char outside_buf[128];

int main(void) {
    int fails = 0;
    fun_async_uart_dma *u = (fun_async_uart_dma *)test_arena;
    /* RX overlapping tx_desc at offset 0 of u */
    memset(u, 0, sizeof(*u));
    u->rx = &u->tx_desc;
    u->rx_capacity = 12;
    if (fun_async_uart_dma_check_(u) != FUN_DMA_INVALID) {
        printf("FAIL: uart rx overlapping tx_desc was accepted\n");
        fails++;
    }
    /* RX overlapping control fields (tx/rx/received) */
    memset(u, 0, sizeof(*u));
    u->rx = (unsigned char *)u + offsetof(fun_async_uart_dma, tx);
    u->rx_capacity = 16;
    if (fun_async_uart_dma_check_(u) != FUN_DMA_INVALID) {
        printf("FAIL: uart rx overlapping control fields was accepted\n");
        fails++;
    }
    /* Valid non-overlapping RX and TX */
    memset(u, 0, sizeof(*u));
    u->rx = test_arena + 256;
    u->rx_capacity = 16;
    u->tx = test_arena + 320;
    u->tx_length = 8;
    if (fun_async_uart_dma_check_(u) != 0) {
        printf("FAIL: valid uart rx/tx rejected\n");
        fails++;
    }

    /* ADC: samples overlapping leading fields of fun_async_adc_dma */
    fun_async_adc_dma *a = (fun_async_adc_dma *)(test_arena + 64);
    fun_async_op op = {0};
    op.context = a;
    memset(a, 0, sizeof(*a));
    a->samples = (uint32_t *)a;
    a->count = 2;
    if (fun_async_adc_dma_start_(&op) != FUN_DMA_INVALID) {
        printf("FAIL: adc samples overlapping struct head was accepted\n");
        fails++;
    }
    /* ADC: context outside DMA RAM */
    fun_async_adc_dma *a_out = (fun_async_adc_dma *)outside_buf;
    a_out->samples = (uint32_t *)(test_arena + 512);
    a_out->count = 2;
    op.context = a_out;
    if (fun_async_adc_dma_start_(&op) != FUN_DMA_INVALID) {
        printf("FAIL: adc context outside DMA RAM was accepted\n");
        fails++;
    }

    /* RMT: symbols overlapping leading fields of fun_async_rmt_dma */
    fun_async_rmt_dma *r = (fun_async_rmt_dma *)(test_arena + 128);
    op.context = r;
    memset(r, 0, sizeof(*r));
    r->symbols = (uint32_t *)r;
    r->capacity = 2;
    if (fun_async_rmt_dma_start_(&op) != FUN_DMA_INVALID) {
        printf("FAIL: rmt symbols overlapping struct head was accepted\n");
        fails++;
    }
    /* RMT: context outside DMA RAM */
    fun_async_rmt_dma *r_out = (fun_async_rmt_dma *)outside_buf;
    r_out->symbols = (uint32_t *)(test_arena + 512);
    r_out->capacity = 2;
    op.context = r_out;
    if (fun_async_rmt_dma_start_(&op) != FUN_DMA_INVALID) {
        printf("FAIL: rmt context outside DMA RAM was accepted\n");
        fails++;
    }
    return fails ? 1 : 0;
}
'''
        rc, out, err = run_c_test(self.folder, "async_overlap", code)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")

    def test_uart_dma_send_validates_tx_descriptor(self):
        code = DMA_STUBS + ARENA_ASM + r'''
#define FUN_DMA_H
#include "fun_dma_buffer.h"
#include "fun_uart_dma.h"
int main(void) {
    /* Buffer is inside linker DRAM, but stack descriptor tx is NOT in __stack_bottom..__stack_top. */
    int rc = fun_uart_dma_send(test_arena, 8, 1000);
    if (rc != FUN_DMA_INVALID) {
        printf("FAIL: C3 fun_uart_dma_send accepted unchecked stack descriptor (rc=%d)\n", rc);
        return 1;
    }
    return 0;
}
'''
        rc, out, err = run_c_test(self.folder, "uart_send_c3", code)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")

    def test_uart_udma_esp32_send_validates_tx_descriptor(self):
        code = ARENA_ASM + r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#define ESP32FUN_ESP32 1
#define FUN_ARCH_XTENSA 1
#define FUN_DMA_HOST_FENCE 1
#define ESP32FUN_H
#define FUN_BIT(n) (1u << (n))
static volatile uint32_t fake_reg;
#define FUN_REG(a) fake_reg
#define FUN_GPIO_BASE 0u
#define FUN_GPIO_OUTPUT_SELECT(p) fake_reg
#define FUN_GPIO_ENABLE_FROM_REG 0u
#define FUN_OUTPUT 1
#define FUN_INPUT 0
static inline int fun_pin_mode(unsigned p, unsigned m) { (void)p; (void)m; return 0; }
static inline void fun_digital_write(unsigned p, unsigned v) { (void)p; (void)v; }
static inline unsigned fun_cpu_mhz(void) { return 240u; }
static unsigned fake_cyc;
static inline unsigned fun_cycle_count(void) { return ++fake_cyc; }
#define FUN_CLOCK_ESP32_H
#define FUN_ESP32_XTAL_MHZ 40u
static inline int fun_esp32_clock_sync(unsigned x) { (void)x; return 0; }
#include "fun_uart_udma_esp32.h"
int main(void) {
    int rc = fun_uart_dma_send(test_arena, 8, 1000);
    if (rc != FUN_DMA_INVALID) {
        printf("FAIL: ESP32 fun_uart_dma_send accepted unchecked stack descriptor (rc=%d)\n", rc);
        return 1;
    }
    return 0;
}
'''
        rc, out, err = run_c_test(self.folder, "uart_send_e32", code)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")


FLASH_HARNESS = ARENA_ASM + r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static uint32_t reg_spi1[256];
static uint32_t reg_spi0[64];
static uint32_t reg_icache, reg_dcache, reg_efuse_crypt, reg_efuse_secure;
static uint32_t reg_core1, reg_core1_clk, reg_ddr;
static uint32_t last_user_written;
static unsigned char sim_mfg = 0xefu;
static unsigned char sim_sr1 = 0x00u;
static unsigned char sim_wel = 0x00u;

static void sim_handle_cmd(void) {
    uint32_t user2 = reg_spi1[FUN_FLASH_USER2 / 4u];
    unsigned opcode = user2 & 0xffu;
    if (opcode == 0x05u) {
        reg_spi1[FUN_FLASH_DATA / 4u] = (uint32_t)(sim_sr1 | sim_wel);
    } else if (opcode == 0x06u) {
        sim_wel = 0x02u;
    } else if (opcode == 0x04u) {
        sim_wel = 0x00u;
    } else if (opcode == 0x9fu) {
        reg_spi1[FUN_FLASH_DATA / 4u] = (uint32_t)sim_mfg | (0x40u << 8) | (0x16u << 16);
    } else if (opcode == 0x5au) {
        uint32_t addr = reg_spi1[FUN_FLASH_ADDR / 4u];
#if FUN_FLASH_ADDR_MSB
        addr = (addr >> 8) & 0xffffffu;
#endif
        memset(&reg_spi1[FUN_FLASH_DATA / 4u], 0, 64);
        unsigned char *d = (unsigned char *)&reg_spi1[FUN_FLASH_DATA / 4u];
        if (addr == 0u) {
            d[0]='S'; d[1]='F'; d[2]='D'; d[3]='P';
            d[4]=0; d[5]=1; d[6]=0; d[7]=0xff;
            d[8]=0; d[9]=0; d[10]=1; d[11]=9;
            d[12]=0x30; d[13]=0; d[14]=0; d[15]=0xff;
        } else if (addr == 0x30u) {
            d[0]=0xe5; d[1]=0x20; d[2]=0xf1; d[3]=0xff;
            uint32_t bits_m1 = (1u << 25) - 1u; /* 4 MiB */
            memcpy(d + 4, &bits_m1, 4);
        }
    }
    reg_spi1[FUN_FLASH_CMD / 4u] = 0u;
}

static uint32_t fake_read(uint32_t a) {
    if (a >= FUN_FLASH_SPI1 && a < FUN_FLASH_SPI1 + sizeof(reg_spi1))
        return reg_spi1[(a - FUN_FLASH_SPI1) / 4u];
    if (a >= FUN_FLASH_SPI0 && a < FUN_FLASH_SPI0 + sizeof(reg_spi0))
        return reg_spi0[(a - FUN_FLASH_SPI0) / 4u];
#ifdef FUN_FLASH_ICACHE
    if (a == FUN_FLASH_ICACHE) return reg_icache;
#endif
#ifdef FUN_FLASH_DCACHE
    if (a == FUN_FLASH_DCACHE) return reg_dcache;
#endif
#ifdef FUN_FLASH_CORE1
    if (a == FUN_FLASH_CORE1) return reg_core1;
#endif
#ifdef FUN_FLASH_CORE1_CLK
    if (a == FUN_FLASH_CORE1_CLK) return reg_core1_clk;
#endif
#ifdef FUN_FLASH_DDR
    if (a == FUN_FLASH_DDR) return reg_ddr;
#endif
    if (a == FUN_FLASH_EFUSE_CRYPT) return reg_efuse_crypt;
    if (a == FUN_FLASH_EFUSE_SECURE) return reg_efuse_secure;
    return 0;
}

static void fake_write(uint32_t a, uint32_t v) {
    if (a >= FUN_FLASH_SPI1 && a < FUN_FLASH_SPI1 + sizeof(reg_spi1)) {
        reg_spi1[(a - FUN_FLASH_SPI1) / 4u] = v;
        if (a == FUN_FLASH_SPI1 + FUN_FLASH_USER)
            last_user_written = v;
        if (a == FUN_FLASH_SPI1 + FUN_FLASH_CMD && (v & FUN_FLASH_USR))
            sim_handle_cmd();
        return;
    }
    if (a >= FUN_FLASH_SPI0 && a < FUN_FLASH_SPI0 + sizeof(reg_spi0))
        reg_spi0[(a - FUN_FLASH_SPI0) / 4u] = v;
}

#define FUN_NATIVE_READ(a) fake_read((uint32_t)(a))
#define FUN_NATIVE_WRITE(a,v) fake_write((uint32_t)(a), (uint32_t)(v))
#define FUN_NATIVE_SAVE() ((uintptr_t)0)
#define FUN_NATIVE_RESTORE(t) ((void)(t))
#define FUN_NATIVE_BARRIER() ((void)0)
#define FUN_NATIVE_CODE_SAFE() (1)
'''


class FlashNativeTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def _run_flash_case(self, name, chip_define, body):
        code = (
            f"#define {chip_define} 1\n"
            '#include "targets/flash_native.h"\n'
            + FLASH_HARNESS
            + '#include "fun_flash_native.c"\n'
            + body
        )
        return run_c_test(self.folder, name, code)

    def test_buffer_safe_uses_linker_symbols_without_boot_manager(self):
        body = r'''
static unsigned char outside[64];
int main(void) {
    fun_flash_native *dev = (fun_flash_native *)test_arena;
    fun_flash_backend *bk = (fun_flash_backend *)(test_arena + 512);
    int r = fun_flash_native_open(dev, 0, 65536, bk);
    if (r != 0) {
        printf("FAIL: open failed with linker-symbol DRAM buffer (r=%d)\n", r);
        return 1;
    }
    uint32_t budget = 10000;
    fun_flash_geometry g;
    if ((r = bk->identify(bk->context, &g, &budget)) != 0) {
        printf("FAIL: identify failed (r=%d)\n", r);
        return 1;
    }
    if (bk->read(bk->context, 0x10000, outside, 4, &budget) != FUN_RUNTIME_INVALID) {
        printf("FAIL: read into buffer outside linker symbols was accepted\n");
        return 1;
    }
    return fun_flash_native_close(dev, 10000) ? 1 : 0;
}
'''
        rc, out, err = self._run_flash_case("flash_bufsafe", "ESP32FUN_ESP32C3", body)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")

    def test_esp32_spi_user_cs_mask(self):
        body = r'''
int main(void) {
    fun_flash_native *dev = (fun_flash_native *)test_arena;
    fun_flash_backend *bk = (fun_flash_backend *)(test_arena + 512);
    reg_spi1[FUN_FLASH_USER / 4u] = 0xf0u;
    int r = fun_flash_native_open(dev, 0, 65536, bk);
    if (r != 0) { printf("FAIL: open r=%d\n", r); return 1; }
    uint32_t budget = 10000;
    fun_flash_geometry g;
    if ((r = bk->identify(bk->context, &g, &budget)) != 0) { printf("FAIL: identify r=%d\n", r); return 1; }
    uint32_t cs_bits = last_user_written & 0xf0u;
    if (cs_bits != 0x30u) {
        printf("FAIL: ESP32 SPI_USER preserved %#x instead of 0x30\n", (unsigned)cs_bits);
        return 1;
    }
    return fun_flash_native_close(dev, 10000) ? 1 : 0;
}
'''
        rc, out, err = self._run_flash_case("flash_e32_user", "ESP32FUN_ESP32", body)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")

    def test_c3_spi_user_cs_mask(self):
        body = r'''
int main(void) {
    fun_flash_native *dev = (fun_flash_native *)test_arena;
    fun_flash_backend *bk = (fun_flash_backend *)(test_arena + 512);
    reg_spi1[FUN_FLASH_USER / 4u] = 0xf0u;
    int r = fun_flash_native_open(dev, 0, 65536, bk);
    if (r != 0) { printf("FAIL: open r=%d\n", r); return 1; }
    uint32_t budget = 10000;
    fun_flash_geometry g;
    if ((r = bk->identify(bk->context, &g, &budget)) != 0) { printf("FAIL: identify r=%d\n", r); return 1; }
    uint32_t cs_bits = last_user_written & 0xf0u;
    if (cs_bits != 0xc0u) {
        printf("FAIL: C3 SPI_USER preserved %#x instead of 0xc0\n", (unsigned)cs_bits);
        return 1;
    }
    return fun_flash_native_close(dev, 10000) ? 1 : 0;
}
'''
        rc, out, err = self._run_flash_case("flash_c3_user", "ESP32FUN_ESP32C3", body)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")

    def test_write_enable_macronix_issi_qe_bit(self):
        body = r'''
static int try_vendor(unsigned char mfg, unsigned char sr1) {
    fun_flash_native *dev = (fun_flash_native *)test_arena;
    fun_flash_backend *bk = (fun_flash_backend *)(test_arena + 512);
    sim_mfg = mfg; sim_sr1 = sr1; sim_wel = 0;
    memset(reg_spi1, 0, sizeof(reg_spi1));
    int r = fun_flash_native_open(dev, 0, 65536, bk);
    if (r) return -999;
    uint32_t budget = 10000;
    fun_flash_geometry g;
    r = bk->identify(bk->context, &g, &budget);
    if (r) { fun_flash_native_close(dev, 10000); return -998; }
    int er = bk->erase(bk->context, 0x10000, 4096, &budget);
    fun_flash_native_close(dev, 10000);
    return er;
}
int main(void) {
    int fails = 0, r;
    if ((r = try_vendor(0xc2u, 0x40u)) != 0) { printf("FAIL: Macronix QE=1 rejected (r=%d)\n", r); fails++; }
    if ((r = try_vendor(0x9du, 0x40u)) != 0) { printf("FAIL: ISSI QE=1 rejected (r=%d)\n", r); fails++; }
    if ((r = try_vendor(0xefu, 0x40u)) != FUN_FLASH_PROTECTED) { printf("FAIL: Winbond SEC=1 accepted (r=%d)\n", r); fails++; }
    if ((r = try_vendor(0xc2u, 0x44u)) != FUN_FLASH_PROTECTED) { printf("FAIL: Macronix QE+BP0 accepted (r=%d)\n", r); fails++; }
    if ((r = try_vendor(0x9du, 0x04u)) != FUN_FLASH_PROTECTED) { printf("FAIL: ISSI BP0 accepted (r=%d)\n", r); fails++; }
    return fails ? 1 : 0;
}
'''
        rc, out, err = self._run_flash_case("flash_qe", "ESP32FUN_ESP32C3", body)
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")


class BootSelectorStartupTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_prepare_flash_disables_rom_cache_all_targets(self):
        cases = [
            ("ESP32FUN_ESP32", True, "core1_clk"),
            ("ESP32FUN_ESP32S2", True, None),
            ("ESP32FUN_ESP32S3", True, "core1"),
            ("ESP32FUN_ESP32C2", False, None),
            ("ESP32FUN_ESP32C3", False, None),
        ]
        for chip_def, has_dcache, core1_kind in cases:
            with self.subTest(chip=chip_def):
                code = f'''
#define {chip_def} 1
#include <stdint.h>
#include <stdio.h>
#include "targets/flash_native.h"
static uint32_t ic, dc, spi0_cmd, spi1_cmd, crypt, sec, c1, c1_clk, ddr;
static int stick_ic, stick_dc;
static uint32_t rreg(uint32_t a) {{
    if (a == FUN_FLASH_SPI0 + FUN_FLASH_CMD) return spi0_cmd;
    if (a == FUN_FLASH_SPI1 + FUN_FLASH_CMD) return spi1_cmd;
    if (a == FUN_FLASH_EFUSE_CRYPT) return crypt;
    if (a == FUN_FLASH_EFUSE_SECURE) return sec;
    if (a == FUN_FLASH_ICACHE) return ic;
#ifdef FUN_FLASH_DCACHE
    if (a == FUN_FLASH_DCACHE) return dc;
#endif
#ifdef FUN_FLASH_CORE1
    if (a == FUN_FLASH_CORE1) return c1;
#endif
#ifdef FUN_FLASH_CORE1_CLK
    if (a == FUN_FLASH_CORE1_CLK) return c1_clk;
#endif
#ifdef FUN_FLASH_DDR
    if (a == FUN_FLASH_DDR) return ddr;
#endif
    return 0;
}}
static void wreg(uint32_t a, uint32_t v) {{
    if (a == FUN_FLASH_ICACHE && !stick_ic) ic = v;
#ifdef FUN_FLASH_DCACHE
    if (a == FUN_FLASH_DCACHE && !stick_dc) dc = v;
#endif
}}
#define FUN_SELECTOR_STARTUP_READ(a) rreg((uint32_t)(a))
#define FUN_SELECTOR_STARTUP_WRITE(a,v) wreg((uint32_t)(a), (uint32_t)(v))
#define FUN_SELECTOR_STARTUP_MEMORY_SAFE() (1)
#define FUN_SELECTOR_STARTUP_IRQ_ENABLED() (0)
#define FUN_SELECTOR_STARTUP_BARRIER() ((void)0)
#include "targets/boot_selector_startup.h"
int main(void) {{
    int fails = 0;
    ic = FUN_FLASH_CACHE_ENABLE_MASK | 0x20u;
    dc = FUN_FLASH_CACHE_ENABLE_MASK | 0x40u;
    if (fun_boot_selector_prepare_flash() != 0) {{ printf("FAIL: prepare returned nonzero\\n"); fails++; }}
    if (ic & FUN_FLASH_CACHE_ENABLE_MASK) {{ printf("FAIL: icache still enabled (%#x)\\n", (unsigned)ic); fails++; }}
    if ((ic & 0x20u) != 0x20u) {{ printf("FAIL: unrelated icache bits clobbered\\n"); fails++; }}
    if ({1 if has_dcache else 0}) {{
        if (dc & FUN_FLASH_CACHE_ENABLE_MASK) {{ printf("FAIL: dcache still enabled (%#x)\\n", (unsigned)dc); fails++; }}
        if ((dc & 0x40u) != 0x40u) {{ printf("FAIL: unrelated dcache bits clobbered\\n"); fails++; }}
    }}
    ic = FUN_FLASH_CACHE_ENABLE_MASK; stick_ic = 1;
    if (fun_boot_selector_prepare_flash() != FUN_RUNTIME_BUSY) {{ printf("FAIL: stuck icache not rejected\\n"); fails++; }}
    stick_ic = 0; ic = 0;
    if ({1 if core1_kind == "core1" else 0}) {{
        c1 = 2u; ic = FUN_FLASH_CACHE_ENABLE_MASK;
        if (fun_boot_selector_prepare_flash() != FUN_RUNTIME_BUSY) {{ printf("FAIL: active core1 not rejected\\n"); fails++; }}
        if (!(ic & FUN_FLASH_CACHE_ENABLE_MASK)) {{ printf("FAIL: cache disabled while core1 active\\n"); fails++; }}
        c1 = 0;
    }}
    if ({1 if core1_kind == "core1_clk" else 0}) {{
        c1_clk = 1u; ic = FUN_FLASH_CACHE_ENABLE_MASK;
        if (fun_boot_selector_prepare_flash() != FUN_RUNTIME_BUSY) {{ printf("FAIL: core1 clk enabled not rejected\\n"); fails++; }}
        if (!(ic & FUN_FLASH_CACHE_ENABLE_MASK)) {{ printf("FAIL: cache disabled while core1 clk enabled\\n"); fails++; }}
        c1_clk = 0;
    }}
    return fails ? 1 : 0;
}}
'''
                rc, out, err = run_c_test(self.folder, f"prep_{chip_def}", code)
                self.assertEqual(rc, 0, f"{chip_def}: stdout={out} stderr={err}")


class SettingsFailoverTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_dual_bank_mount_failover(self):
        code = r'''
#include <stdio.h>
#include <string.h>
#include "fun_settings.h"
static uint8_t mem[16384];
static int sim_id(void *c, fun_flash_geometry *g, uint32_t *b) {
    (void)c; (void)b;
    *g = (fun_flash_geometry){0xef4016u, sizeof(mem), 256, 4096, 1, 1, 0, 0};
    return 0;
}
static int sim_rd(void *c, uint32_t a, void *d, uint32_t n, uint32_t *b) {
    (void)c; (void)b; memcpy(d, mem + a, n); return 0;
}
static int sim_wr(void *c, uint32_t a, const void *d, uint32_t n, uint32_t *b) {
    (void)c; (void)b;
    const uint8_t *s = d;
    for (uint32_t i = 0; i < n; ++i) mem[a + i] &= s[i];
    return 0;
}
static int sim_er(void *c, uint32_t a, uint32_t n, uint32_t *b) {
    (void)c; (void)b; memset(mem + a, 0xff, n); return 0;
}
static int sim_sy(void *c, uint32_t *b) { (void)c; (void)b; return 0; }
static int sim_isr(void *c) { (void)c; return 0; }

static int setup_flash(fun_flash *f) {
    fun_flash_backend bk = {sim_id, sim_rd, sim_wr, sim_er, sim_sy, sim_isr, 0};
    fun_flash_partition parts[1] = {{"cfg", 0, sizeof(mem), FUN_FLASH_SETTINGS, FUN_FLASH_WRITABLE, 64}};
    return fun_flash_init(f, &bk, 0, FUN_FLASH_LAYOUT_VERSION, sizeof(mem), parts, 1, 10000);
}

int main(void) {
    int fails = 0;
    memset(mem, 0xff, sizeof(mem));
    fun_flash f = {0};
    int r = setup_flash(&f);
    if (r) { printf("FAIL: flash_init r=%d\n", r); return 1; }
    fun_settings s = {0};
    fun_settings_entry entries[8];
    if (fun_settings_init(&s, &f, 0, entries, 8)) { printf("FAIL: init\n"); return 1; }
    if (fun_settings_format(&s, 1, 10000)) { printf("FAIL: format\n"); return 1; }
    const char *k = "foo", *v1 = "one", *v2 = "two";
    if (fun_settings_put(&s, k, 3, v1, 3, 10000)) { printf("FAIL: put1\n"); return 1; }
    if (fun_settings_compact(&s, 10000)) { printf("FAIL: compact\n"); return 1; }
    if (fun_settings_put(&s, k, 3, v2, 3, 10000)) { printf("FAIL: put2\n"); return 1; }

    /* Corrupt obsolete bank 0 header CRC while keeping [0]==0 and [32]==0xffffffff */
    uint8_t saved_bank0[36];
    memcpy(saved_bank0, mem, 36);
    mem[28] ^= 0x01u;
    r = fun_settings_mount(&s, 1, 10000);
    if (r != 0) {
        printf("FAIL: corrupt obsolete bank 0 broke healthy bank 1 (rc=%d)\n", r);
        fails++;
    } else {
        char out[16] = {0}; uint32_t out_len = 0;
        if (fun_settings_get(&s, k, 3, out, sizeof(out), &out_len, 10000) || out_len != 3 || memcmp(out, v2, 3)) {
            printf("FAIL: did not read bank 1 value\n"); fails++;
        }
    }

    /* Corrupt obsolete bank 0 version field */
    memcpy(mem, saved_bank0, 36);
    mem[8] ^= 0x02u;
    if ((r = fun_settings_mount(&s, 1, 10000)) != 0) {
        printf("FAIL: bad version in obsolete bank 0 broke healthy bank 1 (rc=%d)\n", r);
        fails++;
    }

    /* Corrupt both banks: must return FUN_SETTINGS_CORRUPT */
    memcpy(mem, saved_bank0, 36);
    mem[28] ^= 0x01u;
    mem[8192 + 28] ^= 0x01u;
    if ((r = fun_settings_mount(&s, 1, 10000)) != FUN_SETTINGS_CORRUPT) {
        printf("FAIL: both corrupt returned %d instead of FUN_SETTINGS_CORRUPT\n", r);
        fails++;
    }

    /* Both banks empty: must return FUN_RUNTIME_EMPTY */
    memset(mem, 0xff, sizeof(mem));
    if ((r = fun_settings_mount(&s, 1, 10000)) != FUN_RUNTIME_EMPTY) {
        printf("FAIL: empty returned %d instead of FUN_RUNTIME_EMPTY\n", r);
        fails++;
    }
    return fails ? 1 : 0;
}
'''
        rc, out, err = run_c_test(
            self.folder, "settings_failover", code,
            sources=[ESP32FUN / "fun_flash.c", ESP32FUN / "fun_settings.c"],
        )
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")


class OtaSessionSafetyTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_ota_stray_packets_abort_dos_and_recovery(self):
        code = r'''
#include <stdio.h>
#include <string.h>
#include "fun_ota.h"
#include "fun_flash_layouts.h"

#define SIM_FLASH_SIZE (2u * 1024u * 1024u)
static uint8_t flash_mem[SIM_FLASH_SIZE];
static int inject_read_fail;
static int sim_erase_count;

static int sim_id(void *c, fun_flash_geometry *g, uint32_t *b) {
    (void)c; (void)b;
    *g = (fun_flash_geometry){0xef4015u, SIM_FLASH_SIZE, 256, 4096, 1, 1, 0, 65536};
    return 0;
}
static int sim_rd(void *c, uint32_t a, void *d, uint32_t n, uint32_t *b) {
    (void)c; (void)b;
    if (inject_read_fail) return FUN_FLASH_IO;
    memcpy(d, flash_mem + a, n);
    return 0;
}
static int sim_wr(void *c, uint32_t a, const void *d, uint32_t n, uint32_t *b) {
    (void)c; (void)b;
    const uint8_t *s = d;
    for (uint32_t i = 0; i < n; ++i) flash_mem[a + i] &= s[i];
    return 0;
}
static int sim_er(void *c, uint32_t a, uint32_t n, uint32_t *b) {
    (void)c; (void)b;
    ++sim_erase_count;
    memset(flash_mem + a, 0xff, n);
    return 0;
}
static int sim_sy(void *c, uint32_t *b) { (void)c; (void)b; return 0; }
static int sim_isr(void *c) { (void)c; return 0; }
static int sim_protect(void *c, const fun_flash_exclusion *r, uint32_t n) {
    (void)c; (void)r; (void)n; return 0;
}

static int send_pkt(fun_ota_session *ota, uint8_t op, uint8_t flags, uint8_t slot,
                    uint32_t sid, uint32_t seq, uint32_t off,
                    const void *payload, uint16_t plen, fun_ota_reply *rep) {
    uint8_t pkt[FUN_OTA_MAX_PACKET], reply[FUN_OTA_REPLY_BYTES];
    int n = fun_ota_encode_request(op, flags, slot, sid, seq, off, payload, plen, pkt, sizeof(pkt));
    if (n < 0) return n;
    size_t rlen = 0; uint32_t budget = 500000;
    int rc = fun_ota_handle_packet(ota, pkt, (size_t)n, reply, sizeof(reply), &rlen, &budget);
    if (rlen == FUN_OTA_REPLY_BYTES) fun_ota_decode_reply(reply, rlen, rep);
    return rc;
}

int main(void) {
    int fails = 0;
    memset(flash_mem, 0xff, sizeof(flash_mem));
    static fun_boot_key keys[1];
    memset(keys, 0, sizeof(keys));
    keys[0].public_key[0] = 1u;
    fun_boot_image_key_id(keys[0].public_key, keys[0].id);
    static const fun_boot_region regions[1] = {{0x40380000u, 0x40380000u, 0x30000u, FUN_BOOT_EXECUTE}};
    static const fun_boot_exclusion excl[1] = {{0x403c0000u, 0x10000u}};
    const fun_flash_layout *lay = fun_flash_reference_layout(SIM_FLASH_SIZE);
    fun_boot_image_policy policy = {0};
    policy.chip_id = 5;
    policy.max_image_bytes = lay->partitions[1].size;
    policy.minimum_version = 1;
    policy.maximum_version = 10;
    policy.trial_group = 1;
    policy.trial_input_hz = 40000000u;
    policy.trial_timeout_us = 1000000u;
    policy.memory_id[0] = 0x5au;
    policy.regions = regions;
    policy.region_count = 1;
    policy.excluded = excl;
    policy.excluded_count = 1;
    policy.keys = keys;
    policy.key_count = 1;

    fun_flash_backend bk = {sim_id, sim_rd, sim_wr, sim_er, sim_sy, sim_isr, 0};
    fun_boot_update eng = {0};
    uint32_t budget = 500000;
    int r = fun_boot_update_init(&eng, &bk, sim_protect, SIM_FLASH_SIZE, &policy, 3, 64, 64, &budget);
    if (r != FUN_BOOT_META_EMPTY && r != 0) { printf("FAIL: eng init r=%d\n", r); return 1; }

    fun_ota_session ota = {0};
    if (fun_ota_init(&ota, &eng, 256, 4)) { printf("FAIL: ota init\n"); return 1; }

    fun_ota_reply rep;
    r = send_pkt(&ota, FUN_OTA_OP_BEGIN, FUN_OTA_FLAG_FACTORY, 0, 0x1111u, 1, 1024u, 0, 0, &rep);
    if (r != 0) { printf("FAIL: begin1 r=%d\n", r); return 1; }
    int erases_before = sim_erase_count;

    uint8_t chunk[256]; memset(chunk, 0xaa, sizeof(chunk));
    for (int i = 0; i < 10; ++i) {
        r = send_pkt(&ota, FUN_OTA_OP_CHUNK, 0, 0, 0x9999u, 100 + i, 0, chunk, 256, &rep);
        if (r != FUN_OTA_BAD_SESSION) { printf("FAIL: wrong-session chunk returned %d\n", r); fails++; }
    }
    for (int i = 0; i < 10; ++i) {
        uint8_t junk[32] = {'B','A','D','!',1,2,3,4};
        uint8_t reply[FUN_OTA_REPLY_BYTES]; size_t rlen = 0; uint32_t b = 10000;
        r = fun_ota_handle_packet(&ota, junk, sizeof(junk), reply, sizeof(reply), &rlen, &b);
        if (r != FUN_OTA_BAD_FRAME) { printf("FAIL: bad frame returned %d\n", r); fails++; }
        uint8_t badcrc[FUN_OTA_MAX_PACKET];
        int n = fun_ota_encode_request(FUN_OTA_OP_CHUNK, 0, 0, 0x1111u, 2, 0, chunk, 256, badcrc, sizeof(badcrc));
        badcrc[n - 1] ^= 0xffu;
        r = fun_ota_handle_packet(&ota, badcrc, (size_t)n, reply, sizeof(reply), &rlen, &b);
        if (r != FUN_BOOT_CHUNK_CRC) { printf("FAIL: bad crc returned %d\n", r); fails++; }
    }
    r = send_pkt(&ota, FUN_OTA_OP_BEGIN, FUN_OTA_FLAG_FACTORY | FUN_OTA_FLAG_FORCE_RESTART, 0, 0x2222u, 2, 1024u, 0, 0, &rep);
    if (r != FUN_OTA_BAD_SESSION || sim_erase_count != erases_before || !ota.session_active) {
        printf("FAIL: foreign FORCE_RESTART disrupted session (r=%d erases=%d->%d active=%u)\n",
               r, erases_before, sim_erase_count, (unsigned)ota.session_active);
        fails++;
    }
    r = send_pkt(&ota, FUN_OTA_OP_ABORT, 0, 0, 0u, 3, 0, 0, 0, &rep);
    if (r != FUN_OTA_BAD_SESSION || !ota.session_active) {
        printf("FAIL: OP_ABORT with session_id=0 killed active session (r=%d active=%u)\n",
               r, (unsigned)ota.session_active);
        fails++;
    }
    for (uint32_t off = 0; off < 1024u; off += 256u) {
        r = send_pkt(&ota, FUN_OTA_OP_CHUNK, 0, 0, 0x1111u, 10 + off, off, chunk, 256, &rep);
        if (r != 0) { printf("FAIL: chunk at %u failed (r=%d)\n", (unsigned)off, r); fails++; }
    }
    r = send_pkt(&ota, FUN_OTA_OP_FINISH, 0, 0, 0x1111u, 20, 0, 0, 0, &rep);
    if (r == 0) { printf("FAIL: unsigned image accepted!\n"); fails++; }
    r = send_pkt(&ota, FUN_OTA_OP_BEGIN, FUN_OTA_FLAG_FACTORY, 0, 0x3333u, 1, 1024u, 0, 0, &rep);
    if (r != 0) {
        printf("FAIL: OP_BEGIN after failed OP_FINISH wedged (r=%d)\n", r);
        fails++;
    }
    inject_read_fail = 1;
    r = send_pkt(&ota, FUN_OTA_OP_CHUNK, 0, 0, 0x3333u, 2, 0, chunk, 256, &rep);
    inject_read_fail = 0;
    if (ota.session_active) {
        printf("FAIL: ota.session_active stayed 1 after write quarantine\n");
        fails++;
    }
    r = send_pkt(&ota, FUN_OTA_OP_BEGIN, FUN_OTA_FLAG_FACTORY, 0, 0x4444u, 1, 1024u, 0, 0, &rep);
    if (r != 0) { printf("FAIL: OP_BEGIN after write quarantine failed (r=%d)\n", r); fails++; }
    r = send_pkt(&ota, FUN_OTA_OP_BEGIN, FUN_OTA_FLAG_FACTORY | FUN_OTA_FLAG_FORCE_RESTART, 0, 0x4444u, 2, 1024u, 0, 0, &rep);
    if (r != 0) { printf("FAIL: matching FORCE_RESTART failed (r=%d)\n", r); fails++; }
    return fails ? 1 : 0;
}
'''
        rc, out, err = run_c_test(
            self.folder, "ota_safety", code,
            sources=[
                ESP32FUN / "fun_ota.c",
                ESP32FUN / "fun_boot_update.c",
                ESP32FUN / "fun_boot_manager.c",
                ESP32FUN / "fun_boot_metadata.c",
                ESP32FUN / "fun_boot_image.c",
                ESP32FUN / "fun_flash_layouts.c",
                ESP32FUN / "third_party" / "monocypher" / "monocypher.c",
                ESP32FUN / "third_party" / "monocypher" / "monocypher-ed25519.c",
            ],
        )
        self.assertEqual(rc, 0, f"stdout={out} stderr={err}")


if __name__ == "__main__":
    unittest.main()

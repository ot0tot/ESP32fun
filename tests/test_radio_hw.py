"""Compile and exercise radio hardware backend fixes on the host with GCC."""
import ctypes
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def _compile_dll(folder: Path, name: str, c_source: str, extra_inc: Path = None) -> ctypes.CDLL:
    compiler = os.environ.get('CC') or shutil.which('gcc')
    if not compiler:
        raise RuntimeError('host GCC required for radio hardware tests')
    src = folder / f'{name}.c'
    src.write_text(c_source, encoding='utf-8', newline='\n')
    lib = folder / (f'{name}.dll' if os.name == 'nt' else f'{name}.so')
    inc_flags = []
    if extra_inc:
        inc_flags += ['-I', str(extra_inc)]
    inc_flags += ['-I', str(ROOT / 'esp32fun')]
    proc = subprocess.run(
        [compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', '-shared',
         '-fPIC', '-static-libgcc', *inc_flags,
         str(src), '-o', str(lib)],
        capture_output=True, text=True,
    )
    if proc.returncode != 0:
        raise RuntimeError(f'Compile failed for {name}:\n{proc.stdout}\n{proc.stderr}')
    return ctypes.CDLL(str(lib))


def _free_dll(dll: ctypes.CDLL) -> None:
    if os.name == 'nt':
        ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(dll._handle))


class RadioHwTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.temp.name)
        cls.dlls = []
        (cls.folder / 'esp32fun.h').write_text(
            '#include <stdint.h>\n'
            'static inline void Delay_Us(uint32_t us){(void)us;}\n'
            'static inline uint32_t fun_cycle_count(void){return 0u;}\n'
            'static inline uint32_t fun_cpu_mhz(void){return 80u;}\n'
            'static inline void fun_rom_set_cpu_mhz(uint32_t mhz){(void)mhz;}\n',
            encoding='utf-8', newline='\n')
        (cls.folder / 'fun_clock_esp32.h').write_text(
            '#include <stdint.h>\n'
            'static inline unsigned fun_esp32_clock_mhz(unsigned a,unsigned b,unsigned c,unsigned d,unsigned e)'
            '{(void)a;(void)b;(void)c;(void)d;return e;}\n',
            encoding='utf-8', newline='\n')
        cls.addClassCleanup(cls._cleanup_all)

        # 1. Portable helpers: TX gain packing, BB reciprocal, RTS policy,
        #    C5 pll_word, C5 CSI scale, RF RX caps.
        portable_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define ESP32FUN_ESP32 1
#define ESP32_RADIO_READ(a) ((void)(a), 0u)
#define ESP32_RADIO_WRITE(a, v) ((void)(a), (void)(v))
#define ESP32_RADIO_DELAY(us) ((void)(us))
#define FUN_MODERN_READ32(a) ((void)(a), 0u)
#define FUN_MODERN_WRITE32(a, v) ((void)(a), (void)(v))
#include "radio/xtensa/mac_tx.h"
#include "radio/esp32/tx_cold.h"
#include "radio/legacy/rx_gain.h"
#include "radio/xtensa/rx_gain.h"
#include "radio/modern/analog.h"
#include "radio/csi/registers.h"
#include "radio/fun_rf_rx.h"

int t_s3_tx_gain(unsigned pa, unsigned bb, unsigned iq,
                 uint16_t d0, uint16_t d1, uint16_t d2, uint16_t d3,
                 uint32_t *low, uint32_t *high) {
    uint16_t dc[4] = {d0, d1, d2, d3};
    return fun_s3_tx_gain_words(pa, bb, iq, dc, low, high);
}

int t_esp32_tx_gain(unsigned pa, unsigned bb, unsigned iq,
                    uint16_t d0, uint16_t d1, uint16_t d2, uint16_t d3,
                    uint32_t *high, uint32_t *low) {
    uint16_t dc[4] = {d0, d1, d2, d3};
    return esp32_radio_tx_gain_pack(pa, bb, dc, iq, high, low);
}

uint32_t t_c3_bb_recip(unsigned ch) { return legacy_c3_bb_reciprocal(ch); }
uint32_t t_s3_bb_recip(unsigned ch) { return fun_s3_bb_reciprocal(ch); }

int t_c5_pll_word(unsigned mhz, unsigned xtal, int offset, uint32_t *word) {
    return fun_modern_c5_pll_word(mhz, xtal, offset, word);
}

int t_c5_csi_plan_scale(unsigned scale, uint32_t *phy_val) {
    fun_csi_hardware h;
    memset(&h, 0, sizeof(h));
    h.target = FUN_CSI_C5;
    fun_wifi_csi_config c = fun_wifi_csi_default_config();
    c.profiles = FUN_CSI_LLTF;
    c.scale = (uint8_t)scale;
    int r = fun_csi_register_plan(&h, &c);
    if (r) return r;
    for (unsigned i = 0; i < h.count; ++i) {
        if (h.regs[i].address == 0x600a790cu && phy_val) *phy_val = h.regs[i].value;
    }
    return 0;
}

int t_c5_csi_config_valid_scale(unsigned scale) {
    fun_wifi_csi_caps caps;
    int r = fun_wifi_csi_target_caps(FUN_CSI_C5, &caps);
    if (r) return r;
    fun_wifi_csi_config c = fun_wifi_csi_default_config();
    c.profiles = FUN_CSI_LLTF;
    c.scale = (uint8_t)scale;
    return fun_wifi_csi_config_valid(&caps, &c);
}

int t_c5_csi_plan_resets_count_on_error(unsigned scale, unsigned *count_out) {
    fun_csi_hardware h;
    memset(&h, 0, sizeof(h));
    h.target = FUN_CSI_C5;
    h.count = 5u;
    fun_wifi_csi_config c = fun_wifi_csi_default_config();
    c.profiles = FUN_CSI_LLTF;
    c.scale = (uint8_t)scale;
    int r = fun_csi_register_plan(&h, &c);
    if (count_out) *count_out = h.count;
    return r;
}

int t_rf_rx_caps(unsigned target, uint8_t *bw_mask, uint8_t *iq_sup) {
    fun_rf_rx_caps caps;
    int r = fun_rf_rx_target_caps(target, &caps);
    if (r) return r;
    if (bw_mask) *bw_mask = caps.bw_mask;
    if (iq_sup) *iq_sup = caps.iq_capture_supported;
    return 0;
}
'''
        cls.portable = _compile_dll(cls.folder, 'portable', portable_c)
        cls.dlls.append(cls.portable)

        # 2. Mocked C3 duplex + mac_tx + mac_rx tests.
        c3_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define ESP32FUN_ESP32C3 1
#define FUN_C3_RADIO_RATE 0u
#define LEGACY_MAC_FENCE() ((void)0)
static uint32_t mock_regs[64];
static uint32_t mock_addrs[64];
static unsigned mock_count;
static uint32_t mock_read(uint32_t a) {
    for (unsigned i = 0; i < mock_count; ++i) if (mock_addrs[i] == a) return mock_regs[i];
    return 0u;
}
static void mock_write(uint32_t a, uint32_t v) {
    for (unsigned i = 0; i < mock_count; ++i) {
        if (mock_addrs[i] == a) {
            if (a == 0x60033084u && (v & 1u)) v &= ~1u; /* reload auto-clears */
            mock_regs[i] = v;
            return;
        }
    }
    if (mock_count < 64u) {
        if (a == 0x60033084u && (v & 1u)) v &= ~1u;
        mock_addrs[mock_count] = a;
        mock_regs[mock_count] = v;
        ++mock_count;
    }
}
#define LEGACY_READ(a) mock_read(a)
#define LEGACY_WRITE(a, v) mock_write((a), (v))
#include "radio/legacy/duplex.h"

/* Host test harness: allow mocked descriptor/buffer addresses in RAM. */
static fun_c3_radio g_c3;
static uintptr_t real_to_dma_check(void) {
    return (uintptr_t)&g_c3;
}

unsigned t_c3_rts_policy(unsigned ra0, unsigned bytes) {
    uint8_t frame[600];
    memset(frame, 0, sizeof(frame));
    frame[4] = (uint8_t)ra0;
    return legacy_c3_tx_plcp_policy(frame, bytes);
}

int t_c3_tx_gain_base_check(unsigned base) {
    mock_count = 0;
    mock_write(0x60006000u, (base & 255u) << 18);
    return legacy_c3_tx_uncalibrated_gain(63u);
}

/* Exercise C3 receive state machine logic using a real ring mapped through
 * a local mock copy so DMA addresses stay host-safe. */
int t_c3_rx_scenarios(int scenario, unsigned *rx_head_out, unsigned *rx_tail_out,
                      unsigned *rx_borrowed_out, unsigned *rx_bad_out,
                      uint32_t *d0_flags_out, uint32_t *d1_flags_out) {
    (void)real_to_dma_check;
    memset(&g_c3, 0, sizeof(g_c3));
    mock_count = 0;
    g_c3.active = 1u;
    g_c3.rx_head = 0u;
    g_c3.rx_tail = 3u;
    for (unsigned i = 0; i < 4u; ++i) {
        g_c3.rx[i].buffer = 0x3fc84000u + i * 2048u;
        g_c3.rx[i].next = (i < 3u) ? (0x3fc81000u + (i + 1u) * 16u) : 0u;
        g_c3.rx[i].flags = 1600u | (1600u << 12) | 0x80000000u;
    }
    if (scenario == 0) {
        /* OWNER=1: waiting */
    } else if (scenario == 1) {
        /* Multi-descriptor span: d0 OWNER=0 EOF=0, d1 OWNER=0 EOF=1 */
        g_c3.rx[0].flags = 1600u | (1600u << 12);
        g_c3.rx[1].flags = 1600u | (200u << 12) | 0x40000000u;
    } else if (scenario == 2) {
        /* Multi-descriptor span still in flight: d0 OWNER=0 EOF=0, d1 OWNER=1 */
        g_c3.rx[0].flags = 1600u | (1600u << 12);
    } else if (scenario == 3) {
        /* Oversized single EOF descriptor (bytes=1601): must not leak rx_borrowed */
        g_c3.rx[0].flags = 1600u | (1601u << 12) | 0x40000000u;
    } else if (scenario == 4) {
        /* Valid 28-byte air frame (24B body + 4B FCS stripped, bytes=48+24=72) */
        g_c3.rx[0].flags = 1600u | (72u << 12) | 0x40000000u;
        g_c3.rx_bytes[0][44] = 28u;
        g_c3.rx_bytes[0][47] = 0u;
    } else if (scenario == 5) {
        /* Full-ring unterminated span, tail still OWNER=1 -> in flight */
        for (unsigned i = 0; i < 3u; ++i) g_c3.rx[i].flags = 1600u | (1600u << 12);
    } else if (scenario == 6) {
        /* Full-ring unterminated span, tail overrun (!OWNER) -> fault/stop */
        for (unsigned i = 0; i < 3u; ++i) g_c3.rx[i].flags = 1600u | (1600u << 12);
        g_c3.rx[3].flags = 1600u | (200u << 12) | 0x40000000u;
    }
    fun_c3_radio_packet pkt = {0};
    int r = fun_c3_radio_receive(&g_c3, &pkt);
    *rx_head_out = g_c3.rx_head;
    *rx_tail_out = g_c3.rx_tail;
    *rx_borrowed_out = g_c3.rx_borrowed;
    *rx_bad_out = g_c3.rx_bad;
    *d0_flags_out = g_c3.rx[0].flags;
    *d1_flags_out = g_c3.rx[1].flags;
    return r;
}

int t_c3_rx_state_after(unsigned *active_out, int *fault_out, uint32_t *d2_flags_out, uint32_t *d3_flags_out) {
    *active_out = g_c3.active;
    *fault_out = g_c3.fault;
    *d2_flags_out = g_c3.rx[2].flags;
    *d3_flags_out = g_c3.rx[3].flags;
    return 0;
}
'''
        cls.c3 = _compile_dll(cls.folder, 'c3_hw', c3_c, extra_inc=cls.folder)
        cls.dlls.append(cls.c3)

        # 3. Mocked S3 DMA bounds, RTS policy, and dual-master analog wait.
        s3_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define ESP32FUN_ESP32S3 1
#define FXMAC_FENCE() ((void)0)
static uint32_t s3_regs[64];
static uint32_t s3_addrs[64];
static unsigned s3_count;
static unsigned s3_wcount;
static unsigned busy_polls_m1;
static uint32_t s3_read(uint32_t a) {
    if (a == 0x6000e004u && busy_polls_m1 > 0u) {
        --busy_polls_m1;
        return (1u << 25);
    }
    for (unsigned i = 0; i < s3_count; ++i) if (s3_addrs[i] == a) return s3_regs[i];
    return 0u;
}
static void s3_write(uint32_t a, uint32_t v) {
    ++s3_wcount;
    for (unsigned i = 0; i < s3_count; ++i) {
        if (s3_addrs[i] == a) {
            if (a == 0x60033084u && (v & 1u)) v &= ~1u;
            s3_regs[i] = v;
            return;
        }
    }
    if (s3_count < 64u) {
        if (a == 0x60033084u && (v & 1u)) v &= ~1u;
        s3_addrs[s3_count] = a;
        s3_regs[s3_count] = v;
        ++s3_count;
    }
}
#define FX_READ(a) s3_read(a)
#define FX_WRITE(a, v) s3_write((a), (v))
#define FXA_READ(a) s3_read(a)
#define FXA_WRITE(a, v) s3_write((a), (v))
#define FX_DELAY_US(us) ((void)(us))
#include "radio/xtensa/analog.h"
#include "radio/xtensa/mac_rx.h"
#include "radio/xtensa/mac_tx.h"

int t_s3_dma_addr(uint32_t addr, unsigned bytes) {
    return fun_s3_rx_dma_address(addr, bytes);
}

int t_s3_append_non_eof(uint32_t item_flags) {
    s3_count = 0;
    fun_s3_rx_descriptor tail = {0u, 0x3fc84000u, 0u};
    fun_s3_rx_descriptor item = {item_flags, 0x3fc85000u, 0u};
    return fun_s3_mac_rx_append(&tail, &item, 10u);
}

unsigned t_s3_rts_policy(unsigned ra0, unsigned bytes) {
    uint8_t frame[600];
    memset(frame, 0, sizeof(frame));
    frame[4] = (uint8_t)ra0;
    return fun_s3_tx_plcp_policy(frame, bytes);
}

int t_s3_analog_waits_both_masters(unsigned m1_busy_count, unsigned budget) {
    s3_count = 0; s3_wcount = 0;
    busy_polls_m1 = m1_busy_count;
    uint8_t v = 0;
    /* Block 0x61 uses master 0; must still wait for busy master 1! */
    return fun_xtensa_analog_read(0x61u, 0u, &v, budget);
}

int t_s3_analog_budget_exhausted_no_writes(unsigned m1_busy_count, unsigned budget,
                                           unsigned *writes_out, uint32_t *cfg_out,
                                           uint32_t *cfg2_out, uint32_t *cmd0_out,
                                           uint32_t *cmd1_out) {
    s3_count = 0; s3_wcount = 0;
    s3_write(FXA_CONFIG, 0x11111111u);
    s3_write(FXA_CONFIG2, 0x22222222u);
    s3_write(0x6000e000u, 0x31111111u);
    s3_write(0x6000e004u, 0x41111111u);
    s3_wcount = 0;
    busy_polls_m1 = m1_busy_count;
    uint8_t v = 0;
    int r = fun_xtensa_analog_read(0x61u, 0u, &v, budget);
    *writes_out = s3_wcount;
    *cfg_out = s3_read(FXA_CONFIG);
    *cfg2_out = s3_read(FXA_CONFIG2);
    *cmd0_out = s3_read(0x6000e000u);
    *cmd1_out = s3_read(0x6000e004u);
    return r;
}
'''
        cls.s3 = _compile_dll(cls.folder, 's3_hw', s3_c)
        cls.dlls.append(cls.s3)

        # 3b. Mocked S3 duplex RX full-ring unterminated span test.
        s3_duplex_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define ESP32FUN_ESP32S3 1
#define FUN_S3_RADIO_RATE 0u
#define FXMAC_FENCE() ((void)0)
static uint32_t s3d_regs[64], s3d_addrs[64];
static unsigned s3d_count;
static uint32_t s3d_read(uint32_t a) {
    for (unsigned i = 0; i < s3d_count; ++i) if (s3d_addrs[i] == a) return s3d_regs[i];
    return 0u;
}
static void s3d_write(uint32_t a, uint32_t v) {
    for (unsigned i = 0; i < s3d_count; ++i) {
        if (s3d_addrs[i] == a) { s3d_regs[i] = v; return; }
    }
    if (s3d_count < 64u) { s3d_addrs[s3d_count] = a; s3d_regs[s3d_count] = v; ++s3d_count; }
}
#define FX_READ(a) s3d_read(a)
#define FX_WRITE(a, v) s3d_write((a), (v))
#define FXA_READ(a) s3d_read(a)
#define FXA_WRITE(a, v) s3d_write((a), (v))
#define FX_DELAY_US(us) ((void)(us))
#include "esp32fun.h"
#include "radio/xtensa/duplex.h"

int t_s3_rx_full_ring(int tail_overrun, unsigned *active_out, int *fault_out,
                      unsigned *rx_head_out, unsigned *rx_tail_out,
                      unsigned *rx_bad_out, uint32_t *d0_flags_out) {
    fun_s3_radio r;
    memset(&r, 0, sizeof(r));
    s3d_count = 0;
    r.active = 1u;
    r.rx_head = 0u;
    r.rx_tail = 3u;
    for (unsigned i = 0; i < 3u; ++i) {
        r.rx[i].buffer = 0x3fc84000u + i * 2048u;
        r.rx[i].next = 0x3fc81000u + (i + 1u) * 16u;
        r.rx[i].flags = 1600u | (1600u << 12); /* !OWNER, !EOF */
    }
    r.rx[3].buffer = 0x3fc84000u + 3u * 2048u;
    r.rx[3].next = 0u;
    r.rx[3].flags = tail_overrun
        ? (1600u | (200u << 12) | 0x40000000u)
        : (1600u | (1600u << 12) | 0x80000000u);
    fun_s3_radio_packet pkt = {0};
    int rc = fun_s3_radio_receive(&r, &pkt);
    *active_out = r.active;
    *fault_out = r.fault;
    *rx_head_out = r.rx_head;
    *rx_tail_out = r.rx_tail;
    *rx_bad_out = r.rx_bad;
    *d0_flags_out = r.rx[0].flags;
    return rc;
}
'''
        cls.s3_duplex = _compile_dll(cls.folder, 's3_duplex_hw', s3_duplex_c, extra_inc=cls.folder)
        cls.dlls.append(cls.s3_duplex)

        # 4. Mocked C6 gain RAM packing, PMU 0x600b00cc commands, and cap cal failure.
        c6_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define FUN_MODERN_DELAY_US(us) ((void)(us))
struct write_rec { uint32_t addr, val; };
static struct write_rec c6_writes[1024];
static unsigned c6_wcount;
static uint32_t c6_regs[64], c6_addrs[64];
static unsigned c6_rcount;
static int c6_cap_valid;
static int c6_i2c_stuck;

static uint32_t c6_read(uint32_t a) {
    if (a == 0x600b00ccu) return 0u; /* write-only immediate command register */
    if (a == 0x600af818u) return (1u << 24); /* BBPLL cal done */
    if (a == 0x600af800u || a == 0x600af804u) {
        if (c6_i2c_stuck) return (1u << 25); /* I2C master stuck busy */
        /* Return busy=0; when cap test checks 0x62:12 return invalid if !c6_cap_valid */
        for (unsigned i = 0; i < c6_rcount; ++i) {
            if (c6_addrs[i] == a) {
                uint32_t cmd = c6_regs[i];
                unsigned blk = cmd & 0xffu;
                unsigned reg = (cmd >> 8) & 0xffu;
                if (blk == 0x62u && reg == 7u) return (1u << 1) << 16; /* lock done */
                if (blk == 0x62u && reg == 12u) return (c6_cap_valid ? 0u : 0x0cu) << 16;
                if (blk == 0x62u && reg == 5u) return 100u << 16;
                return cmd & 0x00ff0000u;
            }
        }
        return 0u;
    }
    for (unsigned i = 0; i < c6_rcount; ++i) if (c6_addrs[i] == a) return c6_regs[i];
    return 0u;
}

static void c6_write(uint32_t a, uint32_t v) {
    if (c6_wcount < 1024u) { c6_writes[c6_wcount].addr = a; c6_writes[c6_wcount].val = v; ++c6_wcount; }
    for (unsigned i = 0; i < c6_rcount; ++i) {
        if (c6_addrs[i] == a) { c6_regs[i] = v; return; }
    }
    if (c6_rcount < 64u) { c6_addrs[c6_rcount] = a; c6_regs[c6_rcount] = v; ++c6_rcount; }
}
#define FUN_MODERN_READ32(a) c6_read(a)
#define FUN_MODERN_WRITE32(a, v) c6_write((a), (v))
#include "radio/fun_rf_rx.h"
#include "radio/modern/c6_rf_rx.h"

unsigned t_c6_gain_table(uint32_t *w0_out, uint32_t *w1_out, uint32_t *w2_out, unsigned max_entries) {
    c6_wcount = 0; c6_rcount = 0;
    uint16_t dc[4] = {256, 256, 256, 256};
    fun_c6_write_rx_gain_table(dc);
    unsigned idx = 0;
    uint32_t cur0 = 0, cur1 = 0, cur2 = 0;
    for (unsigned i = 0; i < c6_wcount; ++i) {
        if (c6_writes[i].addr == 0x600a08ccu) cur0 = c6_writes[i].val;
        else if (c6_writes[i].addr == 0x600a08d0u) cur1 = c6_writes[i].val;
        else if (c6_writes[i].addr == 0x600a08d4u) cur2 = c6_writes[i].val;
        else if (c6_writes[i].addr == 0x600a08c8u && idx < max_entries) {
            w0_out[idx] = cur0; w1_out[idx] = cur1; w2_out[idx] = cur2; ++idx;
        }
    }
    return idx;
}

int t_c6_pmu_clock_lifecycle(unsigned *high_seen, unsigned *low_seen, unsigned *zero_seen) {
    c6_wcount = 0; c6_rcount = 0; c6_i2c_stuck = 0;
    fun_c6_clock_state st;
    memset(&st, 0, sizeof(st));
    int r = fun_c6_clocks_start(&st, 40u, 0);
    if (r) return r;
    fun_c6_clocks_restore(&st, 0);
    *high_seen = *low_seen = *zero_seen = 0;
    for (unsigned i = 0; i < c6_wcount; ++i) {
        if (c6_writes[i].addr == 0x600b00ccu) {
            if (c6_writes[i].val == ((1u<<28)|(1u<<29)|(1u<<30))) *high_seen |= 1u;
            if (c6_writes[i].val == (1u<<25)) *high_seen |= 2u;
            if (c6_writes[i].val == ((1u<<0)|(1u<<3)|(1u<<4)|(1u<<5))) *low_seen = 1u;
            if (c6_writes[i].val == 0u) *zero_seen = 1u;
        }
    }
    return 0;
}

int t_c6_bbpll_fail_rollback(uint8_t *started_after_fail, uint8_t *started_after_restore,
                             unsigned *low_seen) {
    c6_wcount = 0; c6_rcount = 0; c6_i2c_stuck = 1;
    fun_c6_clock_state st;
    memset(&st, 0, sizeof(st));
    int r = fun_c6_clocks_start(&st, 40u, 0);
    *started_after_fail = st.bbpll_started;
    fun_c6_clocks_restore(&st, 0);
    *started_after_restore = st.bbpll_started;
    *low_seen = 0;
    for (unsigned i = 0; i < c6_wcount; ++i) {
        if (c6_writes[i].addr == 0x600b00ccu &&
            c6_writes[i].val == ((1u<<0)|(1u<<3)|(1u<<4)|(1u<<5))) {
            *low_seen = 1u;
        }
    }
    c6_i2c_stuck = 0;
    return r;
}

int t_c6_rfpll_cap_zero_valid(void) {
    c6_wcount = 0; c6_rcount = 0; c6_cap_valid = 0; c6_i2c_stuck = 0;
    fun_c6_rf_rx_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    fun_modern_phy_bus_init(&ctx.bus, FUN_MODERN_C6);
    return fun_c6_rfpll_tune_khz(&ctx, 2437000u, 100u);
}
'''
        cls.c6 = _compile_dll(cls.folder, 'c6_hw', c6_c)
        cls.dlls.append(cls.c6)

        # 5. Mocked C5 baseband restore + RNG health check.
        c5_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define FUN_MODERN_DELAY_US(us) ((void)(us))
#define FUN_C5_MAC_FENCE() ((void)0)
static uint32_t c5_regs[256], c5_addrs[256];
static unsigned c5_count;
static uint32_t c5_rng_vals[8];
static unsigned c5_rng_idx;
static int c5_pbus_stuck;
static uint32_t c5_read(uint32_t a) {
    if (a == 0x600a0890u && c5_pbus_stuck) return 0x80000000u;
    if (a == 0x600b2808u) {
        uint32_t v = c5_rng_vals[c5_rng_idx & 7u];
        ++c5_rng_idx;
        return v;
    }
    for (unsigned i = 0; i < c5_count; ++i) if (c5_addrs[i] == a) return c5_regs[i];
    return 0u;
}
static void c5_write(uint32_t a, uint32_t v) {
    for (unsigned i = 0; i < c5_count; ++i) {
        if (c5_addrs[i] == a) { c5_regs[i] = v; return; }
    }
    if (c5_count < 256u) { c5_addrs[c5_count] = a; c5_regs[c5_count] = v; ++c5_count; }
}
#define FUN_MODERN_READ32(a) c5_read(a)
#define FUN_MODERN_WRITE32(a, v) c5_write((a), (v))
#include "radio/modern/c5_baseband.h"

/* Test c5_bb_restore directly without pulling full MAC/ROM deps. */
int t_c5_bb_restore_on_pbus_timeout(uint32_t *restored_reg_out, uint8_t *active_out) {
    c5_count = 0;
    c5_pbus_stuck = 1;
    fun_modern_c5_bb_state st;
    memset(&st, 0, sizeof(st));
    st.active = 1u;
    /* Set sentinel saved value on last register 0x600a7114u */
    for (unsigned i = 0; i < sizeof(fun_modern_c5_bb_registers)/sizeof(fun_modern_c5_bb_registers[0]); ++i) {
        st.saved[i] = 0x12340000u + i;
    }
    /* Leave force mode cleared to simulate work mode before restore */
    c5_write(0x600a088cu, 0x04000000u);
    c5_write(0x600a0884u, 0u);
    int r = fun_modern_c5_bb_restore(&st, 5u);
    *restored_reg_out = c5_read(0x600a7114u);
    *active_out = st.active;
    return r;
}
'''
        cls.c5 = _compile_dll(cls.folder, 'c5_hw', c5_c)
        cls.dlls.append(cls.c5)

        # 5b. Mocked C5 MAC adapter tail-first overrun (poison_reason = 2).
        c5_mac_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define FUN_C5_MAC_FENCE() ((void)0)
static uint32_t c5m_regs[64], c5m_addrs[64];
static unsigned c5m_count;
static uint32_t c5m_read(uint32_t a) {
    for (unsigned i = 0; i < c5m_count; ++i) if (c5m_addrs[i] == a) return c5m_regs[i];
    return 0u;
}
static void c5m_write(uint32_t a, uint32_t v) {
    for (unsigned i = 0; i < c5m_count; ++i) {
        if (c5m_addrs[i] == a) { c5m_regs[i] = v; return; }
    }
    if (c5m_count < 64u) { c5m_addrs[c5m_count] = a; c5m_regs[c5m_count] = v; ++c5m_count; }
}
#define FUN_C5_MAC_READ(a) c5m_read(a)
#define FUN_C5_MAC_WRITE(a, v) c5m_write((a), (v))
#include "radio/modern/mac_adapter.h"

static void c5m_delay(unsigned us) { (void)us; }

int t_c5_mac_tail_overrun(int tail_eof, uint8_t *poisoned_out, uint8_t *reason_out, uint8_t *active_out) {
    static fun_c5_mac_adapter st;
    memset(&st, 0, sizeof(st));
    c5m_count = 0;
    st.delay_us = c5m_delay;
    st.polls = 10u;
    st.active = 1u;
    st.head = 0u;
    st.tail = FUN_C5_MAC_RX_MASK;
    for (unsigned i = 0; i < FUN_C5_MAC_RX_DESCRIPTORS; ++i) {
        fun_c5_mac_adapter_guard(st.rx_bytes[i]);
        st.rx[i].flags = FUN_C5_MAC_OWNER | FUN_C5_MAC_BUFFER_BYTES | (FUN_C5_MAC_BUFFER_BYTES << 14);
    }
    if (tail_eof) {
        st.rx[st.tail].flags = FUN_C5_MAC_EOF | 128u | (FUN_C5_MAC_BUFFER_BYTES << 14);
    }
    fun_c5_mac_receive_packet pkt = {0};
    int r = fun_c5_mac_adapter_receive(&st, &pkt);
    *poisoned_out = st.poisoned;
    *reason_out = st.poison_reason;
    *active_out = st.active;
    return r;
}
'''
        cls.c5_mac = _compile_dll(cls.folder, 'c5_mac_hw', c5_mac_c)
        cls.dlls.append(cls.c5_mac)

        # 6. Mocked ESP32 tx_queue AIFSN preservation + REAL esp32_radio_shutdown().
        esp32_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define ESP32FUN_ESP32 1
static uint32_t d4_regs[128], d4_addrs[128];
static unsigned d4_count;
static int d4_mac_stop_stuck;
static uint32_t d4_read(uint32_t a) {
    if (a == 0x3ff73cb8u && d4_mac_stop_stuck) return 0x2000u; /* force esp32_mac_stop timeout */
    for (unsigned i = 0; i < d4_count; ++i) if (d4_addrs[i] == a) return d4_regs[i];
    return 0u;
}
static void d4_write(uint32_t a, uint32_t v) {
    for (unsigned i = 0; i < d4_count; ++i) {
        if (d4_addrs[i] == a) { d4_regs[i] = v; return; }
    }
    if (d4_count < 128u) { d4_addrs[d4_count] = a; d4_regs[d4_count] = v; ++d4_count; }
}
#define ESP32_RADIO_READ(a) d4_read(a)
#define ESP32_RADIO_WRITE(a, v) d4_write((a), (v))
#define ESP32_RADIO_FENCE() ((void)0)
#define ESP32_RADIO_DELAY(us) ((void)(us))
#define FUN_ESP32_XTAL_MHZ 40u
#define ESP32_RADIO_DC_CALIBRATION 0
#include "radio/esp32/start.h"

int t_esp32_tx_aifsn(unsigned aifsn, unsigned *got_aifsn) {
    d4_count = 0; d4_mac_stop_stuck = 0;
    int r = esp32_radio_tx_queue_policy(0u, 0x3ffb0000u, 64u, aifsn, 3u, 0u, 0u);
    if (r) return r;
    *got_aifsn = (d4_read(0x3ff73d1cu) >> 24) & 15u;
    return 0;
}

int t_esp32_shutdown_no_shortcircuit(unsigned *mac_active_after, uint32_t *pwr_reg, uint32_t *iso_reg) {
    d4_count = 0; d4_mac_stop_stuck = 1;
    mac_active = 1u;
    bbpll.saved = 0u;
    rx_outer_active = 1u;
    gain_control_saved = 0x11223344u;
    bb_clock_saved = 0x55667788u;
    int r = esp32_radio_shutdown();
    *mac_active_after = mac_active;
    *pwr_reg = d4_read(ESP32_RADIO_POWER);
    *iso_reg = d4_read(ESP32_RADIO_ISOLATION);
    return r;
}

int t_esp32_shutdown_restores_outer_rx(uint32_t *gain_ctrl_out, uint32_t *bb_clk_out) {
    (void)gain_ctrl_out; (void)bb_clk_out;
    d4_count = 0; d4_mac_stop_stuck = 1;
    mac_active = 1u;
    rx_outer_active = 1u;
    gain_control_saved = 0x11223344u;
    bb_clock_saved = 0x55667788u;
    int r = esp32_radio_shutdown();
    *gain_ctrl_out = d4_read(0x3ff450dcu);
    *bb_clk_out = d4_read(0x3ff00024u);
    return r;
}
'''
        cls.esp32 = _compile_dll(cls.folder, 'esp32_hw', esp32_c, extra_inc=cls.folder)
        cls.dlls.append(cls.esp32)

        # 6b. Mocked ESP32 duplex with ESP32_RADIO_RX_BUFFERS == 2.
        esp32_dup_c = r'''
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define ESP32FUN_ESP32 1
#define ESP32_RADIO_RX_BUFFERS 2u
static uint32_t d4d_regs[128], d4d_addrs[128];
static unsigned d4d_count;
static uint32_t d4d_read(uint32_t a) {
    for (unsigned i = 0; i < d4d_count; ++i) if (d4d_addrs[i] == a) return d4d_regs[i];
    return 0u;
}
static void d4d_write(uint32_t a, uint32_t v) {
    for (unsigned i = 0; i < d4d_count; ++i) {
        if (d4d_addrs[i] == a) { d4d_regs[i] = v; return; }
    }
    if (d4d_count < 128u) { d4d_addrs[d4d_count] = a; d4d_regs[d4d_count] = v; ++d4d_count; }
}
#define ESP32_RADIO_READ(a) d4d_read(a)
#define ESP32_RADIO_WRITE(a, v) d4d_write((a), (v))
#define ESP32_RADIO_FENCE() ((void)0)
#define ESP32_RADIO_DELAY(us) ((void)(us))
#define FUN_ESP32_XTAL_MHZ 40u
#define ESP32_RADIO_DC_CALIBRATION 0
#include "radio/esp32/duplex.h"

int t_esp32_rx_2buf_unterminated(int tail_overrun, unsigned *active_out, int *fault_out,
                                 unsigned *rx_head_out, unsigned *rx_bad_out,
                                 uint32_t *d0_flags_out) {
    fun_d4_radio r;
    memset(&r, 0, sizeof(r));
    d4d_count = 0;
    r.active = 1u;
    r.rx_head = 0u;
    r.rx_tail = 1u;
    r.rx_ready = tail_overrun ? 2u : 1u;
    rx_data[0].before = 0xc3d4a55au; rx_data[0].after = 0x5aa5d4c3u;
    rx_data[1].before = 0xc3d4a55au; rx_data[1].after = 0x5aa5d4c3u;
    rx[0].buffer = (uint32_t)(uintptr_t)rx_data[0].bytes;
    rx[0].next = (uint32_t)(uintptr_t)&rx[1];
    rx[0].flags = 1600u | (1600u << 12); /* !OWNER, !EOF */
    rx[1].buffer = (uint32_t)(uintptr_t)rx_data[1].bytes;
    rx[1].next = 0u;
    rx[1].flags = tail_overrun
        ? (1600u | (200u << 12) | ESP32_MAC_DMA_EOF)
        : (1600u | (1600u << 12) | ESP32_MAC_DMA_OWNER);
    fun_d4_radio_packet pkt = {0};
    int rc = fun_d4_radio_receive(&r, &pkt);
    *active_out = r.active;
    *fault_out = r.fault;
    *rx_head_out = r.rx_head;
    *rx_bad_out = r.rx_bad;
    *d0_flags_out = rx[0].flags;
    return rc;
}

int t_esp32_recycle_span_corruption(int kind, unsigned *active_out, int *fault_out) {
    fun_d4_radio r;
    memset(&r, 0, sizeof(r));
    d4d_count = 0;
    r.active = 1u;
    r.rx_head = 0u;
    r.rx_tail = 1u;
    r.rx_ready = 1u;
    rx_data[0].before = 0xc3d4a55au; rx_data[0].after = 0x5aa5d4c3u;
    rx_data[1].before = 0xc3d4a55au; rx_data[1].after = 0x5aa5d4c3u;
    rx[0].buffer = (uint32_t)(uintptr_t)rx_data[0].bytes;
    rx[0].next = 0u;
    rx[0].flags = 1600u | (1600u << 12);
    rx[1].buffer = (uint32_t)(uintptr_t)rx_data[1].bytes;
    rx[1].next = 0u;
    if (kind == 0) rx_data[0].before ^= 1u;
    else if (kind == 1) rx_data[0].after ^= 1u;
    else rx[1].next = 0x3ffb0004u;
    int rc = fun_d4_radio_recycle_span(&r, 1u);
    *active_out = r.active;
    *fault_out = r.fault;
    return rc;
}
'''
        cls.esp32_dup = _compile_dll(cls.folder, 'esp32_dup_hw', esp32_dup_c, extra_inc=cls.folder)
        cls.dlls.append(cls.esp32_dup)

    @classmethod
    def _cleanup_all(cls):
        for dll in cls.dlls:
            _free_dll(dll)
        cls.dlls.clear()
        cls.temp.cleanup()

    def test_tx_gain_packing_rejects_overlaps(self):
        l = ctypes.c_uint32(0xdeadbeef)
        h = ctypes.c_uint32(0xcafebabe)
        # S3 rejects baseband >= 512 and leaves outputs untouched
        self.assertEqual(self.portable.t_s3_tx_gain(63, 1024, 0, 256, 256, 256, 256,
                                                    ctypes.byref(l), ctypes.byref(h)), -2)
        self.assertEqual((l.value, h.value), (0xdeadbeef, 0xcafebabe))
        # Classic ESP32 rejects pa >= 128 and leaves outputs untouched
        self.assertEqual(self.portable.t_esp32_tx_gain(256, 0, 0, 256, 256, 256, 256,
                                                       ctypes.byref(h), ctypes.byref(l)), -2)
        self.assertEqual((l.value, h.value), (0xdeadbeef, 0xcafebabe))
        # Valid inputs match C3 encoding (dc=256 -> low=0x00100804, high=0x02000000|(pa<<10))
        self.assertEqual(self.portable.t_s3_tx_gain(95, 0, 0, 256, 256, 256, 256,
                                                    ctypes.byref(l), ctypes.byref(h)), 0)
        self.assertEqual(l.value, 0x00100804)
        self.assertEqual(h.value, 0x02000000 | (95 << 10))
        # Classic ESP32 matches S3 for valid pa=95, bb=288
        l2 = ctypes.c_uint32(0)
        h2 = ctypes.c_uint32(0)
        self.assertEqual(self.portable.t_s3_tx_gain(95, 288, 0, 256, 256, 256, 256,
                                                    ctypes.byref(l), ctypes.byref(h)), 0)
        self.assertEqual(self.portable.t_esp32_tx_gain(95, 288, 0, 256, 256, 256, 256,
                                                       ctypes.byref(l2), ctypes.byref(h2)), 0)
        self.assertEqual((l.value, h.value), (l2.value, h2.value))

    def test_bb_reciprocal_per_channel(self):
        self.assertEqual(self.portable.t_c3_bb_recip(6), 0x170433af)
        self.assertEqual(self.portable.t_s3_bb_recip(6), 0x170433af)
        ch1 = self.portable.t_c3_bb_recip(1)
        ch13 = self.portable.t_c3_bb_recip(13)
        self.assertEqual(ch1, self.portable.t_s3_bb_recip(1))
        self.assertEqual(ch13, self.portable.t_s3_bb_recip(13))
        self.assertGreater(ch1, 0x170433af)
        self.assertLess(ch13, 0x170433af)

    def test_c5_pll_word_underflow_rejected(self):
        w = ctypes.c_uint32(0)
        self.assertEqual(self.portable.t_c5_pll_word(1, 48, -8191, ctypes.byref(w)), -2)
        self.assertEqual(self.portable.t_c5_pll_word(100, 48, 0, ctypes.byref(w)), -2)
        self.assertEqual(self.portable.t_c5_pll_word(2437, 48, 0, ctypes.byref(w)), 0)
        self.assertEqual(w.value, 0x1614000)

    def test_c5_csi_scale_rejects_truncation(self):
        val = ctypes.c_uint32(0)
        # default_config() sets lltf_bits=8 -> bit 0x1000 is set on C5
        self.assertEqual(self.portable.t_c5_csi_plan_scale(0, ctypes.byref(val)), 0)
        self.assertEqual(val.value, 0x1010)
        self.assertEqual(self.portable.t_c5_csi_plan_scale(1, ctypes.byref(val)), 0)
        self.assertEqual(val.value, 0x1018)
        self.assertEqual(self.portable.t_c5_csi_plan_scale(2, ctypes.byref(val)), -2)
        # fun_wifi_csi_config_valid mirrors C5 scale <= 1u check
        self.assertEqual(self.portable.t_c5_csi_config_valid_scale(0), 0)
        self.assertEqual(self.portable.t_c5_csi_config_valid_scale(1), 0)
        self.assertEqual(self.portable.t_c5_csi_config_valid_scale(2), -2)
        self.assertEqual(self.portable.t_c5_csi_config_valid_scale(9), -1)
        # fun_csi_register_plan resets h->count = 0 on error
        cnt = ctypes.c_uint(99)
        self.assertEqual(self.portable.t_c5_csi_plan_resets_count_on_error(2, ctypes.byref(cnt)), -2)
        self.assertEqual(cnt.value, 0)

    def test_rf_rx_caps_honest(self):
        bw = ctypes.c_uint8(0xff)
        iq = ctypes.c_uint8(0xff)
        for target in (1, 2, 3, 4, 5):
            with self.subTest(target=target):
                self.assertEqual(self.portable.t_rf_rx_caps(target, ctypes.byref(bw), ctypes.byref(iq)), 0)
                self.assertEqual(bw.value, 1)
                self.assertEqual(iq.value, 0)

    def test_c3_rts_policy_and_tx_gain_base_bounds(self):
        self.assertEqual(self.c3.t_c3_rts_policy(0xff, 600), 1)
        self.assertEqual(self.c3.t_c3_rts_policy(0x01, 600), 1)
        self.assertEqual(self.c3.t_c3_rts_policy(0x02, 600), 9)
        self.assertEqual(self.c3.t_c3_rts_policy(0x02, 400), 1)
        self.assertEqual(self.c3.t_c3_tx_gain_base_check(0), -2)
        self.assertEqual(self.c3.t_c3_tx_gain_base_check(79), -2)
        self.assertEqual(self.c3.t_c3_tx_gain_base_check(159), -2)
        self.assertEqual(self.c3.t_c3_tx_gain_base_check(225), -2)
        self.assertEqual(self.c3.t_c3_tx_gain_base_check(160), 0)

    def test_c3_rx_multi_desc_and_borrow_leak(self):
        head = ctypes.c_uint(0)
        tail = ctypes.c_uint(0)
        borrowed = ctypes.c_uint(0)
        bad = ctypes.c_uint(0)
        d0 = ctypes.c_uint32(0)
        d1 = ctypes.c_uint32(0)
        args = (ctypes.byref(head), ctypes.byref(tail), ctypes.byref(borrowed),
                ctypes.byref(bad), ctypes.byref(d0), ctypes.byref(d1))
        # Scenario 0: OWNER=1 -> waiting
        self.assertEqual(self.c3.t_c3_rx_scenarios(0, *args), 0)
        self.assertEqual(borrowed.value, 0)
        # Scenario 1: 2-descriptor span (d0 !OWNER,!EOF; d1 !OWNER,EOF) -> drained & recycled
        self.assertEqual(self.c3.t_c3_rx_scenarios(1, *args), -4)
        self.assertEqual((head.value, tail.value, borrowed.value, bad.value), (2, 1, 0, 1))
        self.assertTrue(d0.value & 0x80000000)
        self.assertTrue(d1.value & 0x80000000)
        # Scenario 2: span still in flight -> waiting
        self.assertEqual(self.c3.t_c3_rx_scenarios(2, *args), 0)
        self.assertEqual((head.value, borrowed.value), (0, 0))
        # Scenario 3: oversized single frame (bytes=1601) -> recycled, rx_borrowed stays 0
        self.assertEqual(self.c3.t_c3_rx_scenarios(3, *args), -4)
        self.assertEqual((head.value, tail.value, borrowed.value, bad.value), (1, 0, 0, 1))
        # Scenario 4: valid frame -> returns 1 and sets rx_borrowed=1
        self.assertEqual(self.c3.t_c3_rx_scenarios(4, *args), 1)
        self.assertEqual(borrowed.value, 1)
        # Scenario 5: full-ring unterminated span, tail OWNER=1 -> in flight (0)
        active = ctypes.c_uint(0)
        fault = ctypes.c_int(0)
        d2 = ctypes.c_uint32(0)
        d3 = ctypes.c_uint32(0)
        self.assertEqual(self.c3.t_c3_rx_scenarios(5, *args), 0)
        self.c3.t_c3_rx_state_after(ctypes.byref(active), ctypes.byref(fault), ctypes.byref(d2), ctypes.byref(d3))
        self.assertEqual((active.value, fault.value, head.value, tail.value, bad.value), (1, 0, 0, 3, 0))
        self.assertFalse(d0.value & 0x80000000)
        self.assertFalse(d1.value & 0x80000000)
        self.assertFalse(d2.value & 0x80000000)
        # Scenario 6: full-ring unterminated span, tail !OWNER -> overrun faults & stops (-4)
        self.assertEqual(self.c3.t_c3_rx_scenarios(6, *args), -4)
        self.c3.t_c3_rx_state_after(ctypes.byref(active), ctypes.byref(fault), ctypes.byref(d2), ctypes.byref(d3))
        self.assertEqual((active.value, fault.value, head.value, tail.value, bad.value), (0, -4, 0, 3, 1))
        self.assertFalse(d0.value & 0x80000000)
        self.assertFalse(d1.value & 0x80000000)
        self.assertFalse(d2.value & 0x80000000)

    def test_s3_rx_full_ring_unterminated_span(self):
        active = ctypes.c_uint(0)
        fault = ctypes.c_int(0)
        head = ctypes.c_uint(0)
        tail = ctypes.c_uint(0)
        bad = ctypes.c_uint(0)
        d0 = ctypes.c_uint32(0)
        # Tail OWNER=1 -> returns 0, stays active, no recycling
        r = self.s3_duplex.t_s3_rx_full_ring(0, ctypes.byref(active), ctypes.byref(fault),
                                             ctypes.byref(head), ctypes.byref(tail),
                                             ctypes.byref(bad), ctypes.byref(d0))
        self.assertEqual(r, 0)
        self.assertEqual((active.value, fault.value, head.value, tail.value, bad.value), (1, 0, 0, 3, 0))
        self.assertFalse(d0.value & 0x80000000)
        # Tail !OWNER -> returns -4, fault=-4, active=0, no recycling
        r = self.s3_duplex.t_s3_rx_full_ring(1, ctypes.byref(active), ctypes.byref(fault),
                                             ctypes.byref(head), ctypes.byref(tail),
                                             ctypes.byref(bad), ctypes.byref(d0))
        self.assertEqual(r, -4)
        self.assertEqual((active.value, fault.value, head.value, tail.value, bad.value), (0, -4, 0, 3, 1))
        self.assertFalse(d0.value & 0x80000000)

    def test_s3_dma_bounds_and_non_eof_append_and_analog(self):
        self.assertEqual(self.s3.t_s3_dma_addr(0x3fc80000, 64), 0)
        self.assertEqual(self.s3.t_s3_dma_addr(0x3fc84000, 64), 1)
        self.assertEqual(self.s3.t_s3_dma_addr(0x3fcf8000 - 64, 64), 1)
        self.assertEqual(self.s3.t_s3_dma_addr(0x3fcf8000 - 60, 64), 0)
        # Append accepts !OWNER && !EOF, rejects OWNER=1
        self.assertEqual(self.s3.t_s3_append_non_eof(1600 | (1600 << 12)), 0)
        self.assertEqual(self.s3.t_s3_append_non_eof(1600 | (1600 << 12) | 0x80000000), -2)
        # RTS policy on S3
        self.assertEqual(self.s3.t_s3_rts_policy(0xff, 600), 1)
        self.assertEqual(self.s3.t_s3_rts_policy(0x02, 600), 9)
        # Dual-master wait: master 1 busy longer than budget -> timeout
        self.assertEqual(self.s3.t_s3_analog_waits_both_masters(100, 10), -1)
        # Budget < 3 rejected immediately on S3
        writes = ctypes.c_uint(99)
        cfg = ctypes.c_uint32(0)
        cfg2 = ctypes.c_uint32(0)
        cmd0 = ctypes.c_uint32(0)
        cmd1 = ctypes.c_uint32(0)
        self.assertEqual(self.s3.t_s3_analog_budget_exhausted_no_writes(
            0, 2, ctypes.byref(writes), ctypes.byref(cfg), ctypes.byref(cfg2),
            ctypes.byref(cmd0), ctypes.byref(cmd1)), -2)
        self.assertEqual(writes.value, 0)
        # Budget == 3 exhausted across pre-polls (m0 idle=1, m1 busy+idle=2) -> -1, zero register writes
        self.assertEqual(self.s3.t_s3_analog_budget_exhausted_no_writes(
            1, 3, ctypes.byref(writes), ctypes.byref(cfg), ctypes.byref(cfg2),
            ctypes.byref(cmd0), ctypes.byref(cmd1)), -1)
        self.assertEqual(writes.value, 0)
        self.assertEqual((cfg.value, cfg2.value, cmd0.value, cmd1.value),
                         (0x11111111, 0x22222222, 0x31111111, 0x41111111))

    def test_c6_gain_table_pmu_and_cap_cal(self):
        w0 = (ctypes.c_uint32 * 80)()
        w1 = (ctypes.c_uint32 * 80)()
        w2 = (ctypes.c_uint32 * 80)()
        n = self.c6.t_c6_gain_table(w0, w1, w2, 80)
        self.assertEqual(n, 80)
        # Verify pbus_0_2=0xbf low3 in w1[31:29], high2 in w2[1:0], rf[5:0] in w2[7:2]
        self.assertEqual((w1[0] >> 29) & 7, 0xbf & 7)
        self.assertEqual(w2[0] & 3, 0xbf >> 6)
        self.assertEqual((w2[0] >> 2) & 0x3f, 0x40 & 0x3f)
        self.assertEqual((w2[79] >> 2) & 0x3f, 0x7f & 0x3f)

        high_seen = ctypes.c_uint(0)
        low_seen = ctypes.c_uint(0)
        zero_seen = ctypes.c_uint(0)
        self.assertEqual(self.c6.t_c6_pmu_clock_lifecycle(
            ctypes.byref(high_seen), ctypes.byref(low_seen), ctypes.byref(zero_seen)), 0)
        self.assertEqual(high_seen.value, 3)
        self.assertEqual(low_seen.value, 1)
        self.assertEqual(zero_seen.value, 0)

        self.assertEqual(self.c6.t_c6_rfpll_cap_zero_valid(), -4)

        started_fail = ctypes.c_uint8(0)
        started_restore = ctypes.c_uint8(1)
        low_seen.value = 0
        self.assertEqual(self.c6.t_c6_bbpll_fail_rollback(
            ctypes.byref(started_fail), ctypes.byref(started_restore), ctypes.byref(low_seen)), -1)
        self.assertEqual(started_fail.value, 1)
        self.assertEqual(started_restore.value, 0)
        self.assertEqual(low_seen.value, 1)

    def test_c5_bb_restore_runs_all_regs_on_pbus_timeout(self):
        restored = ctypes.c_uint32(0)
        active = ctypes.c_uint8(1)
        r = self.c5.t_c5_bb_restore_on_pbus_timeout(ctypes.byref(restored), ctypes.byref(active))
        self.assertEqual(r, -1)
        self.assertEqual(active.value, 0)
        self.assertEqual(restored.value, 0x12340000 + 84)

    def test_c5_mac_tail_first_overrun_poisons_reason_2(self):
        poisoned = ctypes.c_uint8(0)
        reason = ctypes.c_uint8(0)
        active = ctypes.c_uint8(0)
        # Normal idle (head OWNER=1, tail OWNER=1) -> 0
        self.assertEqual(self.c5_mac.t_c5_mac_tail_overrun(
            0, ctypes.byref(poisoned), ctypes.byref(reason), ctypes.byref(active)), 0)
        self.assertEqual((poisoned.value, reason.value, active.value), (0, 0, 1))
        # Tail-first overrun (head OWNER=1, tail EOF=1) -> RX_INTEGRITY (-4), poison_reason=2
        self.assertEqual(self.c5_mac.t_c5_mac_tail_overrun(
            1, ctypes.byref(poisoned), ctypes.byref(reason), ctypes.byref(active)), -4)
        self.assertEqual((poisoned.value, reason.value, active.value), (1, 2, 0))

    def test_esp32_tx_aifsn_and_shutdown_no_shortcircuit(self):
        got = ctypes.c_uint(0)
        for aifsn in (1, 2, 4, 5, 8, 9, 12, 13, 15):
            with self.subTest(aifsn=aifsn):
                self.assertEqual(self.esp32.t_esp32_tx_aifsn(aifsn, ctypes.byref(got)), 0)
                self.assertEqual(got.value, aifsn)
        mac_active = ctypes.c_uint(1)
        pwr = ctypes.c_uint32(0)
        iso = ctypes.c_uint32(0)
        r = self.esp32.t_esp32_shutdown_no_shortcircuit(
            ctypes.byref(mac_active), ctypes.byref(pwr), ctypes.byref(iso))
        self.assertEqual(r, -1)
        self.assertEqual(mac_active.value, 0)
        self.assertTrue(pwr.value & (1 << 17))
        self.assertTrue(iso.value & (1 << 28))
        gc = ctypes.c_uint32(0)
        bc = ctypes.c_uint32(0)
        self.assertEqual(self.esp32.t_esp32_shutdown_restores_outer_rx(
            ctypes.byref(gc), ctypes.byref(bc)), -1)
        self.assertEqual((gc.value, bc.value), (0x11223344, 0x55667788))

    def test_esp32_2buf_unterminated_and_recycle_span_corruption(self):
        active = ctypes.c_uint(0)
        fault = ctypes.c_int(0)
        head = ctypes.c_uint(0)
        bad = ctypes.c_uint(0)
        d0 = ctypes.c_uint32(0)
        # 2-buffer ring, d0 !OWNER !EOF, d1 (tail) OWNER=1 -> returns 0, stays active
        r = self.esp32_dup.t_esp32_rx_2buf_unterminated(
            0, ctypes.byref(active), ctypes.byref(fault),
            ctypes.byref(head), ctypes.byref(bad), ctypes.byref(d0))
        self.assertEqual(r, 0)
        self.assertEqual((active.value, fault.value, head.value, bad.value), (1, 0, 0, 0))
        self.assertFalse(d0.value & 0x80000000)
        # 2-buffer ring, d0 !OWNER !EOF, d1 (tail) !OWNER -> returns -4, fault=-4, active=0
        r = self.esp32_dup.t_esp32_rx_2buf_unterminated(
            1, ctypes.byref(active), ctypes.byref(fault),
            ctypes.byref(head), ctypes.byref(bad), ctypes.byref(d0))
        self.assertEqual(r, -4)
        self.assertEqual((active.value, fault.value, head.value, bad.value), (0, -4, 0, 1))
        self.assertFalse(d0.value & 0x80000000)
        # Canary (before, after) and tail->next corruption set fault=-4 and stop radio
        for kind in (0, 1, 2):
            with self.subTest(kind=kind):
                r = self.esp32_dup.t_esp32_recycle_span_corruption(
                    kind, ctypes.byref(active), ctypes.byref(fault))
                self.assertEqual(r, -4)
                self.assertEqual((active.value, fault.value), (0, -4))


if __name__ == '__main__':
    unittest.main()

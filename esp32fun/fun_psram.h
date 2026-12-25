/* SPDX-License-Identifier: MIT
 * Optional memory-mapped PSRAM bring-up. Header-only and opt-in: nothing runs
 * unless the application calls fun_psram_init(). Currently the ESP32-S3 with
 * quad (SPI/QPI) PSRAM on SPI0/SPI1 CS1; other targets report UNSUPPORTED.
 *
 * Sequence (ESP-IDF v5.3.1 esp_psram/esp32s3/esp_psram_impl_quad.c:325-402,
 * esp_psram.c and esp_system/port/cpu_start.c:498-508), with the device and
 * controller facts in targets/psram_esp32s3.h:
 *   1. CS1 on GPIO26 (IO_MUX), WP/HD for quad (ROM select_qio_pins), CS timing.
 *   2. MSPI at the low init clock (80 MHz core / 4 = 20 MHz).
 *   3. SPI1: exit QPI, read ID (twice if the first read is not valid), check
 *      the KGD byte, decode density, reset, enter QPI.
 *   4. SPI0 cache phases: QIO, 0xEB read with 6 dummy cycles, 0x38 write,
 *      24-bit address, CS1 enabled.
 *   5. Data cache 32 KB / 8 ways / 32 B, PSRAM pages mapped linearly from
 *      0x3c000000 on the data bus, DCache bus enabled for core 0.
 * No timing tuning: the supported clocks (20, 40 and 80 MHz on an 80 MHz MSPI
 * core) need none in IDF v5.3.1 for quad PSRAM. 120 MHz is refused.
 *
 * Preconditions: code, data and stack in internal SRAM (RAM image or a
 * flash-boot image whose code has been loaded into SRAM), flash not accessed
 * through the cache, and no other MSPI user (the native flash backend refuses
 * to open while the DCache is enabled, so open/close it before or after).
 * The mapped region is CPU-addressable data memory: FUN_MEMORY_EXTERNAL only.
 * It is not DMA-capable under this runtime's DMA contract (fun_dma_buffer.h
 * accepts internal SRAM only) and is not executable.
 *
 * Core 0 only: FUN_PSRAM_DCACHE_SHUT_CORE1 remains set so core 1 must not
 * access mapped PSRAM, and core 1 must be parked during fun_psram_init() and
 * fun_psram_set_divider() (both return FUN_RUNTIME_BUSY if core 1 is running).
 * On ID-probe failure or unsupported size, fun_psram_init() restores the
 * saved CS1 IO_MUX and SPI0/SPI1 timing/clock registers; WP/HD pads touched
 * by ROM select_qio_pins() are not restored.
 */
#ifndef FUN_PSRAM_H
#define FUN_PSRAM_H
#include "esp32fun.h"
#include "fun_memory.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Returned by fun_psram_init() when the device does not answer with a valid
 * ID: a board fact (no PSRAM populated), not a failed build. */
#define FUN_PSRAM_ABSENT FUN_RUNTIME_EMPTY

typedef struct {
    uint32_t id;           /* 24-bit read-ID: MFID, KGD, EID[47:40] (little-endian bytes) */
    uint32_t eid;          /* EID bits 47:40 */
    uint32_t size;         /* physical bytes from the density code */
    uint32_t mapped;       /* bytes mapped at base */
    void *base;            /* first mapped byte on the data bus */
    unsigned divider;      /* SPI0 PSRAM clock divider of the 80 MHz MSPI core */
    unsigned id_reads;     /* 1, or 2 when the first ID read was not valid */
    int initialized;
} fun_psram;

static inline unsigned fun_psram_clock_mhz(const fun_psram *p)
{
    return (p && p->divider) ? 80u / p->divider : 0u;
}

static inline fun_memory_region fun_psram_region(const fun_psram *p)
{
    fun_memory_region r = { 0, 0, 0 };
    if (p && p->initialized && p->mapped) { r.start = p->base; r.size = p->mapped; r.capabilities = FUN_MEMORY_EXTERNAL; }
    return r;
}

#if defined(ESP32FUN_ESP32S3)
#include "targets/psram_esp32s3.h"

typedef struct {               /* esp_rom_spi_cmd_t, esp_rom/include/esp32s3/rom/opi_flash.h:51-61 */
    uint16_t cmd, cmd_bits;
    uint32_t *addr;
    uint32_t addr_bits;
    uint32_t *tx;
    uint32_t tx_bits;
    uint32_t *rx;
    uint32_t rx_bits;
    uint32_t dummy_bits;
} fun_psram_rom_cmd_;

#define FUN_PSRAM_SPI_REG_(spi, offset) FUN_REG(FUN_PSRAM_SPI_BASE(spi) + (offset))
#ifndef FUN_PSRAM_ROM_
#define FUN_PSRAM_ROM_(type, address) ((type)(uintptr_t)(address))
#endif

#ifndef FUN_PSRAM_CORE1_CTL
#define FUN_PSRAM_CORE1_CTL 0x600c0000u /* SYSTEM_CORE_1_CONTROL_0 */
#endif
static inline int fun_psram_core1_running_(void)
{
    uint32_t ctl = FUN_REG(FUN_PSRAM_CORE1_CTL);
    return (ctl & 2u) && !(ctl & 1u) && !(ctl & 4u);
}

#ifndef FUN_PSRAM_SAVE
static inline uintptr_t fun_psram_irq_save_(void)
{
#if defined(__XTENSA__)
    uintptr_t state;
    __asm__ volatile("rsil %0,15\n memw" : "=a"(state) :: "memory");
    return (state & 15u) ^ 15u;
#else
    return 0u;
#endif
}
static inline void fun_psram_irq_restore_(uintptr_t token)
{
#if defined(__XTENSA__)
    uintptr_t current, level;
    __asm__ volatile("rsil %0,15\n memw\n movi %1,15\n xor %1,%1,%2\n"
        "extui %1,%1,0,4\n rsr %0,PS\n srli %0,%0,4\n slli %0,%0,4\n"
        "or %0,%0,%1\n wsr %0,PS\n rsync"
        : "=&a"(current), "=&a"(level) : "a"(token) : "memory");
#else
    (void)token;
#endif
}
#define FUN_PSRAM_SAVE() fun_psram_irq_save_()
#define FUN_PSRAM_RESTORE(t) fun_psram_irq_restore_(t)
#endif

static inline void fun_psram_cmd_(int spi, int qpi, unsigned cmd, uint32_t addr, unsigned addr_bits,
                                  unsigned dummy, uint8_t *rx, unsigned rx_bits)
{
    /* psram_exec_cmd(): esp_psram_impl_quad.c:137-159 */
    uint32_t user = FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_USER), user1 = FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_USER1);
    uint32_t user2 = FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_USER2), ctrl = FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_CTRL);
    FUN_PSRAM_ROM_(void (*)(int, int), FUN_PSRAM_ROM_SPI_SET_OP_MODE)(spi, qpi ? FUN_PSRAM_ROM_MODE_QIO : FUN_PSRAM_ROM_MODE_SLOWRD);
    if (qpi) FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_CTRL) |= FUN_PSRAM_FCMD_QUAD;
    uint32_t a = addr, rx_buf[2] = { 0, 0 };
    unsigned rx_bytes = rx && rx_bits ? (rx_bits + 7u) / 8u : 0u;
    if (rx_bytes > sizeof(rx_buf)) rx_bytes = sizeof(rx_buf);
    fun_psram_rom_cmd_ c = { (uint16_t)cmd, 8u, &a, addr_bits, 0, 0, rx_bytes ? rx_buf : 0, rx_bytes * 8u, dummy };
    FUN_PSRAM_ROM_(void (*)(int, fun_psram_rom_cmd_ *), FUN_PSRAM_ROM_SPI_CMD_CONFIG)(spi, &c);
    FUN_PSRAM_ROM_(void (*)(int, uint8_t *, uint16_t, uint8_t, int), FUN_PSRAM_ROM_SPI_CMD_START)
        (spi, rx_bytes ? (uint8_t *)rx_buf : 0, (uint16_t)rx_bytes, (uint8_t)FUN_PSRAM_ROM_SEL_CS1, 0);
    for (unsigned i = 0; i < rx_bytes; ++i) rx[i] = ((const uint8_t *)rx_buf)[i];
    FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_USER) = user;
    FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_USER1) = user1;
    FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_USER2) = user2;
    FUN_PSRAM_SPI_REG_(spi, FUN_PSRAM_CTRL) = ctrl;
}

static inline uint32_t fun_psram_clock_bits_(unsigned divider)
{
    /* mspi_timing_ll_set_psram_clock / set_flash_clock: mspi_timing_tuning_ll.h:175-200 */
    if (divider == 1u) return FUN_PSRAM_SCLK_EQU_SYSCLK;
    return ((divider - 1u) << FUN_PSRAM_SCLKCNT_N_S) | ((divider / 2u - 1u) << FUN_PSRAM_SCLKCNT_H_S) |
           ((divider - 1u) << FUN_PSRAM_SCLKCNT_L_S);
}

static inline void fun_psram_writeback(void) { FUN_PSRAM_ROM_(void (*)(void), FUN_PSRAM_ROM_WRITEBACK_ALL)(); }
static inline void fun_psram_invalidate(void) { FUN_PSRAM_ROM_(void (*)(void), FUN_PSRAM_ROM_DCACHE_INVALIDATE_ALL)(); }

/* Change the SPI0 PSRAM clock: divider 1, 2 or 4 of the 80 MHz MSPI core
 * (80, 40 or 20 MHz). Masks interrupts and requires core 1 to be parked so
 * no write slips between writeback and invalidate. */
static inline int fun_psram_set_divider(fun_psram *p, unsigned divider)
{
    if (!p || !p->initialized) return FUN_RUNTIME_STATE;
    if (divider != 1u && divider != 2u && divider != 4u) return FUN_RUNTIME_INVALID;
    uintptr_t token = FUN_PSRAM_SAVE();
    if (fun_psram_core1_running_()) { FUN_PSRAM_RESTORE(token); return FUN_RUNTIME_BUSY; }
    fun_psram_writeback();
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_CLK) = fun_psram_clock_bits_(divider);
    fun_psram_invalidate();
    p->divider = divider;
    FUN_PSRAM_RESTORE(token);
    return FUN_RUNTIME_OK;
}

static inline int fun_psram_init(fun_psram *p, unsigned divider)
{
    if (!p) return FUN_RUNTIME_INVALID;
    if (p->initialized) return FUN_RUNTIME_STATE;
    if (divider != 1u && divider != 2u && divider != 4u) return FUN_RUNTIME_INVALID;
    if (fun_psram_core1_running_()) return FUN_RUNTIME_BUSY;
    p->id = p->eid = p->size = p->mapped = 0; p->base = 0; p->divider = 0; p->id_reads = 0;
    /* The DCache must be off: an enabled DCache means another mapping (e.g.
     * flash rodata after a flash boot) may be live. MMU entries are not used
     * as the test, since a ROM download boot leaves them valid but unused. */
    if (FUN_REG(FUN_PSRAM_DCACHE_CTRL) & 1u) return FUN_RUNTIME_BUSY;

    /* Save CS1 IO_MUX and SPI0/SPI1 timing/clock registers so probe failure
     * restores them instead of leaving MSPI half-reconfigured. */
    uint32_t saved_cs1 = FUN_REG(FUN_PSRAM_CS1_IOMUX);
    uint32_t saved_smem_ac = FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SMEM_AC);
    uint32_t saved_clk_sel0 = FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_CORE_CLK_SEL);
    uint32_t saved_clk_sel1 = FUN_PSRAM_SPI_REG_(1, FUN_PSRAM_CORE_CLK_SEL);
    uint32_t saved_sram_clk0 = FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_CLK);
    uint32_t saved_clk1 = FUN_PSRAM_SPI_REG_(1, FUN_PSRAM_CLOCK);

    /* 1. psram_gpio_config / psram_set_cs_timing: esp_psram_impl_quad.c:271-305 */
    FUN_REG(FUN_PSRAM_CS1_IOMUX) &= ~FUN_PSRAM_IOMUX_MCU_SEL;            /* FUNC_SPICS1_SPICS1 = 0 */
    uint32_t spiconfig = FUN_PSRAM_ROM_(uint32_t (*)(void), FUN_PSRAM_ROM_EFUSE_SPICONFIG)();
    unsigned wp = spiconfig ? (unsigned)FUN_PSRAM_ROM_(uint32_t (*)(void), FUN_PSRAM_ROM_EFUSE_WP_PAD)() : FUN_PSRAM_WP_GPIO;
    FUN_PSRAM_ROM_(void (*)(uint8_t, uint32_t), FUN_PSRAM_ROM_SELECT_QIO_PINS)((uint8_t)wp, spiconfig);
    uint32_t ac = saved_smem_ac;
    ac &= ~((0x1fu << FUN_PSRAM_AC_HOLD_TIME_S) | (0x1fu << FUN_PSRAM_AC_SETUP_TIME_S));
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SMEM_AC) = ac | FUN_PSRAM_AC_CS_HOLD | FUN_PSRAM_AC_CS_SETUP;

    /* 2. Low-speed init clock: 80 MHz core, divider 4 on SPI0 PSRAM and SPI1. */
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_CORE_CLK_SEL) = saved_clk_sel0 & ~FUN_PSRAM_CORE_CLK_MASK;
    FUN_PSRAM_SPI_REG_(1, FUN_PSRAM_CORE_CLK_SEL) = saved_clk_sel1 & ~FUN_PSRAM_CORE_CLK_MASK;
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_CLK) = fun_psram_clock_bits_(4u);
    FUN_PSRAM_SPI_REG_(1, FUN_PSRAM_CLOCK) = fun_psram_clock_bits_(4u);

    /* 3. Identify over SPI1: esp_psram_impl_quad.c:333-364 */
    fun_psram_cmd_(1, 1, FUN_PSRAM_CMD_EXIT_QMODE, 0, 0, 0, 0, 0);
    uint32_t id = 0;
    for (p->id_reads = 1; p->id_reads <= 2u; ++p->id_reads) {
        id = 0;
        fun_psram_cmd_(1, 0, FUN_PSRAM_CMD_READ_ID, 0, 24u, 0, (uint8_t *)&id, 24u);
        if (((id >> 8) & 0xffu) == FUN_PSRAM_ID_KGD) break;
    }
    p->id = id & 0xffffffu;
    int fail = 0;
    if (((id >> 8) & 0xffu) != FUN_PSRAM_ID_KGD) {
        p->id_reads = 2;
        fail = FUN_PSRAM_ABSENT;
    } else {
        p->eid = (id >> 16) & 0xffu;
        unsigned density = (p->eid >> 5) & 7u;
        p->size = p->eid == 0x26u ? 8u << 20 : density == 0u ? 2u << 20 : density == 1u ? 4u << 20 :
                  density == 2u ? 8u << 20 : 0u;
        /* An 8 MB part in 2T mode is used as 4 MB by IDF (:357-359); refuse rather than guess. */
        if (!p->size || p->size > (4u << 20)) fail = FUN_RUNTIME_INVALID;
    }
    if (fail) {
        FUN_PSRAM_SPI_REG_(1, FUN_PSRAM_CLOCK) = saved_clk1;
        FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_CLK) = saved_sram_clk0;
        FUN_PSRAM_SPI_REG_(1, FUN_PSRAM_CORE_CLK_SEL) = saved_clk_sel1;
        FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_CORE_CLK_SEL) = saved_clk_sel0;
        FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SMEM_AC) = saved_smem_ac;
        FUN_REG(FUN_PSRAM_CS1_IOMUX) = saved_cs1;
        return fail;
    }
    fun_psram_cmd_(1, 0, FUN_PSRAM_CMD_RESET_EN, 0, 0, 0, 0, 0);
    fun_psram_cmd_(1, 0, FUN_PSRAM_CMD_RESET, 0, 0, 0, 0, 0);
    fun_psram_cmd_(1, 0, FUN_PSRAM_CMD_ENTER_QMODE, 0, 0, 0, 0, 0);

    /* 4. config_psram_spi_phases: esp_psram_impl_quad.c:378-402 */
    uint32_t sctrl = FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_CACHE_SCTRL);
    sctrl &= ~(FUN_PSRAM_SCTRL_DIO | (0x3fu << FUN_PSRAM_SCTRL_ADDR_BITLEN_S) | (0x3fu << FUN_PSRAM_SCTRL_RDUMMY_S));
    sctrl |= FUN_PSRAM_SCTRL_QIO | FUN_PSRAM_SCTRL_RCMD | FUN_PSRAM_SCTRL_WCMD | FUN_PSRAM_SCTRL_RD_DUMMY |
             (23u << FUN_PSRAM_SCTRL_ADDR_BITLEN_S) | ((FUN_PSRAM_FAST_READ_QUAD_DUMMY - 1u) << FUN_PSRAM_SCTRL_RDUMMY_S);
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_CACHE_SCTRL) = sctrl;
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_DWR_CMD) = (7u << FUN_PSRAM_CMD_BITLEN_S) | FUN_PSRAM_CMD_QUAD_WRITE;
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_DRD_CMD) = (7u << FUN_PSRAM_CMD_BITLEN_S) | FUN_PSRAM_CMD_FAST_READ_QUAD;
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_MISC) &= ~FUN_PSRAM_CS1_DIS;
    FUN_PSRAM_SPI_REG_(0, FUN_PSRAM_SRAM_CLK) = fun_psram_clock_bits_(divider);

    /* 5. RAM-app cache/MMU init (mmu_hal.c:18-26, cpu_start.c:517-534), data
     * cache mode (cpu_start.c:505-508), MMU entries (ext_mem_defs.h) and the
     * core-0 DBUS (cache_ll.h:573-579). */
    FUN_PSRAM_ROM_(void (*)(void), FUN_PSRAM_ROM_BOOT_CACHE_INIT)();
    FUN_PSRAM_ROM_(void (*)(uint32_t, uint32_t), FUN_PSRAM_ROM_SET_IDROM_MMU_SIZE)(0u, FUN_PSRAM_DROM_MMU_MAX_END);
    uint32_t autoload = FUN_PSRAM_ROM_(uint32_t (*)(void), FUN_PSRAM_ROM_DCACHE_SUSPEND)();
    FUN_PSRAM_ROM_(void (*)(uint32_t, uint8_t, uint8_t), FUN_PSRAM_ROM_CONFIG_DCACHE_MODE)
        (FUN_PSRAM_DCACHE_BYTES, FUN_PSRAM_DCACHE_WAYS, FUN_PSRAM_DCACHE_LINE);
    FUN_PSRAM_ROM_(void (*)(uint32_t), FUN_PSRAM_ROM_DCACHE_RESUME)(autoload);
    unsigned pages = p->size / FUN_PSRAM_PAGE;
    for (unsigned i = 0; i < pages; ++i)
        FUN_REG(FUN_PSRAM_MMU_TABLE + 4u * i) = FUN_PSRAM_MMU_SPIRAM | i;
    FUN_REG(FUN_PSRAM_DCACHE_CTRL1) &= ~FUN_PSRAM_DCACHE_SHUT_CORE0;
    fun_psram_invalidate();
    if (!(FUN_REG(FUN_PSRAM_DCACHE_CTRL) & 1u)) FUN_PSRAM_ROM_(void (*)(uint32_t), FUN_PSRAM_ROM_DCACHE_ENABLE)(0);
    p->mapped = pages * FUN_PSRAM_PAGE;
    p->base = (void *)(uintptr_t)FUN_PSRAM_DBUS_BASE;
    p->divider = divider;
    p->initialized = 1;
    return FUN_RUNTIME_OK;
}
#else
static inline int fun_psram_init(fun_psram *p, unsigned divider) { (void)p; (void)divider; return FUN_RUNTIME_INVALID; }
static inline int fun_psram_set_divider(fun_psram *p, unsigned divider) { (void)p; (void)divider; return FUN_RUNTIME_INVALID; }
static inline void fun_psram_writeback(void) {}
static inline void fun_psram_invalidate(void) {}
#endif
#ifdef __cplusplus
}
#endif
#endif

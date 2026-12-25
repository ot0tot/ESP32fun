/* SPDX-License-Identifier: MIT
 * SD card in native SD mode (1-bit or 4-bit bus) on the SDMMC host, as a
 * fun_block_device, with the same identity fields and limits as fun_sd_spi.h.
 * Polled; data moves by the host's internal DMA through an uncached bounce
 * buffer (see the data path below); no interrupts. Header-only.
 *
 * Host: DesignWare-style SDMMC controller; register offsets and bits from
 * ESP-IDF v5.5.6 soc/esp32p4/register/hw_ver3/soc/sdmmc_reg.h (S:line) and
 * sdmmc_struct.h. Target facts (base, clocks, pins) in targets/sdmmc_<chip>.h;
 * currently the ESP32-P4 slot 0 only.
 *
 * Card protocol (SD Physical Layer Simplified Specification): CMD0, CMD8
 * (0x1AA), ACMD41 (HCS, 3.2-3.4 V) until ready, CMD2 (CID), CMD3 (RCA), CMD9
 * (CSD), CMD7 (select), optional ACMD6 (4-bit), CMD16 (512 B, SDSC only).
 * Data: CMD17/18 read, CMD24/25 write with the host's auto-stop CMD12,
 * CMD13 status for sync. Supply and card power are the application's job
 * (power-cycle the card if it was last used in SPI mode: SPI mode is left
 * only by power-off).
 */
#ifndef FUN_SDMMC_H
#define FUN_SDMMC_H
#include "fun_sd_spi.h"   /* fun_sd_limits, FUN_SD_* types, fun_sd_csd_blocks */
#if defined(ESP32FUN_ESP32P4)
#include "targets/sdmmc_esp32p4.h"
#include "targets/boot_sram_p4.h"
#include "fun_retained.h"
#else
#error "fun_sdmmc.h: no SDMMC host facts for this chip (see targets/sdmmc_esp32p4.h)"
#endif
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_SDMMC_REG(offset) FUN_REG(FUN_SDMMC_BASE + (offset))
#define FUN_SDMMC_CTRL FUN_SDMMC_REG(0x00)    /* reset b0 fifo_reset b1 dma_reset b2 int_enable b4 dma_enable b5 use_idmac b25 (S:17-51) */
#define FUN_SDMMC_CLKDIV FUN_SDMMC_REG(0x08)  /* divider0 [7:0], ratio 2n, 0 = bypass (S:124) */
#define FUN_SDMMC_CLKSRC FUN_SDMMC_REG(0x0c)  /* card0 [1:0] divider select (S:165) */
#define FUN_SDMMC_CLKENA FUN_SDMMC_REG(0x10)  /* cclk_enable b0, lp_enable b16 (S:184) */
#define FUN_SDMMC_TMOUT FUN_SDMMC_REG(0x14)   /* response [7:0], data [31:8] (S:208) */
#define FUN_SDMMC_CTYPE FUN_SDMMC_REG(0x18)   /* card0 4-bit b0 (S:233) */
#define FUN_SDMMC_BLKSIZ FUN_SDMMC_REG(0x1c)
#define FUN_SDMMC_BYTCNT FUN_SDMMC_REG(0x20)
#define FUN_SDMMC_INTMASK FUN_SDMMC_REG(0x24)
#define FUN_SDMMC_CMDARG FUN_SDMMC_REG(0x28)
#define FUN_SDMMC_CMD FUN_SDMMC_REG(0x2c)
#define FUN_SDMMC_RESP(i) FUN_SDMMC_REG(0x30u + 4u * (i))
#define FUN_SDMMC_RINTSTS FUN_SDMMC_REG(0x44)  /* raw status, write 1 to clear (S:596) */
#define FUN_SDMMC_STATUS FUN_SDMMC_REG(0x48)   /* fifo_full b3, data_busy b9, fifo_count [29:17] (S:636-726) */
#define FUN_SDMMC_BMOD FUN_SDMMC_REG(0x80)

/* CMD bits (S:335-505) */
#define FUN_SDMMC_CMD_RESP (1u << 6)
#define FUN_SDMMC_CMD_LONG (1u << 7)
#define FUN_SDMMC_CMD_CRC (1u << 8)
#define FUN_SDMMC_CMD_DATA (1u << 9)
#define FUN_SDMMC_CMD_WRITE (1u << 10)
#define FUN_SDMMC_CMD_AUTO_STOP (1u << 12)
#define FUN_SDMMC_CMD_WAIT_PREV (1u << 13)
#define FUN_SDMMC_CMD_INIT (1u << 15)
#define FUN_SDMMC_CMD_UPDATE_CLK (1u << 21)
#define FUN_SDMMC_CMD_HOLD (1u << 29)        /* IDF always sets it (sdmmc_host.c:445-446) */
#define FUN_SDMMC_CMD_START (1u << 31)
/* Interrupt status bits (S:1496-1523) */
#define FUN_SDMMC_INT_RESP_ERR (1u << 1)
#define FUN_SDMMC_INT_CMD_DONE (1u << 2)
#define FUN_SDMMC_INT_DATA_OVER (1u << 3)
#define FUN_SDMMC_INT_RCRC (1u << 6)
#define FUN_SDMMC_INT_DCRC (1u << 7)
#define FUN_SDMMC_INT_RTO (1u << 8)
#define FUN_SDMMC_INT_DRTO (1u << 9)
#define FUN_SDMMC_INT_HTO (1u << 10)
#define FUN_SDMMC_INT_FRUN (1u << 11)
#define FUN_SDMMC_INT_HLE (1u << 12)
#define FUN_SDMMC_INT_SBE (1u << 13)
#define FUN_SDMMC_INT_ACD (1u << 14)
#define FUN_SDMMC_INT_EBE (1u << 15)
#define FUN_SDMMC_INT_CMD_ERRORS (FUN_SDMMC_INT_RESP_ERR | FUN_SDMMC_INT_RCRC | FUN_SDMMC_INT_RTO | FUN_SDMMC_INT_HLE)
#define FUN_SDMMC_INT_DATA_ERRORS (FUN_SDMMC_INT_DCRC | FUN_SDMMC_INT_DRTO | FUN_SDMMC_INT_HTO | \
                                   FUN_SDMMC_INT_FRUN | FUN_SDMMC_INT_SBE | FUN_SDMMC_INT_EBE)

#define FUN_SDMMC_CHUNK_BLOCKS 8u
#ifndef FUN_SDMMC_DELAY_US
#define FUN_SDMMC_DELAY_US(us) Delay_Us(us)
#endif
#ifndef FUN_SDMMC_MAX_POLLS
#define FUN_SDMMC_MAX_POLLS 0x7fffffffu
#endif
#ifndef FUN_SDMMC_UNCACHED                /* a host model may map these itself */
#define FUN_SDMMC_UNCACHED(p) ((volatile uint32_t *)((uintptr_t)(p) + FUN_SRAM_UNCACHED))
#define FUN_SDMMC_CHECK_DMA_ADDR_ 1
#endif
#ifndef FUN_SDMMC_FENCE
#define FUN_SDMMC_FENCE() __asm__ volatile ("fence rw, rw" ::: "memory")
#endif

typedef struct {
    uint64_t (*now)(void *context);   /* microseconds, as for fun_sd */
    void *clock_context;
    fun_sd_limits limits;
    uint32_t fast_hz;                 /* requested transfer clock (<= 20 MHz here) */
    uint8_t want_width;               /* 1 or 4 */
    /* filled by init */
    uint32_t blocks, ocr, rca, hz;
    uint8_t type, ready, width;
    uint8_t csd[16], cid[16];
    uint32_t commands, crc_errors, timeouts, retries, inits;
    uint32_t last_status;             /* RINTSTS of the last failure */
    /* Caller-owned internal-SRAM IDMAC descriptor and bounce buffer (128 B aligned
     * to match the P4 L1 cache-sync granule). */
    uint32_t dma_desc[4] __attribute__((aligned(FUN_SRAM_ALIGN)));
    uint32_t dma_bounce[FUN_SDMMC_CHUNK_BLOCKS * FUN_BLOCK_SIZE / 4u] __attribute__((aligned(FUN_SRAM_ALIGN)));
} fun_sdmmc;

static inline int fun_sdmmc_fail_(fun_sdmmc *sd, int error) { sd->ready = 0; return error; }

static inline int fun_sdmmc_wait_start_(fun_sdmmc *sd)
{
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0; FUN_SDMMC_CMD & FUN_SDMMC_CMD_START; ++polls)
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > 100000u) || polls >= FUN_SDMMC_MAX_POLLS) {
            ++sd->timeouts;
            return -1;
        }
    return 0;
}

/* Clock-update command: no CMD_DONE is raised; start clears when taken (S:441-452). */
static inline int fun_sdmmc_update_clock_(fun_sdmmc *sd)
{
    FUN_SDMMC_CMD = FUN_SDMMC_CMD_START | FUN_SDMMC_CMD_HOLD | FUN_SDMMC_CMD_UPDATE_CLK | FUN_SDMMC_CMD_WAIT_PREV;
    return fun_sdmmc_wait_start_(sd);
}

/* Host clock = 160 MHz / host_div (2..16); card clock = host / (2 * card_div), 0 = bypass. */
static inline int fun_sdmmc_clock_(fun_sdmmc *sd, unsigned host_div, unsigned card_div)
{
    if (host_div < 2u || host_div > 16u || card_div > 255u) return -1;
    FUN_SDMMC_CLKENA = 0;
    if (fun_sdmmc_update_clock_(sd)) return -1;
    uint32_t c2 = FUN_REG(FUN_SDMMC_CLK_CTRL02) & ~(FUN_SDMMC_EDGE_MASK | FUN_SDMMC_PHASE_MASK);
    c2 |= ((host_div - 1u) << 9) | ((host_div / 2u - 1u) << 13) | ((host_div - 1u) << 17) | FUN_SDMMC_PHASE_DEFAULT;
    FUN_REG(FUN_SDMMC_CLK_CTRL02) = c2;
    FUN_REG(FUN_SDMMC_CLK_CTRL02) = c2 | FUN_SDMMC_CFG_UPDATE;
    FUN_REG(FUN_SDMMC_CLK_CTRL02) = c2;
    FUN_SDMMC_CLKSRC = 0;
    FUN_SDMMC_CLKDIV = card_div;
    if (fun_sdmmc_update_clock_(sd)) return -1;
    FUN_SDMMC_CLKENA = 1u;                        /* clock runs continuously (no low-power gating) */
    if (fun_sdmmc_update_clock_(sd)) return -1;
    sd->hz = FUN_SDMMC_SOURCE_HZ / host_div / (card_div ? 2u * card_div : 1u);
    return 0;
}

/* Sends one command, waits for CMD_DONE. Returns 0, NO_MEDIA (response
 * timeout), IO (CRC/response error) or TIMEOUT (host never finished). */
static inline int fun_sdmmc_command_(fun_sdmmc *sd, unsigned index, uint32_t arg, uint32_t flags)
{
    if (fun_sdmmc_wait_start_(sd)) return FUN_BLOCK_TIMEOUT;
    FUN_SDMMC_RINTSTS = 0xffffffffu;
    FUN_SDMMC_CMDARG = arg;
    FUN_SDMMC_CMD = FUN_SDMMC_CMD_START | FUN_SDMMC_CMD_HOLD | flags | (index & 63u) |
                    (index == 0 ? FUN_SDMMC_CMD_INIT : FUN_SDMMC_CMD_WAIT_PREV);
    ++sd->commands;
    if (fun_sdmmc_wait_start_(sd)) return FUN_BLOCK_TIMEOUT;
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0;; ++polls) {
        uint32_t st = FUN_SDMMC_RINTSTS;
        if (st & FUN_SDMMC_INT_CMD_DONE) {
            if (st & FUN_SDMMC_INT_RTO) { sd->last_status = st; return FUN_BLOCK_NO_MEDIA; }
            if (st & (FUN_SDMMC_INT_RCRC | FUN_SDMMC_INT_RESP_ERR)) { sd->last_status = st; ++sd->crc_errors; return FUN_BLOCK_IO; }
            FUN_SDMMC_RINTSTS = FUN_SDMMC_INT_CMD_DONE;
            return 0;
        }
        if (st & FUN_SDMMC_INT_HLE) { sd->last_status = st; return FUN_BLOCK_IO; }
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > 100000u) || polls >= FUN_SDMMC_MAX_POLLS) {
            sd->last_status = st;
            ++sd->timeouts;
            return FUN_BLOCK_TIMEOUT;
        }
    }
}

static inline int fun_sdmmc_check_r1_(fun_sdmmc *sd)
{
    uint32_t status = FUN_SDMMC_RESP(0);
    if (status & 0xfff80000u) { sd->last_status = status; return FUN_BLOCK_IO; }
    return 0;
}

#define FUN_SDMMC_R1 (FUN_SDMMC_CMD_RESP | FUN_SDMMC_CMD_CRC)
#define FUN_SDMMC_R2 (FUN_SDMMC_CMD_RESP | FUN_SDMMC_CMD_LONG | FUN_SDMMC_CMD_CRC)
#define FUN_SDMMC_R3 (FUN_SDMMC_CMD_RESP)      /* R3 (OCR) carries no valid CRC */

static inline int fun_sdmmc_app_(fun_sdmmc *sd, unsigned index, uint32_t arg, uint32_t flags)
{
    int r = fun_sdmmc_command_(sd, 55, sd->rca << 16, FUN_SDMMC_R1);
    if (r) return r;
    r = fun_sdmmc_check_r1_(sd);
    if (r) return r;
    if (!(FUN_SDMMC_RESP(0) & (1u << 5))) { sd->last_status = FUN_SDMMC_RESP(0); return FUN_BLOCK_IO; }
    return fun_sdmmc_command_(sd, index, arg, flags);
}

static inline void fun_sdmmc_long_(uint8_t out[16])
{
    /* RESP3..RESP0 hold response bits 127..0 (bit n of the spec = bit n here). */
    for (unsigned w = 0; w < 4u; ++w) {
        uint32_t v = FUN_SDMMC_RESP(3u - w);
        for (unsigned b = 0; b < 4u; ++b) out[4u * w + b] = (uint8_t)(v >> (24u - 8u * b));
    }
}

/* Waits for the card to release DAT0 busy (R1b, write programming). */
static inline int fun_sdmmc_wait_busy_(fun_sdmmc *sd, uint32_t limit_us)
{
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0; FUN_SDMMC_STATUS & (1u << 9); ++polls)
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > limit_us) || polls >= FUN_SDMMC_MAX_POLLS) {
            ++sd->timeouts;
            return -1;
        }
    return 0;
}

/* After a write, DAT0 busy alone is not proof the card has finished: busy can
 * start a few clocks after DATA_OVER, and a card still programming ignores
 * CMD24/25 in SD mode (no response, seen as RTO on the next write). Poll CMD13
 * until the card is back in tran with READY_FOR_DATA (SD Physical Layer
 * Simplified Specification 4.10.1: current_state bits 12:9, bit 8). */
static inline int fun_sdmmc_wait_ready_(fun_sdmmc *sd, uint32_t limit_us)
{
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0;; ++polls) {
        int r = fun_sdmmc_command_(sd, 13, sd->rca << 16, FUN_SDMMC_CMD_RESP | FUN_SDMMC_CMD_CRC);
        if (r) return r;
        uint32_t status = FUN_SDMMC_RESP(0);
        if (status & 0xfff80000u) { sd->last_status = status; return FUN_BLOCK_IO; }
        if (((status >> 9) & 15u) == 4u && (status & (1u << 8))) return 0;
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > limit_us) || polls >= FUN_SDMMC_MAX_POLLS) {
            ++sd->timeouts;
            return FUN_BLOCK_TIMEOUT;
        }
    }
}

static inline void fun_sdmmc_pin_(unsigned pin, int pullup)
{
    uint32_t v = FUN_SDMMC_IOMUX(pin);
    v &= ~(FUN_SDMMC_IOMUX_SEL_MASK | FUN_SDMMC_IOMUX_PD | FUN_SDMMC_IOMUX_PU | FUN_SDMMC_IOMUX_DRV_MASK);
    v |= FUN_SDMMC_IOMUX_IE | FUN_SDMMC_IOMUX_DRV_MASK | (pullup ? FUN_SDMMC_IOMUX_PU : 0u); /* function 0 = SDMMC, drive 3 */
    FUN_SDMMC_IOMUX(pin) = v;
}

/* Host bring-up: clocks, reset, PIO mode, pins, 400 kHz identification clock. */
static inline int fun_sdmmc_host_init_(fun_sdmmc *sd)
{
    FUN_REG(FUN_SDMMC_SYS_CLK) |= FUN_SDMMC_SYS_CLK_BIT;
    FUN_REG(FUN_SDMMC_RESET) |= FUN_SDMMC_RESET_BIT;
    FUN_REG(FUN_SDMMC_RESET) &= ~FUN_SDMMC_RESET_BIT;
    FUN_REG(FUN_SDMMC_REF160_GATE) |= 1u;
    uint32_t c1 = FUN_REG(FUN_SDMMC_CLK_CTRL01) & ~(FUN_SDMMC_SRC_SEL | FUN_SDMMC_HS_MODE);
    FUN_REG(FUN_SDMMC_CLK_CTRL01) = c1 | FUN_SDMMC_LS_CLK_EN;  /* PLL_F160M source */
    /* host clock for the reset: 160 MHz / 2, as IDF does first (sdmmc_host.c:513) */
    uint32_t c2 = FUN_REG(FUN_SDMMC_CLK_CTRL02) & ~(FUN_SDMMC_EDGE_MASK | FUN_SDMMC_PHASE_MASK);
    c2 |= (1u << 9) | (0u << 13) | (1u << 17) | FUN_SDMMC_PHASE_DEFAULT;
    FUN_REG(FUN_SDMMC_CLK_CTRL02) = c2;
    FUN_REG(FUN_SDMMC_CLK_CTRL02) = c2 | FUN_SDMMC_CFG_UPDATE;
    FUN_REG(FUN_SDMMC_CLK_CTRL02) = c2;
    FUN_SDMMC_DELAY_US(10);
    /* controller, FIFO and DMA reset together; self-clearing (sdmmc_host.c:126-158) */
    FUN_SDMMC_CTRL |= 7u;
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0; FUN_SDMMC_CTRL & 7u; ++polls)
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > 100000u) || polls >= FUN_SDMMC_MAX_POLLS)
            return FUN_BLOCK_TIMEOUT;
    FUN_SDMMC_RINTSTS = 0xffffffffu;
    FUN_SDMMC_INTMASK = 0;
    FUN_SDMMC_CTRL &= ~((1u << 4) | (1u << 5) | (1u << 25));   /* no interrupts, no DMA */
    FUN_SDMMC_BMOD = 0;
    FUN_SDMMC_TMOUT = 0xffffffffu;                             /* data and response timeouts at maximum */
    FUN_SDMMC_CTYPE = 0;                                       /* 1-bit */
    /* Matrix inputs without CD/WP wiring: present, not write-protected, no card interrupt. */
    FUN_SDMMC_IN_SEL(FUN_SDMMC_SIG_CD) = 0x3eu | (1u << 7);
    FUN_SDMMC_IN_SEL(FUN_SDMMC_SIG_WP) = 0x3fu | (1u << 6) | (1u << 7);
    FUN_SDMMC_IN_SEL(FUN_SDMMC_SIG_INT) = 0x3fu | (1u << 7);
    fun_sdmmc_pin_(FUN_SDMMC_PIN_CLK, 0);
    fun_sdmmc_pin_(FUN_SDMMC_PIN_CMD, 1);
    fun_sdmmc_pin_(FUN_SDMMC_PIN_D0, 1);
    fun_sdmmc_pin_(FUN_SDMMC_PIN_D1, 1);
    fun_sdmmc_pin_(FUN_SDMMC_PIN_D2, 1);
    /* 1-bit mode: DAT3 held high as a GPIO so the card stays in SD mode (sdmmc_host.c:765-780). */
    if (fun_pin_mode(FUN_SDMMC_PIN_D3, FUN_OUTPUT)) return FUN_BLOCK_INVALID;
    fun_digital_write(FUN_SDMMC_PIN_D3, 1);
    return fun_sdmmc_clock_(sd, 10u, 20u) ? FUN_BLOCK_TIMEOUT : 0;      /* 16 MHz / 40 = 400 kHz */
}

static inline int fun_sdmmc_read_(void *context, uint32_t block, void *data, uint32_t count);
static inline int fun_sdmmc_write_(void *context, uint32_t block, const void *data, uint32_t count);
static inline int fun_sdmmc_sync_(void *context);

static inline uint32_t fun_sdmmc_address_(const fun_sdmmc *sd, uint32_t block)
{
    return sd->type == FUN_SD_V2_SDHC ? block : block * FUN_BLOCK_SIZE;
}

static inline int fun_sdmmc_dma_addr_ok_(const void *p, size_t bytes)
{
#ifdef FUN_SDMMC_CHECK_DMA_ADDR_
    uintptr_t a = (uintptr_t)p;
    if (a < FUN_SRAM_BEGIN || a >= FUN_SRAM_END || bytes > FUN_SRAM_END - a) return 0;
#else
    (void)p; (void)bytes;
#endif
    return 1;
}

/* Identifies and selects the card and fills `device`. Repeatable. Returns 0,
 * NO_MEDIA, TIMEOUT (ACMD41 never ready), UNSUPPORTED or IO. */
static inline int fun_sdmmc_init(fun_sdmmc *sd, fun_block_device *device)
{
    if (!sd || !device || !sd->now ||
        ((uintptr_t)sd->dma_desc & (FUN_SRAM_ALIGN - 1u)) ||
        ((uintptr_t)sd->dma_bounce & (FUN_SRAM_ALIGN - 1u)) ||
        !fun_sdmmc_dma_addr_ok_(sd->dma_desc, sizeof(sd->dma_desc)) ||
        !fun_sdmmc_dma_addr_ok_(sd->dma_bounce, sizeof(sd->dma_bounce)))
        return FUN_BLOCK_INVALID;
    /* Flush and invalidate any dirty .bss/memset cache lines before accessing
     * dma_desc and dma_bounce exclusively through the uncached alias. */
    if (fun_retained_writeback_invalidate(sd->dma_desc, (uint32_t)sizeof(sd->dma_desc)) ||
        fun_retained_writeback_invalidate(sd->dma_bounce, (uint32_t)sizeof(sd->dma_bounce)))
        return fun_sdmmc_fail_(sd, FUN_BLOCK_TIMEOUT);
    if (!sd->limits.init_us) sd->limits.init_us = 1000000u;
    if (!sd->limits.read_us) sd->limits.read_us = 100000u;
    if (!sd->limits.write_us) sd->limits.write_us = 500000u;
    if (sd->want_width != 4u) sd->want_width = 1u;
    if (!sd->fast_hz) sd->fast_hz = 20000000u;
    sd->ready = 0; sd->type = FUN_SD_NONE; sd->blocks = 0; sd->rca = 0; sd->width = 1; ++sd->inits;
    device->context = sd; device->block_count = 0;
    device->read = fun_sdmmc_read_; device->write = fun_sdmmc_write_; device->sync = fun_sdmmc_sync_;
    int r = fun_sdmmc_host_init_(sd);
    if (r) return fun_sdmmc_fail_(sd, r);
    r = fun_sdmmc_command_(sd, 0, 0, 0);
    if (r) return fun_sdmmc_fail_(sd, r);
    r = fun_sdmmc_command_(sd, 8, 0x1aau, FUN_SDMMC_R1);
    int v2 = 0;
    if (!r) { if ((FUN_SDMMC_RESP(0) & 0xfffu) != 0x1aau) return fun_sdmmc_fail_(sd, FUN_SD_UNSUPPORTED); v2 = 1; }
    else if (r != FUN_BLOCK_NO_MEDIA) return fun_sdmmc_fail_(sd, r);
    /* Re-issue CMD0 for SD v1.x cards to clear any ILLEGAL_COMMAND latched by CMD8. */
    if (!v2 && (r = fun_sdmmc_command_(sd, 0, 0, 0))) return fun_sdmmc_fail_(sd, r);
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t attempts = 0;; ++attempts) {
        r = fun_sdmmc_app_(sd, 41, (v2 ? (1u << 30) : 0u) | 0x00ff8000u, FUN_SDMMC_R3);
        if (r) return fun_sdmmc_fail_(sd, r);
        sd->ocr = FUN_SDMMC_RESP(0);
        if (sd->ocr & (1u << 31)) break;
        ++sd->retries;
        if (sd->now(sd->clock_context) - t0 > sd->limits.init_us || attempts >= 100000u)
            return fun_sdmmc_fail_(sd, FUN_BLOCK_TIMEOUT);
        FUN_SDMMC_DELAY_US(1000);
    }
    if (!(sd->ocr & (3u << 20))) return fun_sdmmc_fail_(sd, FUN_SD_UNSUPPORTED);   /* 3.2-3.4 V */
    sd->type = !v2 ? FUN_SD_V1_SDSC : (sd->ocr & (1u << 30)) ? FUN_SD_V2_SDHC : FUN_SD_V2_SDSC;
    if ((r = fun_sdmmc_command_(sd, 2, 0, FUN_SDMMC_R2))) return fun_sdmmc_fail_(sd, r);
    fun_sdmmc_long_(sd->cid);
    if ((r = fun_sdmmc_command_(sd, 3, 0, FUN_SDMMC_R1))) return fun_sdmmc_fail_(sd, r);
    sd->rca = FUN_SDMMC_RESP(0) >> 16;
    if (!sd->rca) return fun_sdmmc_fail_(sd, FUN_BLOCK_IO);
    if ((r = fun_sdmmc_command_(sd, 9, sd->rca << 16, FUN_SDMMC_R2))) return fun_sdmmc_fail_(sd, r);
    fun_sdmmc_long_(sd->csd);
    unsigned structure = fun_sd_bits_(sd->csd, 127, 126);
    if ((sd->type == FUN_SD_V2_SDHC) != (structure == 1u)) return fun_sdmmc_fail_(sd, FUN_BLOCK_IO);
    sd->blocks = fun_sd_csd_blocks(sd->csd);
    if (!sd->blocks) return fun_sdmmc_fail_(sd, FUN_SD_UNSUPPORTED);
    if ((r = fun_sdmmc_command_(sd, 7, sd->rca << 16, FUN_SDMMC_R1))) return fun_sdmmc_fail_(sd, r);
    if ((r = fun_sdmmc_check_r1_(sd))) return fun_sdmmc_fail_(sd, r);
    if (fun_sdmmc_wait_busy_(sd, sd->limits.write_us)) return fun_sdmmc_fail_(sd, FUN_BLOCK_TIMEOUT);
    if (sd->type != FUN_SD_V2_SDHC) {
        if ((r = fun_sdmmc_command_(sd, 16, FUN_BLOCK_SIZE, FUN_SDMMC_R1))) return fun_sdmmc_fail_(sd, r);
        if ((r = fun_sdmmc_check_r1_(sd))) return fun_sdmmc_fail_(sd, r);
    }
    if (sd->want_width == 4u) {
        if ((r = fun_sdmmc_app_(sd, 6, 2u, FUN_SDMMC_R1))) return fun_sdmmc_fail_(sd, r);
        if ((r = fun_sdmmc_check_r1_(sd))) return fun_sdmmc_fail_(sd, r);
        fun_sdmmc_pin_(FUN_SDMMC_PIN_D3, 1);                /* DAT3 back to the host */
        FUN_SDMMC_CTYPE = 1u;
        sd->width = 4;
    }
    /* Transfer clock: 160 MHz / host_div, using card_div when fast_hz < 10 MHz. */
    uint32_t req_hz = sd->fast_hz;
    if (req_hz > FUN_SDMMC_SOURCE_HZ / 8u) req_hz = FUN_SDMMC_SOURCE_HZ / 8u;
    unsigned host_div = (FUN_SDMMC_SOURCE_HZ + req_hz - 1u) / req_hz;
    unsigned card_div = 0u;
    if (host_div < 8u) host_div = 8u;                       /* <= 20 MHz: default speed, no tuning */
    else if (host_div > 16u) {
        host_div = 16u;
        uint32_t host_hz = FUN_SDMMC_SOURCE_HZ / host_div;
        card_div = (host_hz + 2u * req_hz - 1u) / (2u * req_hz);
        if (card_div < 1u) card_div = 1u;
        if (card_div > 255u) card_div = 255u;
    }
    if (fun_sdmmc_clock_(sd, host_div, card_div)) return fun_sdmmc_fail_(sd, FUN_BLOCK_TIMEOUT);
    device->block_count = sd->blocks;
    sd->ready = 1;
    return 0;
}

/* Data phase helpers: FIFO counted in 32-bit words (STATUS.fifo_count [29:17]). */
static inline int fun_sdmmc_data_end_(fun_sdmmc *sd, int auto_stop, uint32_t limit_us)
{
    uint32_t want = FUN_SDMMC_INT_DATA_OVER | (auto_stop ? FUN_SDMMC_INT_ACD : 0u);
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0;; ++polls) {
        uint32_t st = FUN_SDMMC_RINTSTS;
        if (st & FUN_SDMMC_INT_DATA_ERRORS) {
            sd->last_status = st;
            if (st & (FUN_SDMMC_INT_DCRC | FUN_SDMMC_INT_EBE)) ++sd->crc_errors;
            return st & FUN_SDMMC_INT_DRTO ? FUN_BLOCK_TIMEOUT : FUN_BLOCK_IO;
        }
        if ((st & want) == want) return 0;
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > limit_us) || polls >= FUN_SDMMC_MAX_POLLS) {
            sd->last_status = st;
            ++sd->timeouts;
            return FUN_BLOCK_TIMEOUT;
        }
    }
}

/* ---- Data path: internal DMA (IDMAC) through an uncached bounce buffer ----
 * CPU reads of the FIFO window do not drain the FIFO on the P4 (bench,
 * 2026-11-21: STATUS.fifo_count and TBBCNT unchanged), and IDF has no CPU
 * path either: it always uses the IDMAC (esp_driver_sdmmc/src/sdmmc_host.c:
 * 1115-1137). One chained descriptor moves up to FUN_SDMMC_CHUNK_BLOCKS
 * blocks. The descriptor and bounce buffer are internal SRAM; after the
 * one-time writeback+invalidate in fun_sdmmc_init(), the CPU touches them
 * only through the non-cacheable alias (+SOC_NON_CACHEABLE_OFFSET
 * 0x40000000, soc/esp32p4/include/soc/ext_mem_defs.h:68), and the DMA engine
 * gets the normal addresses.
 * Descriptor (hw_ver3 sdmmc_struct.h:12-41): des0 DIC b1, LD b2, FS b3,
 * CH b4, CES b30, OWN b31; des1 buffer1 size [12:0]; des2 buffer1; des3 next.
 * CTRL dma_enable b5 + use_internal_dma b25, BMOD swr b0, fb b1, de b7,
 * DBADDR 0x88, IDSTS 0x8C (fbe b2, du b4, ces b5) (S:972-1151). */
#define FUN_SDMMC_DBADDR FUN_SDMMC_REG(0x88)
#define FUN_SDMMC_IDSTS FUN_SDMMC_REG(0x8c)

static inline int fun_sdmmc_dma_chunk_(fun_sdmmc *sd, uint32_t block, uint32_t count, int write)
{
    /* FIFO and DMA reset, then IDMAC software reset */
    FUN_SDMMC_CTRL |= 6u;
    uint64_t t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0; FUN_SDMMC_CTRL & 6u; ++polls)
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > 10000u) || polls >= FUN_SDMMC_MAX_POLLS)
            return FUN_BLOCK_TIMEOUT;
    FUN_SDMMC_BMOD = 1u;
    t0 = sd->now(sd->clock_context);
    for (uint32_t polls = 0; FUN_SDMMC_BMOD & 1u; ++polls)
        if ((polls >= 8u && sd->now(sd->clock_context) - t0 > 10000u) || polls >= FUN_SDMMC_MAX_POLLS)
            return FUN_BLOCK_TIMEOUT;
    volatile uint32_t *d = FUN_SDMMC_UNCACHED(sd->dma_desc);
    d[1] = count * FUN_BLOCK_SIZE;
    d[2] = (uint32_t)(uintptr_t)sd->dma_bounce;
    d[3] = 0;
    d[0] = (1u << 31) | (1u << 4) | (1u << 3) | (1u << 2) | (1u << 1);   /* own, chained, first, last, no int */
    FUN_SDMMC_FENCE();
    FUN_SDMMC_IDSTS = 0xffffffffu;
    FUN_SDMMC_DBADDR = (uint32_t)(uintptr_t)sd->dma_desc;
    FUN_SDMMC_CTRL |= (1u << 5) | (1u << 25);
    FUN_SDMMC_BMOD = (1u << 7) | (1u << 1);                              /* enable, fixed burst */
    FUN_SDMMC_BLKSIZ = FUN_BLOCK_SIZE;
    FUN_SDMMC_BYTCNT = count * FUN_BLOCK_SIZE;
    int r = fun_sdmmc_command_(sd, count == 1u ? (write ? 24u : 17u) : (write ? 25u : 18u),
                               fun_sdmmc_address_(sd, block),
                               FUN_SDMMC_R1 | FUN_SDMMC_CMD_DATA | (write ? FUN_SDMMC_CMD_WRITE : 0u) |
                               (count > 1u ? FUN_SDMMC_CMD_AUTO_STOP : 0u));
    if (!r) r = fun_sdmmc_check_r1_(sd);
    uint32_t data_limit = write ? sd->limits.write_us : sd->limits.read_us;
    if (!r) r = fun_sdmmc_data_end_(sd, count > 1u, data_limit);
    if (!r) {
        /* IDMAC clears OWN in des0 after retiring the final SRAM burst, which
         * can lag RINTSTS.DATA_OVER by bus cycles; poll boundedly instead of
         * failing on a single read. */
        uint64_t dt0 = sd->now(sd->clock_context);
        for (uint32_t polls = 0;; ++polls) {
            FUN_SDMMC_FENCE();
            if (!(d[0] & (1u << 31))) break;
            if (FUN_SDMMC_IDSTS & ((1u << 2) | (1u << 4) | (1u << 5))) break;
            if ((polls >= 8u && sd->now(sd->clock_context) - dt0 > data_limit) || polls >= FUN_SDMMC_MAX_POLLS) {
                ++sd->timeouts;
                r = FUN_BLOCK_TIMEOUT;
                break;
            }
        }
    }
    if (!r && (FUN_SDMMC_IDSTS & ((1u << 2) | (1u << 4) | (1u << 5)))) { sd->last_status = FUN_SDMMC_IDSTS; r = FUN_BLOCK_IO; }
    if (!r && (d[0] & (1u << 31))) { ++sd->timeouts; r = FUN_BLOCK_TIMEOUT; }   /* descriptor never consumed */
    if (!r && write && fun_sdmmc_wait_busy_(sd, sd->limits.write_us)) r = FUN_BLOCK_TIMEOUT;   /* programming */
    if (!r && write) r = fun_sdmmc_wait_ready_(sd, sd->limits.write_us);
    FUN_SDMMC_BMOD = 0;
    FUN_SDMMC_CTRL &= ~((1u << 5) | (1u << 25));
    if (r) {
        /* Reset FIFO and DMA after any data error or timeout so no stale burst remains active. */
        FUN_SDMMC_CTRL |= 6u;
        uint64_t rt0 = sd->now(sd->clock_context);
        for (uint32_t polls = 0; FUN_SDMMC_CTRL & 6u; ++polls)
            if ((polls >= 8u && sd->now(sd->clock_context) - rt0 > 10000u) || polls >= FUN_SDMMC_MAX_POLLS) break;
        FUN_SDMMC_BMOD = 1u;
        rt0 = sd->now(sd->clock_context);
        for (uint32_t polls = 0; FUN_SDMMC_BMOD & 1u; ++polls)
            if ((polls >= 8u && sd->now(sd->clock_context) - rt0 > 10000u) || polls >= FUN_SDMMC_MAX_POLLS) break;
        FUN_SDMMC_BMOD = 0;
    }
    return r;
}

static inline int fun_sdmmc_read_(void *context, uint32_t block, void *data, uint32_t count)
{
    fun_sdmmc *sd = (fun_sdmmc *)context;
    if (!sd->ready) return FUN_BLOCK_STATE;
    uint8_t *out = (uint8_t *)data;
    while (count) {
        uint32_t n = count > FUN_SDMMC_CHUNK_BLOCKS ? FUN_SDMMC_CHUNK_BLOCKS : count;
        int r = fun_sdmmc_dma_chunk_(sd, block, n, 0);
        if (r) return fun_sdmmc_fail_(sd, r);
        volatile uint32_t *b = FUN_SDMMC_UNCACHED(sd->dma_bounce);
        for (uint32_t i = 0; i < n * FUN_BLOCK_SIZE / 4u; ++i) {
            uint32_t v = b[i];
            out[4u * i] = (uint8_t)v; out[4u * i + 1u] = (uint8_t)(v >> 8);
            out[4u * i + 2u] = (uint8_t)(v >> 16); out[4u * i + 3u] = (uint8_t)(v >> 24);
        }
        out += n * FUN_BLOCK_SIZE; block += n; count -= n;
    }
    return 0;
}

static inline int fun_sdmmc_write_(void *context, uint32_t block, const void *data, uint32_t count)
{
    fun_sdmmc *sd = (fun_sdmmc *)context;
    if (!sd->ready) return FUN_BLOCK_STATE;
    const uint8_t *in = (const uint8_t *)data;
    while (count) {
        uint32_t n = count > FUN_SDMMC_CHUNK_BLOCKS ? FUN_SDMMC_CHUNK_BLOCKS : count;
        volatile uint32_t *b = FUN_SDMMC_UNCACHED(sd->dma_bounce);
        for (uint32_t i = 0; i < n * FUN_BLOCK_SIZE / 4u; ++i)
            b[i] = (uint32_t)in[4u * i] | ((uint32_t)in[4u * i + 1u] << 8) |
                   ((uint32_t)in[4u * i + 2u] << 16) | ((uint32_t)in[4u * i + 3u] << 24);
        int r = fun_sdmmc_dma_chunk_(sd, block, n, 1);
        if (r) return fun_sdmmc_fail_(sd, r);
        in += n * FUN_BLOCK_SIZE; block += n; count -= n;
    }
    return 0;
}

static inline int fun_sdmmc_sync_(void *context)
{
    fun_sdmmc *sd = (fun_sdmmc *)context;
    if (!sd->ready) return FUN_BLOCK_STATE;
    if (fun_sdmmc_wait_busy_(sd, sd->limits.write_us)) return fun_sdmmc_fail_(sd, FUN_BLOCK_TIMEOUT);
    int r = fun_sdmmc_command_(sd, 13, sd->rca << 16, FUN_SDMMC_R1);
    if (r) return fun_sdmmc_fail_(sd, r);
    /* R1 card status: error bits 31..19 must be clear, state = tran (4) */
    uint32_t status = FUN_SDMMC_RESP(0);
    if ((status & 0xfff80000u) || ((status >> 9) & 15u) != 4u) return fun_sdmmc_fail_(sd, FUN_BLOCK_IO);
    return 0;
}
#ifdef __cplusplus
}
#endif
#endif

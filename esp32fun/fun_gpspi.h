/* SPDX-License-Identifier: MIT
 * GPSPI2 hardware SPI master, CPU (W0..W15 buffer) transfers, mode 0, MSB
 * first, full duplex, signals routed through the GPIO matrix to any pins.
 * Chip select is left to the caller (a GPIO), so transfers can be chained.
 *
 * Register offsets and bits are the same on ESP32-C3, -S3, -C6 and -P4
 * (ESP-IDF v5.5.6 soc/<chip>/register/soc/spi_reg.h; P4 hw_ver3). Base
 * address, clock/reset and matrix signals come from targets/gpspi_<chip>.h;
 * currently only the P4 header exists. Header-only and opt-in.
 */
#ifndef FUN_GPSPI_H
#define FUN_GPSPI_H
#include "esp32fun.h"
#if defined(ESP32FUN_ESP32P4)
#include "targets/gpspi_esp32p4.h"
#else
#error "fun_gpspi.h: no GPSPI2 target facts for this chip yet (see targets/gpspi_esp32p4.h)"
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* spi_reg.h offsets (P4 hw_ver3 lines in brackets) */
#define FUN_GPSPI_REG(offset) FUN_REG(FUN_GPSPI_BASE + (offset))
#define FUN_GPSPI_CMD FUN_GPSPI_REG(0x00)        /* UPDATE bit 23, USR bit 24 [17-42] */
#define FUN_GPSPI_CTRL FUN_GPSPI_REG(0x08)       /* 0 = 1-line, MSB first [59-190] */
#define FUN_GPSPI_CLOCK FUN_GPSPI_REG(0x0c)      /* L [5:0] H [11:6] N [17:12] PRE [21:18] EQU 31 [195-234] */
#define FUN_GPSPI_USER FUN_GPSPI_REG(0x10)       /* DOUTDIN 0, USR_MOSI 27, USR_MISO 28 [239-408] */
#define FUN_GPSPI_USER1 FUN_GPSPI_REG(0x14)
#define FUN_GPSPI_USER2 FUN_GPSPI_REG(0x18)
#define FUN_GPSPI_MS_DLEN FUN_GPSPI_REG(0x1c)    /* bits - 1 [488-498] */
#define FUN_GPSPI_MISC FUN_GPSPI_REG(0x20)       /* CS0..5_DIS bits 0..5, CK_IDLE_EDGE 29 [503-648] */
#define FUN_GPSPI_DMA_CONF FUN_GPSPI_REG(0x30)
#define FUN_GPSPI_INT_CLR FUN_GPSPI_REG(0x38)    /* TRANS_DONE bit 12 [1242] */
#define FUN_GPSPI_INT_RAW FUN_GPSPI_REG(0x3c)    /* TRANS_DONE bit 12 [1408] */
#define FUN_GPSPI_W(i) FUN_GPSPI_REG(0x98u + 4u * (i))
#define FUN_GPSPI_SLAVE FUN_GPSPI_REG(0xe0)      /* SLAVE_MODE bit 26 = 0 master [2057] */
#define FUN_GPSPI_UPDATE (1u << 23)
#define FUN_GPSPI_USR (1u << 24)
#define FUN_GPSPI_TRANS_DONE (1u << 12)
#define FUN_GPSPI_MAX_BYTES 64u                  /* SPI_LL_CPU_MAX_BIT_LEN 512 (spi_ll.h:43) */
#define FUN_GPSPI_UPDATE_US 1000u                /* clock-domain sync timeout in microseconds */

typedef struct {
    unsigned clock, mosi, miso;
    uint32_t hz;            /* achieved SCK frequency */
    uint32_t timeouts;      /* transfers whose completion poll ran out */
    int ready;
} fun_gpspi;

/* SCK = source / ((pre + 1) * (n + 1)), 50 % duty (spi_ll.h:804-875).
 * Returns the achieved frequency (never above `hz`), or 0 if out of range. */
static inline uint32_t fun_gpspi_set_hz(fun_gpspi *s, uint32_t hz)
{
    if (!s || !hz) return 0;
    const uint32_t src = FUN_GPSPI_SOURCE_HZ;
    if (hz >= src) { FUN_GPSPI_CLOCK = (1u << 31) | FUN_GPSPI_CLOCK_EXTRA; s->hz = src; return src; }
    uint32_t total = (src + hz - 1u) / hz;           /* smallest divider not above hz */
    uint32_t pre = (total + 63u) / 64u;              /* PRE 1..16, N 2..64 */
    if (pre > 16u) return 0;
    uint32_t n = (total + pre - 1u) / pre;
    if (n < 2u) n = 2u;
    FUN_GPSPI_CLOCK = ((pre - 1u) << 18) | ((n - 1u) << 12) | ((n / 2u - 1u) << 6) | (n - 1u) | FUN_GPSPI_CLOCK_EXTRA;
    s->hz = src / (pre * n);
    return s->hz;
}

static inline int fun_gpspi_init(fun_gpspi *s, unsigned clock, unsigned mosi, unsigned miso, uint32_t hz)
{
    if (!s || clock == mosi || clock == miso || mosi == miso ||
        !fun_pin_valid(clock) || !fun_pin_valid(mosi) || !fun_pin_valid(miso)) return -1;
    s->clock = clock; s->mosi = mosi; s->miso = miso; s->timeouts = 0; s->ready = 0;
    /* Bus clocks, reset pulse, then the functional clock (IDF order:
     * esp_hw_support/spi_share_hw_ctrl.c:38-39, spi_master.c:339). */
    FUN_REG(FUN_GPSPI_SYS_CLK) |= FUN_GPSPI_SYS_CLK_BIT;
    FUN_REG(FUN_GPSPI_APB_CLK) |= FUN_GPSPI_APB_CLK_BIT;
    FUN_REG(FUN_GPSPI_RESET) |= FUN_GPSPI_RESET_BIT;
    FUN_REG(FUN_GPSPI_RESET) &= ~FUN_GPSPI_RESET_BIT;
    FUN_REG(FUN_GPSPI_FUNC_CLK) = (FUN_REG(FUN_GPSPI_FUNC_CLK) & ~FUN_GPSPI_FUNC_CLK_MASK) | FUN_GPSPI_FUNC_CLK_XTAL;
    /* spi_ll_master_init (spi_ll.h:240-262): master, user phases cleared
     * (USR_COMMAND defaults to 1), no DMA; then full duplex MOSI+MISO. */
    FUN_GPSPI_SLAVE = 0;
    FUN_GPSPI_USER = (1u << 0) | (1u << 27) | (1u << 28);
    FUN_GPSPI_USER1 = 0; FUN_GPSPI_USER2 = 0;
    FUN_GPSPI_CTRL = 0;
    FUN_GPSPI_MISC = 0x3fu;                          /* all hardware CS off; idle low (mode 0) */
    FUN_GPSPI_DMA_CONF = 0;
    if (!fun_gpspi_set_hz(s, hz)) return -1;
    /* Pins: GPIO function with input enabled, then the matrix routes. */
    if (fun_pin_mode(clock, FUN_OUTPUT) || fun_pin_mode(mosi, FUN_OUTPUT) || fun_pin_mode(miso, FUN_INPUT_PULLUP)) return -1;
    FUN_GPIO_OUTPUT_SELECT(clock) = FUN_GPSPI_SIGNAL_CLOCK | FUN_GPIO_ENABLE_FROM_REG;
    FUN_GPIO_OUTPUT_SELECT(mosi) = FUN_GPSPI_SIGNAL_MOSI | FUN_GPIO_ENABLE_FROM_REG;
    FUN_GPSPI_INPUT_SELECT(FUN_GPSPI_SIGNAL_MISO) = miso | FUN_GPSPI_INPUT_THROUGH_MATRIX;
    s->ready = 1;
    return 0;
}

static inline void fun_gpspi_timeout_reset_(fun_gpspi *s)
{
    FUN_REG(FUN_GPSPI_RESET) |= FUN_GPSPI_RESET_BIT;
    FUN_REG(FUN_GPSPI_RESET) &= ~FUN_GPSPI_RESET_BIT;
    s->ready = 0;
    ++s->timeouts;
}

/* One full-duplex transfer of 1..64 bytes. tx may be 0 (sends 0xFF), rx may
 * be 0 (discards). Returns 0, or -1 when a cycle-based wait times out. */
static inline int fun_gpspi_burst(fun_gpspi *s, const uint8_t *tx, uint8_t *rx, unsigned n)
{
    if (!s || !s->ready || !s->hz || !n || n > FUN_GPSPI_MAX_BYTES) return -1;
    uint32_t mhz = fun_cpu_mhz();
    if (!mhz) return -1;
    uint64_t expected_us = ((uint64_t)n * 8u * 1000000u + s->hz - 1u) / s->hz;
    uint64_t timeout_us = expected_us * 2u + FUN_GPSPI_UPDATE_US;
    uint64_t max_us = (uint64_t)0x7fffffffu / mhz;
    if (timeout_us > max_us) timeout_us = max_us;
    uint32_t update_budget = (FUN_GPSPI_UPDATE_US > max_us ? (uint32_t)max_us : FUN_GPSPI_UPDATE_US) * mhz;
    uint32_t transfer_budget = (uint32_t)timeout_us * mhz;
    FUN_GPSPI_INT_CLR = FUN_GPSPI_TRANS_DONE;
    FUN_GPSPI_MS_DLEN = n * 8u - 1u;
    for (unsigned w = 0; w < (n + 3u) / 4u; ++w) {
        uint32_t v = 0;
        for (unsigned b = 0; b < 4u; ++b) {
            unsigned i = w * 4u + b;
            v |= (uint32_t)(i < n && tx ? tx[i] : 0xffu) << (8u * b);
        }
        FUN_GPSPI_W(w) = v;
    }
    FUN_GPSPI_CMD = FUN_GPSPI_UPDATE;                 /* spi_ll_apply_config, spi_ll.h:327-331 */
    uint32_t start = fun_cycle_count();
    while (FUN_GPSPI_CMD & FUN_GPSPI_UPDATE) {
        if ((uint32_t)(fun_cycle_count() - start) >= update_budget) {
            fun_gpspi_timeout_reset_(s);
            return -1;
        }
    }
    FUN_GPSPI_CMD = FUN_GPSPI_USR;                    /* spi_ll_user_start, spi_ll.h:339-342 */
    start = fun_cycle_count();
    while (!(FUN_GPSPI_INT_RAW & FUN_GPSPI_TRANS_DONE)) {
        if ((uint32_t)(fun_cycle_count() - start) >= transfer_budget) {
            fun_gpspi_timeout_reset_(s);
            return -1;
        }
    }
    if (rx)
        for (unsigned w = 0; w < (n + 3u) / 4u; ++w) {
            uint32_t v = FUN_GPSPI_W(w);
            for (unsigned b = 0; b < 4u && w * 4u + b < n; ++b) rx[w * 4u + b] = (uint8_t)(v >> (8u * b));
        }
    return 0;
}

static inline int fun_gpspi_transfer(fun_gpspi *s, const uint8_t *tx, uint8_t *rx, size_t n)
{
    while (n) {
        unsigned chunk = n > FUN_GPSPI_MAX_BYTES ? FUN_GPSPI_MAX_BYTES : (unsigned)n;
        if (fun_gpspi_burst(s, tx, rx, chunk)) return -1;
        if (tx) tx += chunk;
        if (rx) rx += chunk;
        n -= chunk;
    }
    return 0;
}
#ifdef __cplusplus
}
#endif
#endif

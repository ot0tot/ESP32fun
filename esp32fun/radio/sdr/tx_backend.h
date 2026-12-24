/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Modified for ESP32fun. Register definitions and low-band sequencing
 * reconstructed from PHY, RF test and ROM references. No archive calls.
 * See docs/sdr.md, docs/upstream-files.json and licenses/Apache-2.0.txt. */
#ifndef FUN_SDR_TX_BACKEND_H
#define FUN_SDR_TX_BACKEND_H
#include "iq.h"
#include "../fun_rf_rx.h"
#ifndef FUN_SDR_MODEL
#include "esp32fun.h"
#include "../fun_rf_rx_backend.h"
#ifndef FUN_SDR_READ
#define FUN_SDR_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SDR_WRITE(a,v) (FUN_SDR_READ(a) = (v))
#if FUN_ARCH_XTENSA
#define FUN_SDR_FENCE() __asm__ volatile("memw" ::: "memory")
#else
#define FUN_SDR_FENCE() __asm__ volatile("fence iorw,iorw" ::: "memory")
#endif
#endif
#endif

enum { FUN_SDR_TIMEOUT = -6, FUN_SDR_RESTORE = -7 };
#if defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32S3)
#define FUN_SDR_TX_RATE 80000000u
#define FUN_SDR_TX_REQ 0x60006104u
#define FUN_SDR_TX_TONE 0x60006040u
#define FUN_SDR_TX_DAC 0x60033d64u
#define FUN_SDR_TX_ADC 0x60033d5cu
#ifdef ESP32FUN_ESP32C3
#define FUN_SDR_TX_TARGET FUN_RF_RX_TARGET_ESP32C3
#define FUN_SDR_TX_OWNER 0x600c1020u
#define FUN_SDR_TX_GRANT 10u
#define FUN_SDR_TX_BANK 0x3fcb0000u
#else
#if !defined(FUN_SDR_MODEL) && !FUN_SDR_RESERVED
#error "S3 TX requires the --sdr linker layout to keep code outside bank 2"
#endif
#define FUN_SDR_TX_TARGET FUN_RF_RX_TARGET_ESP32S3
#define FUN_SDR_TX_OWNER 0x600c101cu
#define FUN_SDR_TX_GRANT 4u
#define FUN_SDR_TX_BANK 0x3fcd0000u
#endif
#elif defined(ESP32FUN_ESP32C6)
#define FUN_SDR_TX_TARGET FUN_RF_RX_TARGET_ESP32C6
#define FUN_SDR_TX_RATE 100000u
#define FUN_SDR_TX_REQ 0x600a0904u
#define FUN_SDR_TX_TONE 0x600a0420u
#define FUN_SDR_TX_DC 0x600a0444u
#elif defined(ESP32FUN_ESP32)
#define FUN_SDR_TX_TARGET FUN_RF_RX_TARGET_ESP32
#define FUN_SDR_TX_RATE 10000u
#define FUN_SDR_TX_REQ 0x3ff46094u
#define FUN_SDR_TX_TONE 0x3ff460b8u
#else
#error "No SDR transmitter for this target"
#endif
#define FUN_SDR_TX_MODE (FUN_SDR_TX_REQ + 8u)
#define FUN_SDR_TX_CLOCK (FUN_SDR_TX_REQ + 12u)
#define FUN_SDR_TX_RUN (1u << 31)
#define FUN_SDR_TX_DONE (1u << 18)

/* Private coordinates come exclusively from the table below. */
static inline unsigned fun_sdr_tx_mirror(unsigned u, unsigned p)
{
#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32C6)
    uint16_t code;
#ifdef ESP32FUN_ESP32
    if (esp32_radio_pbus_read(u, p, &code)) return 512;
#else
    if (fun_c6_pbus_read(u, p, &code)) return 512;
#endif
    return code;
#else
    static const uint8_t slot[6][2] = {{1,1},{0,5},{4,3},{8,7},{6,10},{9,9}};
    unsigned n = slot[u][p-1];
    return (FUN_SDR_READ(0x60006118u + (n/3)*4u) >> (9u*(n%3))) & 511u;
#endif
}

static inline int fun_sdr_tx_wait_bus(void)
{
    for (unsigned n = 0; n < 20000; ++n)
        if (!(FUN_SDR_READ(FUN_SDR_TX_CLOCK) & 0x80000000u)) return 0;
    return FUN_SDR_TIMEOUT;
}

static inline int fun_sdr_tx_force(unsigned u, unsigned p, unsigned code)
{
    if (fun_sdr_tx_wait_bus()) return FUN_SDR_TIMEOUT;
    uint32_t cmd = (FUN_SDR_READ(FUN_SDR_TX_REQ) & 0xfffe0001u) |
                   (u << 2) | (p << 15) | (code << 6);
    FUN_SDR_WRITE(FUN_SDR_TX_REQ, cmd | 2u);
    FUN_SDR_FENCE();
    int rc = fun_sdr_tx_wait_bus();
    FUN_SDR_WRITE(FUN_SDR_TX_REQ, cmd);
    FUN_SDR_FENCE();
    if (rc) return rc;
    return fun_sdr_tx_mirror(u, p) == code ? 0 : FUN_RF_RX_IO;
}

#ifdef FUN_SDR_TX_DAC
/* DONE is sampled separately for every pass. Bit 19 inhibits the
 * trigger on S3. Retrigger in software, allowing gaps between buffers. */
static inline int fun_sdr_tx_replay(unsigned count, unsigned rate_hz,
                                    unsigned interval, unsigned mhz)
{
    uint32_t ctrl = count - 1u;
    if (rate_hz == 80000000u) ctrl |= 1u << 15;
    const uint32_t start = fun_cycle_count();
    /* Bound attempts even if the CPU cycle counter stops. */
    for (unsigned pass = 0; pass <= interval * 80u / count + 1u; ++pass) {
        FUN_SDR_WRITE(FUN_SDR_TX_DAC, ctrl);
        FUN_SDR_FENCE();
        if ((FUN_SDR_READ(FUN_SDR_TX_DAC) & (FUN_SDR_TX_RUN | FUN_SDR_TX_DONE | 0xbfffu)) != ctrl)
            return FUN_RF_RX_IO;
        FUN_SDR_WRITE(FUN_SDR_TX_DAC, ctrl | FUN_SDR_TX_RUN);
        unsigned n;
        for (n = 0; n < 2000; ++n) {
            if (FUN_SDR_READ(FUN_SDR_TX_DAC) & FUN_SDR_TX_DONE) break;
            Delay_Us(1);
        }
        FUN_SDR_WRITE(FUN_SDR_TX_DAC, 0);
        FUN_SDR_FENCE();
        if (n == 2000) return FUN_SDR_TIMEOUT;
        if (!interval || fun_cycle_count() - start >= interval * mhz) return 0;
    }
    return FUN_SDR_TIMEOUT;
}
#else
/* C6 updates both digital offsets in one word. Classic ESP32 uses
 * sequential writes to both analog trim pairs. This is an experiment
 * with the TX DC path, not a hardware sample FIFO. */
static inline int fun_sdr_tx_vector(uint32_t word)
{
#ifdef ESP32FUN_ESP32C6
    uint32_t v = (FUN_SDR_READ(FUN_SDR_TX_DC) & ~0xfffffu) | word;
    FUN_SDR_WRITE(FUN_SDR_TX_DC, v);
    FUN_SDR_FENCE();
    return FUN_SDR_READ(FUN_SDR_TX_DC) == v ? 0 : FUN_RF_RX_IO;
#else
    unsigned i = ((word & 1023u) ^ 512u) >> 1;
    unsigned q = ((word >> 10) ^ 512u) >> 1;
    for (unsigned p = 1; p <= 2; ++p) {
        int rc = fun_sdr_tx_force(2, p, i);
        if (!rc) rc = fun_sdr_tx_force(3, p, q);
        if (rc) return rc;
    }
    return 0;
#endif
}

static inline int fun_sdr_tx_paced(const uint32_t *words, unsigned count, unsigned period,
                                   unsigned duration, unsigned mhz)
{
    unsigned total = duration ? duration / period : count;
    uint32_t start = fun_cycle_count();
    for (unsigned n = 0; n < total; ++n) {
        uint32_t end = (n+1u)*period;
        int rc = fun_sdr_tx_vector(words[n % count]);
        if (rc) return rc;
        end *= mhz;
        if (fun_cycle_count() - start >= end) return FUN_SDR_TIMEOUT;
        unsigned budget = period * mhz + 1u;
        while (fun_cycle_count() - start < end)
            if (!--budget) return FUN_SDR_TIMEOUT;
    }
    return 0;
}
#endif

static inline int fun_sdr_tx_run(const fun_rf_rx *rf, const uint32_t *words, unsigned count,
                                 unsigned rate_hz, unsigned repeat_us, unsigned oscillator)
{
    if (!rf || !rf->active || rf->caps.target != FUN_SDR_TX_TARGET || rf->last_error ||
        rf->freq_khz < FUN_RF_RX_MIN_FREQ_KHZ || rf->freq_khz > FUN_RF_RX_MAX_FREQ_KHZ)
        return FUN_RF_RX_STATE;
    if (repeat_us > 500000u) return FUN_RF_RX_INVALID;
    if (oscillator && (words || count || rate_hz || !repeat_us ||
                       !(oscillator & (1u << 18)) || (oscillator & ~0x7ffffu)))
        return FUN_RF_RX_INVALID;
    if (!oscillator && (!words || ((uintptr_t)words & 3u) || !count || count > 16384u ||
                        (uintptr_t)words > UINTPTR_MAX - count * 4u))
        return FUN_RF_RX_INVALID;
#ifdef FUN_SDR_TX_DAC
    if (oscillator || (rate_hz != FUN_SDR_TX_RATE && rate_hz != 40000000u))
        return FUN_RF_RX_INVALID;
    if ((uintptr_t)words < FUN_SDR_TX_BANK + 65536u &&
        (uintptr_t)words + count * 4u > FUN_SDR_TX_BANK) return FUN_RF_RX_INVALID;
#else
    unsigned period = 0;
    if (!oscillator) {
        if (rate_hz < 1000u || rate_hz > FUN_SDR_TX_RATE || 1000000u % rate_hz)
            return FUN_RF_RX_INVALID;
        period = 1000000u / rate_hz;
        if ((!repeat_us && count*period > 500000u) || repeat_us % period)
            return FUN_RF_RX_INVALID;
    }
#endif
    unsigned mhz = fun_cpu_mhz();
    if (!mhz || mhz > 400u) return FUN_RF_RX_STATE;
    enum { REQ, MODE, CLOCK, A, B,
#ifdef FUN_SDR_TX_DAC
           GRANT, DAC,
#elif defined(ESP32FUN_ESP32C6)
           SELECT, LOW, DC,
#endif
           NREG };
    static const uint32_t addr[NREG] = {
        FUN_SDR_TX_REQ, FUN_SDR_TX_MODE, FUN_SDR_TX_CLOCK, FUN_SDR_TX_TONE, FUN_SDR_TX_TONE+4,
#ifdef FUN_SDR_TX_DAC
        FUN_SDR_TX_OWNER, FUN_SDR_TX_DAC,
#elif defined(ESP32FUN_ESP32C6)
        0x600a0414u, 0x600a042cu, FUN_SDR_TX_DC,
#endif
    };
    uint32_t saved[NREG];
    for (unsigned k = 0; k < NREG; ++k) saved[k] = FUN_SDR_READ(addr[k]);
    if ((saved[REQ] & 2u) || (saved[CLOCK] >> 31) || ((saved[A] | saved[B]) & (1u << 18)))
        return FUN_RF_RX_STATE;
#ifdef FUN_SDR_TX_DAC
    if ((saved[GRANT] & 15u) || ((saved[DAC] | FUN_SDR_READ(FUN_SDR_TX_ADC)) & FUN_SDR_TX_RUN))
        return FUN_RF_RX_STATE;
#elif defined(ESP32FUN_ESP32C6)
    if ((FUN_SDR_READ(0x60095004u) & 0x10f00u) || (FUN_SDR_READ(0x600a9004u) >> 31))
        return FUN_RF_RX_STATE;
#else
    if (FUN_SDR_READ(0x60033d90u) >> 31) return FUN_RF_RX_STATE;
#endif
    for (unsigned n = 0; n < count; ++n)
        if (words[n] & ~0xfffffu) return FUN_RF_RX_INVALID;
    static const uint16_t power[][3] = {
#ifdef ESP32FUN_ESP32C6
        {0,1,128},{0,2,0},{4,2,0},
#endif
        {2,1,256},{3,1,256},{2,2,256},{3,2,256},
#ifndef ESP32FUN_ESP32C6
        {0,1,1},
#endif
        {1,1,124},{1,2,4},
#ifdef ESP32FUN_ESP32C6
        {4,1,11},{5,1,448}
#else
#ifndef ESP32FUN_ESP32
        {4,2,0},
#endif
        {4,1,127},{5,1,64}
#endif
    };
    enum { NPOWER = sizeof(power)/sizeof(power[0]) };
    uint16_t before[NPOWER];
    for (unsigned k = 0; k < NPOWER; ++k) {
        before[k] = fun_sdr_tx_mirror(power[k][0], power[k][1]);
        if (before[k] > 511) return FUN_RF_RX_IO;
    }
    if (before[NPOWER-1] || before[NPOWER-2]) return FUN_RF_RX_STATE;
#ifdef FUN_SDR_TX_DAC
    for (unsigned n = 0; n < count; ++n) FUN_SDR_WRITE(FUN_SDR_TX_BANK + n*4u, words[n]);
    FUN_SDR_FENCE();
    for (unsigned n = 0; n < count; ++n)
        if (FUN_SDR_READ(FUN_SDR_TX_BANK + n*4u) != words[n]) return FUN_RF_RX_IO;
#endif
    int rc = FUN_RF_RX_IO, failed = 0;
    unsigned changed = 0;
    uint32_t top;
    FUN_SDR_WRITE(FUN_SDR_TX_MODE, saved[MODE] & ~(1u << 27));
    FUN_SDR_WRITE(FUN_SDR_TX_REQ, saved[REQ] | 1u);
    FUN_SDR_WRITE(FUN_SDR_TX_CLOCK, (saved[CLOCK] & ~0xc000u) | 0x30000u);
#ifdef ESP32FUN_ESP32C6
    FUN_SDR_WRITE(addr[LOW], saved[LOW] & ~15u);
    FUN_SDR_WRITE(addr[SELECT], saved[SELECT] & ~3u);
    FUN_SDR_WRITE(addr[DC], saved[DC] & ~0xfffffu);
#endif
    FUN_SDR_FENCE();
    if ((FUN_SDR_READ(FUN_SDR_TX_MODE) & (1u << 27)) ||
        !(FUN_SDR_READ(FUN_SDR_TX_REQ) & 1u) ||
        (FUN_SDR_READ(FUN_SDR_TX_CLOCK) & 0x3c000u) != 0x30000u) goto stop;
    for (unsigned k = 0; k < NPOWER; ++k) {
        changed = k + 1;
        rc = fun_sdr_tx_force(power[k][0], power[k][1], power[k][2]);
        if (rc) goto stop;
    }
#ifdef ESP32FUN_ESP32C6
    Delay_Us(20);
    rc = fun_sdr_tx_force(5, 1, 448+20);
    if (rc) goto stop;
    Delay_Us(20);
#endif
    /* Clear both tone overrides after keying so they cannot mask IQ. */
    top = saved[A] & 0xf0000000u;
#if defined(ESP32FUN_ESP32)
    top &= ~(1u << 29); /* Classic oscillator uses the ten-bit step directly. */
#endif
    FUN_SDR_WRITE(addr[B], saved[B] & 0xf0000000u);
    FUN_SDR_WRITE(addr[A], top | oscillator);
    FUN_SDR_FENCE();
    rc = FUN_RF_RX_IO;
    if ((FUN_SDR_READ(addr[A]) & 0x7ffffu) != oscillator) goto stop;
#ifdef FUN_SDR_TX_DAC
    FUN_SDR_WRITE(addr[GRANT], saved[GRANT] | FUN_SDR_TX_GRANT);
    FUN_SDR_FENCE();
    if ((FUN_SDR_READ(addr[GRANT]) & 15u) != FUN_SDR_TX_GRANT) goto stop;
    rc = fun_sdr_tx_replay(count, rate_hz, repeat_us, mhz);
#else
    if (oscillator) { Delay_Us(repeat_us); rc = 0; }
    else rc = fun_sdr_tx_paced(words, count, period, repeat_us, mhz);
#endif
stop:
#ifdef FUN_SDR_TX_DAC
    FUN_SDR_WRITE(addr[DAC], 0);
#endif
    FUN_SDR_WRITE(addr[A], saved[A] & 0xf0000000u);
    FUN_SDR_FENCE();
    /* Always try both power stages, including after a partial command. */
    failed |= fun_sdr_tx_force(4, 1, 0);
    failed |= fun_sdr_tx_force(5, 1, 0);
    while (changed) {
        unsigned k = --changed;
        if (k < NPOWER-2) failed |= fun_sdr_tx_force(power[k][0], power[k][1], before[k]);
    }
#ifdef FUN_SDR_TX_DAC
    saved[DAC] &= ~FUN_SDR_TX_DONE;
#endif
    for (unsigned k = NREG; k-- > CLOCK;) FUN_SDR_WRITE(addr[k], saved[k]);
    FUN_SDR_WRITE(addr[REQ], saved[REQ]);
    FUN_SDR_WRITE(addr[MODE], saved[MODE]);
    FUN_SDR_FENCE();
    for (unsigned k = 0; k < NREG; ++k) {
        uint32_t mask = k == CLOCK ? 0x8003c000u : ~0u;
        if ((FUN_SDR_READ(addr[k]) ^ saved[k]) & mask) failed = 1;
    }
    return failed ? FUN_SDR_RESTORE : rc;
}
#endif

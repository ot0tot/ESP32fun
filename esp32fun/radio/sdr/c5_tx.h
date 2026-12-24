/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Modified for ESP32fun. Source implementation of the C5 low-band PBUS,
 * clock and filter sequences. See docs/sdr.md and licenses/Apache-2.0.txt.
 * Vendor call signatures and fields recovered from the pinned Espressif PHY
 * archive in docs/radio-sources.json. No vendor implementation source copied.
 * Bench qualification of RF output remains open; see docs/sdr.md.
 */
#ifndef FUN_SDR_C5_TX_H
#define FUN_SDR_C5_TX_H
#include "iq.h"
#include "../fun_rf_rx.h"
#ifndef FUN_SDR_MODEL
#ifndef ESP32FUN_ESP32C5
#error "C5 DAC playback requires an ESP32-C5"
#endif
#include "esp32fun.h"
#include "../fun_rf_rx_backend.h"
#define FUN_SDR_READ(a) FUN_MODERN_READ32(a)
#define FUN_SDR_WRITE(a,v) FUN_MODERN_WRITE32(a,v)
#define FUN_SDR_FENCE() __asm__ volatile("fence iorw,iorw" ::: "memory")
#endif

#define FUN_SDR_C5_BANK 0x40830000u
#define FUN_SDR_C5_DAC  0x600a900cu
#define FUN_SDR_C5_RUN  (1u << 31)
#define FUN_SDR_C5_DONE (1u << 18)
#define FUN_SDR_C5_HOLD (1u << 19)
#define FUN_SDR_C5_MAX_WORDS 16384u

enum { FUN_SDR_FILTER_KEEP, FUN_SDR_FILTER_DEFAULT, FUN_SDR_FILTER_CUSTOM };
enum { FUN_SDR_TIMEOUT = -6, FUN_SDR_RESTORE = -7 };
typedef struct {
    unsigned rate_msps;   /* 40 or 80 */
    unsigned repeat_us;   /* 0 = one shot, otherwise cyclic for 1..500000 us */
    unsigned filter;
    unsigned coefficient; /* raw 8-bit field for CUSTOM, not a bandwidth */
} fun_sdr_playback;

static inline int fun_sdr_c5_power(unsigned unit, unsigned path, unsigned value)
{
    uint16_t actual;
    if (fun_modern_c5_pbus_force(unit, path, value, 20000u) ||
        fun_modern_c5_pbus_read(unit, path, &actual) || actual != value)
        return FUN_RF_RX_IO;
    return 0;
}

static inline uint32_t fun_sdr_c5_filter(uint32_t saved, const fun_sdr_playback *cfg)
{
    if (cfg->filter == FUN_SDR_FILTER_DEFAULT)
        return (saved | 0x47f0u) & ~0x01f80000u;
    if (cfg->filter == FUN_SDR_FILTER_CUSTOM)
        return (saved & 0xfe00000fu) | 0xa0020u | ((cfg->coefficient << 11) & 0x1f5ffd0u);
    return saved;
}

/* Caller owns the RF frontend and the reserved SRAM bank exclusively.
 * Fill callbacks run before TX and must supply one packed word per index. */
typedef int (*fun_sdr_word_fn)(void *ctx, unsigned index, uint32_t *word);

static inline int fun_sdr_c5_play_from(const fun_rf_rx *rf, const fun_sdr_playback *cfg,
                                       unsigned count, fun_sdr_word_fn source, void *ctx)
{
    if (!rf || !rf->active || rf->caps.target != FUN_RF_RX_TARGET_ESP32C5 ||
        rf->freq_khz < FUN_RF_RX_MIN_FREQ_KHZ || rf->freq_khz > FUN_RF_RX_MAX_FREQ_KHZ ||
        rf->last_error) return FUN_RF_RX_STATE;
    if (!source || !cfg || !count || count > FUN_SDR_C5_MAX_WORDS ||
        (cfg->rate_msps != 40 && cfg->rate_msps != 80) || cfg->repeat_us > 500000u ||
        cfg->filter > FUN_SDR_FILTER_CUSTOM || cfg->coefficient > 255 ||
        (cfg->filter != FUN_SDR_FILTER_CUSTOM && cfg->coefficient)) return FUN_RF_RX_INVALID;
#ifndef FUN_SDR_MODEL
    extern unsigned char __stack_top[];
    if ((uintptr_t)__stack_top > 0x40820000u) return FUN_RF_RX_STATE;
#endif
    /* The DAC bank is granted to hardware only after the last CPU read. */
    enum { OWNER, CTRL, CLK, EN, I, Q, FILTER, SCALE, MODE, A, B, LOW,
           RFCLK, PBUS, WORK, NREG };
    static const uint32_t addr[NREG] = {
        0x60095004, FUN_SDR_C5_DAC, 0x600a9c04, 0x600a0800, 0x600a041c, 0x600a0420,
        0x600a7440, 0x600a0c04, 0x600a040c, 0x600a0410, 0x600a0414, 0x600a0428,
        0x600a0890, 0x600a0884, 0x600a088c
    };
    uint32_t saved[NREG];
    for (unsigned k = 0; k < NREG; ++k) saved[k] = FUN_SDR_READ(addr[k]);
    if ((saved[CTRL] | FUN_SDR_READ(0x600a9004u)) & FUN_SDR_C5_RUN ||
        (saved[OWNER] & 0x10f00u) || (saved[RFCLK] & 0x80030000u) ||
        (saved[PBUS] & 3u)) return FUN_RF_RX_STATE;
    for (unsigned n = 0; n < count; ++n) {
        uint32_t word;
        if (source(ctx, n, &word) || (word >> 20)) return FUN_RF_RX_INVALID;
        uintptr_t dst = FUN_SDR_C5_BANK + 4u * n;
        FUN_SDR_WRITE(dst, word);
        if (FUN_SDR_READ(dst) != word) return FUN_RF_RX_IO;
    }
    FUN_SDR_FENCE();
    /* 2.4 GHz test path. TX baseband gain 1, RF gain code 39. Neutral
     * DC trim replaces the SDK's per-device table. Enable the PA last. */
    static const uint16_t setup[][3] = {
        {7,1,8},{7,2,0},{8,1,0},{8,2,0},{9,1,0},{9,2,0},{10,1,0},{10,2,0},
        {4,1,0},{4,2,0},{0,1,296},{0,2,1},{2,1,256},{3,1,256},{2,2,256},{3,2,256},
        {1,1,388},{1,2,0},{5,1,3},{6,1,487}
    };
    enum { NPOWER = sizeof(setup) / sizeof(setup[0]) };
    uint16_t before[NPOWER];
    for (unsigned k = 0; k < NPOWER; ++k)
        if (fun_modern_c5_pbus_read(setup[k][0], setup[k][1], &before[k]))
            return FUN_RF_RX_IO;
    if (before[NPOWER-1] || before[NPOWER-2]) return FUN_RF_RX_STATE;
    uint32_t ctrl = count - 1u;
    if (cfg->rate_msps == 40) ctrl |= 1u << 17;
    if (cfg->repeat_us) ctrl |= FUN_SDR_C5_HOLD;
    int result = FUN_RF_RX_IO, failed = 0;
    unsigned changed = 0;
    FUN_SDR_WRITE(addr[CTRL], 0);
    FUN_SDR_WRITE(addr[WORK], saved[WORK] & ~0x04000000u);
    FUN_SDR_WRITE(addr[PBUS], saved[PBUS] | 1u);
    FUN_SDR_WRITE(addr[RFCLK], (saved[RFCLK] & ~0xc000u) | 0x30000u);
    FUN_SDR_WRITE(addr[SCALE], saved[SCALE] & ~0x00ffff00u);
    FUN_SDR_WRITE(addr[A], 0);
    FUN_SDR_WRITE(addr[B], 0);
    FUN_SDR_WRITE(addr[MODE], saved[MODE] & ~3u);
    FUN_SDR_WRITE(addr[LOW], saved[LOW] & ~15u);
    FUN_SDR_WRITE(addr[I], saved[I] & ~0x7ffffu);
    FUN_SDR_WRITE(addr[Q], saved[Q] & ~0x7ffffu);
    FUN_SDR_WRITE(addr[FILTER], fun_sdr_c5_filter(saved[FILTER], cfg));
    FUN_SDR_WRITE(addr[OWNER], saved[OWNER] | 0x10200u);
    FUN_SDR_WRITE(addr[CLK], ~0u);
    FUN_SDR_WRITE(addr[EN], saved[EN] | 4u);
    FUN_SDR_FENCE();
    if ((FUN_SDR_READ(addr[OWNER]) & 0x10f00u) != 0x10200u ||
        (FUN_SDR_READ(addr[RFCLK]) & 0x30000u) != 0x30000u ||
        FUN_SDR_READ(addr[FILTER]) != fun_sdr_c5_filter(saved[FILTER], cfg)) goto stop;
    for (unsigned k = 0; k < NPOWER; ++k) {
        changed = k + 1;
        if (fun_sdr_c5_power(setup[k][0], setup[k][1], setup[k][2])) goto stop;
    }
    FUN_SDR_WRITE(addr[CTRL], ctrl);
    FUN_SDR_FENCE();
    FUN_SDR_WRITE(addr[CTRL], ctrl | FUN_SDR_C5_RUN);
    if (cfg->repeat_us) {
        uint32_t mask = FUN_SDR_C5_RUN | FUN_SDR_C5_HOLD | 0x2ffffu;
        if ((FUN_SDR_READ(addr[CTRL]) & mask) != (ctrl | FUN_SDR_C5_RUN)) goto stop;
        Delay_Us(cfg->repeat_us);
        if ((FUN_SDR_READ(addr[CTRL]) & mask) == (ctrl | FUN_SDR_C5_RUN)) result = 0;
    } else {
        result = FUN_SDR_TIMEOUT;
        for (unsigned n = 0; n < 2000; ++n) {
            if (FUN_SDR_READ(addr[CTRL]) & FUN_SDR_C5_DONE) { result = 0; break; }
            Delay_Us(1);
        }
    }
stop:
    FUN_SDR_WRITE(addr[CTRL], 0);
    FUN_SDR_FENCE();
    /* Unkey both stages even after a partial PBUS write. Keep restoring
     * the other registers on failure and report uncertain hardware state. */
    failed |= fun_sdr_c5_power(5, 1, 0);
    failed |= fun_sdr_c5_power(6, 1, 0);
    while (changed) {
        unsigned k = --changed;
        if (setup[k][0] != 5 && setup[k][0] != 6)
            failed |= fun_sdr_c5_power(setup[k][0], setup[k][1], before[k]);
    }
    FUN_SDR_WRITE(addr[RFCLK], saved[RFCLK]);
    FUN_SDR_WRITE(addr[PBUS], saved[PBUS]);
    FUN_SDR_WRITE(addr[WORK], saved[WORK]);
    for (unsigned k = LOW + 1; k-- > CLK;) FUN_SDR_WRITE(addr[k], saved[k]);
    FUN_SDR_WRITE(addr[OWNER], saved[OWNER]);
    FUN_SDR_WRITE(addr[CTRL], saved[CTRL] & ~FUN_SDR_C5_DONE);
    FUN_SDR_FENCE();
    if (failed || (FUN_SDR_READ(addr[CTRL]) & FUN_SDR_C5_RUN) ||
        ((FUN_SDR_READ(addr[RFCLK]) ^ saved[RFCLK]) & 0x3c000u) ||
        FUN_SDR_READ(addr[OWNER]) != saved[OWNER]) return FUN_SDR_RESTORE;
    return result;
}

static inline int fun_sdr_c5_array_word(void *ctx, unsigned index, uint32_t *word)
{
    *word = ((const uint32_t *)ctx)[index];
    return 0;
}

static inline int fun_sdr_c5_play(const fun_rf_rx *rf, const fun_sdr_playback *cfg,
                                  const uint32_t *words, unsigned count)
{
    if (!words) return FUN_RF_RX_INVALID;
    return fun_sdr_c5_play_from(rf, cfg, count, fun_sdr_c5_array_word, (void *)words);
}
#endif

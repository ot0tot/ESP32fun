/* SPDX-License-Identifier: Apache-2.0 */
/* Original Espressif PHY / ESP-IDF notice:
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 *
 * These binary libraries are provided under the same license as the parent
 * esp-idf project - the Apache License 2.0 as provided in the file LICENSE.
 *
 * Adaptation: clean receive-only ESP32-C6 2.4 GHz RF frontend, clock, analog
 * I2C, RC filter calibration, kHz RFPLL SDM + VCO capacitor calibration,
 * PBUS force/work mode, RX IQ/DC estimator, 80-entry Wi-Fi RX gain RAM
 * (0..79), and baseband RX control backend.
 * Zero vendor radio archives linked, zero ROM PHY calls, zero TX/PA enable.
 * Source references in docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_C6_RF_RX_H
#define FUN_MODERN_C6_RF_RX_H

#include <stdint.h>
#include "analog.h"
#include "c5_tee_master.h"
#include "c5_rx_dc_search.h"

#ifndef FUN_MODERN_DELAY_US
#define FUN_MODERN_DELAY_US(us) Delay_Us(us)
#endif

static inline void fun_c6_reg_update(uint32_t addr, uint32_t clear, uint32_t set)
{
    uint32_t old = FUN_MODERN_READ32(addr);
    FUN_MODERN_WRITE32(addr, (old & ~clear) | set);
}

/* ---- C6 BBPLL 480 MHz / 160 MHz CPU + Modem Clocks --------------------- */

typedef struct {
    uint32_t saved_cpu_mhz;
    uint32_t saved_sysclk;
    uint32_t saved_cpufreq;
    uint32_t saved_mspi;
    uint32_t saved_icg_modem;
    uint32_t saved_syscon_pwr;
    uint32_t saved_syscon_clk1;
    uint32_t saved_syscon_bb;
    uint32_t saved_lpcon_wifi;
    uint32_t saved_lpcon_i2c;
    uint32_t saved_lpcon_clk;
    uint32_t saved_lpcon_pwr;
    uint32_t saved_pmu_xpd;
    uint32_t saved_ana_conf0;
    uint8_t clocks_saved;
    uint8_t bbpll_started;
} fun_c6_clock_state;

typedef struct {
    fun_modern_phy_bus bus;
    fun_c6_clock_state clk;
    fun_c5_tee_state tee;
    uint32_t saved_hp_apm_ctrl;
    uint32_t saved_lp_apm0_ctrl;
    uint32_t saved_lp_apm_ctrl;
    uint8_t apm_saved;
    uint32_t last_sdm_word;
    uint16_t last_auto_cap;
    uint16_t last_sel_cap;
    uint8_t last_valid_caps;
    uint8_t rc_raw;
    uint8_t saved_chgp;
    uint16_t dc_codes[4];
    int32_t dc_after[2];
    int32_t dc_before[2];
    int last_dc_err;
    uint8_t dc_valid;
    unsigned gain_entries;
    uint32_t last_agc_reg;
    uint32_t last_agc_ctrl;
    uint32_t last_bb_ref;
    uint8_t mac_owned;
    uint8_t init_stage;
    uint8_t active;
    int last_hw_error;
    int restore_error;
} fun_c6_rf_rx_ctx;

static inline int fun_c6_bbpll_i2c_wait(uint32_t ctrl, unsigned budget)
{
    while (budget--) {
        if (!(FUN_MODERN_READ32(ctrl) & (1u << 25))) return 0;
    }
    return FUN_MODERN_TIMEOUT;
}

static inline int fun_c6_bbpll_i2c_write(uint8_t reg, uint8_t msb, uint8_t lsb,
                                         uint8_t data, unsigned budget)
{
    fun_c6_reg_update(0x600af018u, 0u, 1u << 2);
    fun_c6_reg_update(0x600af010u, 0u, 1u);
    uint32_t sel = (FUN_MODERN_READ32(0x600af820u) & (1u << 9)) ? 0u : 1u;
    FUN_MODERN_WRITE32(0x600af81cu, ~(1u << 7) & 0x00ffffffu);
    uint32_t ctrl = 0x600af800u + sel * 4u;
    int r = fun_c6_bbpll_i2c_wait(ctrl, budget);
    if (r) return r;
    uint32_t value = data;
    if (msb != 7u || lsb != 0u) {
        FUN_MODERN_WRITE32(ctrl, 0x66u | ((uint32_t)reg << 8));
        r = fun_c6_bbpll_i2c_wait(ctrl, budget);
        if (r) return r;
        uint32_t old = (FUN_MODERN_READ32(ctrl) >> 16) & 255u;
        uint32_t field = ((1u << (msb - lsb + 1u)) - 1u) << lsb;
        value = (old & ~field) | (((uint32_t)data << lsb) & field);
    }
    FUN_MODERN_WRITE32(ctrl, 0x66u | ((uint32_t)reg << 8) | (1u << 24) | ((value & 255u) << 16));
    return fun_c6_bbpll_i2c_wait(ctrl, budget);
}

static inline int fun_c6_clocks_start(fun_c6_clock_state *st, uint32_t cur_mhz,
                                      void (*set_mhz)(uint32_t))
{
    if (FUN_MODERN_READ32(0x600b0000u) & (1u << 27)) return -10;
    st->saved_cpu_mhz = cur_mhz;
    st->saved_sysclk = FUN_MODERN_READ32(0x60096110u);
    st->saved_cpufreq = FUN_MODERN_READ32(0x60096118u);
    st->saved_mspi = FUN_MODERN_READ32(0x6009601cu);
    st->saved_icg_modem = FUN_MODERN_READ32(0x600b000cu);
    st->saved_syscon_pwr = FUN_MODERN_READ32(0x600a980cu);
    st->saved_syscon_clk1 = FUN_MODERN_READ32(0x600a9814u);
    st->saved_syscon_bb = FUN_MODERN_READ32(0x600a981cu);
    st->saved_lpcon_wifi = FUN_MODERN_READ32(0x600af00cu);
    st->saved_lpcon_i2c = FUN_MODERN_READ32(0x600af010u);
    st->saved_lpcon_clk = FUN_MODERN_READ32(0x600af018u);
    st->saved_lpcon_pwr = FUN_MODERN_READ32(0x600af020u);
    st->saved_pmu_xpd = FUN_MODERN_READ32(0x600b0154u);
    /* 0x600b00cc (PMU_IMM_HP_CK_POWER_REG) is write-one immediate; reads return 0. */
    st->saved_ana_conf0 = FUN_MODERN_READ32(0x600af818u);
    st->clocks_saved = 1u;

    /* PMU active-state ICG preinit + modem clock domains. */
    fun_c6_reg_update(0x600b000cu, 3u << 30, 2u << 30);
    fun_c6_reg_update(0x600a980cu, 0u, (6u << 12) | (6u << 20) | (4u << 24) | (6u << 28));
    fun_c6_reg_update(0x600af020u, 0u, (6u << 16) | (6u << 20) | (6u << 24) | (6u << 28));
    fun_c6_reg_update(0x600b00dcu, 0u, 1u << 31);
    fun_c6_reg_update(0x600b00d0u, 0u, 1u << 28);

    /* Bring up 480 MHz BBPLL and 160 MHz CPU if currently on XTAL. */
    if (((st->saved_sysclk >> 16) & 3u) != 1u) {
        const unsigned polls = 200000u;
        fun_c6_reg_update(0x6009601cu, 255u << 8, 5u << 8);
        FUN_MODERN_WRITE32(0x600b00ccu, (1u << 28) | (1u << 29) | (1u << 30));
        FUN_MODERN_WRITE32(0x600b00ccu, 1u << 25);
        fun_c6_reg_update(0x600af818u, 1u << 2, 1u << 3);
        int r = fun_c6_bbpll_i2c_write(2u, 7u, 0u, (uint8_t)((5u << 4) | 0u), polls);
        if (!r) r = fun_c6_bbpll_i2c_write(3u, 7u, 0u, 8u, polls);
        if (!r) r = fun_c6_bbpll_i2c_write(5u, 2u, 0u, 0u, polls);
        if (!r) r = fun_c6_bbpll_i2c_write(5u, 6u, 4u, 0u, polls);
        if (!r) r = fun_c6_bbpll_i2c_write(6u, 7u, 0u, (uint8_t)((1u << 6) | (3u << 4) | 3u), polls);
        if (!r) r = fun_c6_bbpll_i2c_write(9u, 1u, 0u, 2u, polls);
        if (r) return r;
        unsigned budget = polls;
        while (!(FUN_MODERN_READ32(0x600af818u) & (1u << 24))) {
            if (!budget--) return FUN_MODERN_TIMEOUT;
        }
        FUN_MODERN_DELAY_US(10);
        fun_c6_reg_update(0x600af818u, 1u << 3, 1u << 2);
        fun_c6_reg_update(0x60096118u, (255u << 8) | (1u << 16), 0u);
        fun_c6_reg_update(0x60096110u, 3u << 16, 1u << 16);
        if (set_mhz) set_mhz(160u);
        st->bbpll_started = 1u;
    }

    /* Enable Wi-Fi & COEX LP clocks (RC_SLOW), PHY/I2C/FE/FE_ANAMODE/BB/480M/MAC/COEX clocks, reset BB/FE/MAC. */
    fun_c6_reg_update(0x600af008u, 0xffffu, 1u);
    fun_c6_reg_update(0x600af00cu, 0xffffu, 1u);
    fun_c6_reg_update(0x600af018u, 0u, (1u << 0) | (1u << 1) | (1u << 2));
    fun_c6_reg_update(0x600af010u, 0u, 1u);
    fun_c6_reg_update(0x600a9814u, 0x00f9ffffu, 0x0001e7ffu);
    fun_c6_reg_update(0x600a9810u, 0u, (1u << 8) | (1u << 10) | (1u << 14));
    FUN_MODERN_DELAY_US(2);
    fun_c6_reg_update(0x600a9810u, (1u << 8) | (1u << 10) | (1u << 14), 0u);
    FUN_MODERN_DELAY_US(2);
    /* Reset COEX arbiter registers to Wi-Fi-grant defaults (coex_hw_clear_reg). */
    for (uint32_t a = 0x600af400u; a < 0x600af4dcu; a += 4u) {
        uint32_t v = 0u;
        if (a == 0x600af49cu) v = 0x40000000u;
        else if (a == 0x600af4a0u || a == 0x600af4c0u) v = 1u;
        else if (a == 0x600af4c4u) v = 2u;
        else if (a == 0x600af4c8u) v = 3u;
        FUN_MODERN_WRITE32(a, v);
    }
    return 0;
}

static inline void fun_c6_clocks_restore(fun_c6_clock_state *st, void (*set_mhz)(uint32_t))
{
    if (!st->clocks_saved) return;
    /* Switch CPU back to its original clock BEFORE restoring PMU/BBPLL state. */
    uint8_t bbpll_was_started = st->bbpll_started;
    if (st->bbpll_started) {
        FUN_MODERN_WRITE32(0x60096110u, st->saved_sysclk);
        FUN_MODERN_WRITE32(0x60096118u, st->saved_cpufreq);
        FUN_MODERN_WRITE32(0x6009601cu, st->saved_mspi);
        if (set_mhz) set_mhz(st->saved_cpu_mhz);
        st->bbpll_started = 0u;
    }
    FUN_MODERN_WRITE32(0x600a981cu, st->saved_syscon_bb);
    FUN_MODERN_WRITE32(0x600af818u, st->saved_ana_conf0);
    FUN_MODERN_WRITE32(0x600b0154u, st->saved_pmu_xpd);
    if (bbpll_was_started)
        FUN_MODERN_WRITE32(0x600b00ccu, (1u << 0) | (1u << 3) | (1u << 4) | (1u << 5));
    FUN_MODERN_WRITE32(0x600a9814u, st->saved_syscon_clk1);
    FUN_MODERN_WRITE32(0x600af018u, st->saved_lpcon_clk);
    FUN_MODERN_WRITE32(0x600af010u, st->saved_lpcon_i2c);
    FUN_MODERN_WRITE32(0x600af00cu, st->saved_lpcon_wifi);
    FUN_MODERN_WRITE32(0x600a980cu, st->saved_syscon_pwr);
    FUN_MODERN_WRITE32(0x600af020u, st->saved_lpcon_pwr);
    FUN_MODERN_WRITE32(0x600b000cu, st->saved_icg_modem);
    fun_c6_reg_update(0x600b00dcu, 0u, 1u << 31);
    fun_c6_reg_update(0x600b00d0u, 0u, 1u << 28);
    st->clocks_saved = 0u;
}

/* ---- C6 PBUS force/read + FE/BB helpers (zero ROM calls) --------------- */

static inline int fun_c6_pbus_force(unsigned unit, unsigned path, unsigned code, unsigned budget)
{
    if (unit > 5u || path < 1u || path > 2u || code > 511u) return FUN_MODERN_INVALID;
    uint32_t cmd = ((unit << 2) | (path << 15) | (code << 6)) & 0x0001fffcu;
    fun_c6_reg_update(0x600a0904u, 0x0001fffeu, cmd | 2u);
    while (budget--) {
        if (!(FUN_MODERN_READ32(0x600a0910u) & 0x80000000u)) {
            fun_c6_reg_update(0x600a0904u, 2u, 0u);
            return 0;
        }
    }
    fun_c6_reg_update(0x600a0904u, 2u, 0u);
    return FUN_MODERN_TIMEOUT;
}

/* C6 RAM PBUS mirror map (phy_pbus.o ram_pbus_rd_addr / ram_pbus_rd_shift). */
static inline int fun_c6_pbus_read(unsigned unit, unsigned path, uint16_t *out)
{
    if (!out || unit > 5u || path < 1u || path > 2u) return FUN_MODERN_INVALID;
    uint32_t addr;
    unsigned shift;
    switch (unit) {
    case 0u: addr = 0x600a0920u; shift = (path == 1u) ? 18u : 9u; break;
    case 1u: addr = 0x600a0914u; shift = (path == 1u) ? 9u : 0u; break;
    case 2u: addr = (path == 1u) ? 0x600a0918u : 0x600a091cu; shift = (path == 1u) ? 0u : 18u; break;
    case 3u: addr = 0x600a091cu; shift = (path == 1u) ? 9u : 0u; break;
    case 4u: addr = (path == 1u) ? 0x600a0920u : 0x600a0924u; shift = (path == 1u) ? 0u : 18u; break;
    default: addr = 0x600a0924u; shift = 9u; break;
    }
    *out = (uint16_t)((FUN_MODERN_READ32(addr) >> shift) & 0x1ffu);
    return 0;
}

static inline void fun_c6_pbus_force_mode(int debug_mode)
{
    if (debug_mode) {
        fun_c6_reg_update(0x600a090cu, 0x08000000u, 0u);
        fun_c6_reg_update(0x600a0904u, 0u, 1u);
    } else {
        fun_c6_reg_update(0x600a0904u, 1u, 0u);
        fun_c6_reg_update(0x600a090cu, 0u, 0x08000000u);
        if (FUN_MODERN_READ32(0x600a981cu) & 2u) {
            FUN_MODERN_DELAY_US(1);
            fun_c6_reg_update(0x600a702cu, 0xff000000u, 0x32000000u);
            fun_c6_reg_update(0x600a702cu, 0u, 0x00800000u);
            FUN_MODERN_DELAY_US(2);
            fun_c6_reg_update(0x600a702cu, 0x00800000u, 0u);
        }
    }
}

static inline void fun_c6_force_txrx_off(int off)
{
    if (off) {
        fun_c6_reg_update(0x600a0910u, 0x0f00u, 0x0800u);
        FUN_MODERN_DELAY_US(1);
        fun_c6_reg_update(0x600a0910u, 0x0f00u, 0x0a00u);
        FUN_MODERN_DELAY_US(1);
    } else {
        fun_c6_reg_update(0x600a0910u, 0x0f00u, 0x0200u);
        FUN_MODERN_DELAY_US(1);
        fun_c6_reg_update(0x600a0910u, 0x0f00u, 0x0000u);
        FUN_MODERN_DELAY_US(1);
    }
}

static inline void fun_c6_set_rxclk_en(int en)
{
    fun_c6_reg_update(0x600a0910u, 0xc000u, en ? 0xc000u : 0u);
}

static inline int fun_c6_pbus_clear_all(unsigned budget)
{
    int r = 0;
    fun_c6_pbus_force_mode(1);
    if (!r) r = fun_c6_pbus_force(4u, 1u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(4u, 2u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(5u, 1u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(5u, 2u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(0u, 1u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(0u, 2u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(1u, 1u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(1u, 2u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(2u, 1u, 256u, budget);
    if (!r) r = fun_c6_pbus_force(3u, 1u, 256u, budget);
    if (!r) r = fun_c6_pbus_force(2u, 2u, 256u, budget);
    if (!r) r = fun_c6_pbus_force(3u, 2u, 256u, budget);
    fun_c6_pbus_force_mode(0);
    return r;
}

/* RX-only PBUS state-machine memory (phy_pbus.o set_pbus_mem / write_pbus_mem). */
static inline void fun_c6_write_pbus_mem(void)
{
    static const uint32_t b0[8] = {
        0x00097fffu, 0x004401ffu, 0x001713ffu, 0x004803ffu,
        0x005401ffu, 0x000487ffu, 0x00f50000u, 0x00f60000u
    };
    static const uint32_t b1[5] = {
        0x000401ffu, 0x000801ffu, 0x001401ffu, 0x001801ffu, 0x004801ffu
    };
    static const uint32_t b2[8] = {
        0x000501ffu, 0x0014f9ffu, 0x004801ffu, 0x004417ffu,
        0x00f00000u, 0x00f10000u, 0x00f20000u, 0x00f40000u
    };
    static const uint32_t b3[5] = {
        0x000401ffu, 0x004801ffu, 0x001401ffu, 0x001801ffu, 0x004401ffu
    };
    static const uint32_t b4[3] = { 0x0014f9ffu, 0x005781ffu, 0x00f30000u };
    static const uint32_t b5[1] = { 0x005401ffu };
    static const uint32_t b6[8] = {
        0x00097fffu, 0x004401ffu, 0x001717ffu, 0x004803ffu,
        0x005401ffu, 0x000487ffu, 0x00f50000u, 0x00f60000u
    };
    static const uint32_t b8[8] = {
        0x000501ffu, 0x0014fdffu, 0x004811ffu, 0x004417ffu,
        0x00f00000u, 0x00f10000u, 0x00f20000u, 0x00f40000u
    };
    static const uint32_t b10[3] = { 0x0014fdffu, 0x005781ffu, 0x00f30000u };
    const struct { uint32_t reg; unsigned shift; const uint32_t *words; unsigned count; } seq[12] = {
        { 0x600a08e0u, 0u,  b0,  8u }, { 0x600a08e0u, 16u, b1,  5u },
        { 0x600a08e4u, 0u,  b2,  8u }, { 0x600a08e4u, 16u, b3,  5u },
        { 0x600a08e8u, 0u,  b4,  3u }, { 0x600a08e8u, 16u, b5,  1u },
        { 0x600a08ecu, 0u,  b6,  8u }, { 0x600a08ecu, 16u, b1,  5u },
        { 0x600a08f0u, 0u,  b8,  8u }, { 0x600a08f0u, 16u, b3,  5u },
        { 0x600a08f4u, 0u,  b10, 3u }, { 0x600a08f4u, 16u, b5,  1u },
    };
    unsigned slot = 0u;
    for (unsigned s = 0; s < 12u; ++s) {
        unsigned end_slot = slot + seq[s].count - 1u;
        uint32_t span = (slot & 0xffu) | ((end_slot & 0xffu) << 8);
        fun_c6_reg_update(seq[s].reg, 0xffffu << seq[s].shift, span << seq[s].shift);
        for (unsigned k = 0; k < seq[s].count; ++k) {
            FUN_MODERN_WRITE32(0x600a08ccu, seq[s].words[k]);
            fun_c6_reg_update(0x600a08c8u, 0x001ff800u, ((slot + 512u) << 11) & 0x001ff800u);
            ++slot;
        }
    }
}

/* ---- C6 IQ/DC Estimator (0x600a0470..a0) ------------------------------- */

static inline int fun_c6_rx_estimate_ex(unsigned samples, unsigned budget,
                                        int32_t mean_iq[2], uint32_t *raw_power_out)
{
    if (!samples || samples > 32768u || !budget || !mean_iq) return FUN_MODERN_INVALID;
    uint32_t old_sel = FUN_MODERN_READ32(0x600a0470u);
    uint32_t old_ctl = FUN_MODERN_READ32(0x600a0474u);
    if (old_ctl & 3u) return -3;
    FUN_MODERN_WRITE32(0x600a0470u, (old_sel & ~0x0c000000u) | 0x04000000u);
    uint32_t ctl = (old_ctl & ~0x0019fffcu) | 0x00100000u | ((samples - 1u) << 2);
    FUN_MODERN_WRITE32(0x600a0474u, ctl | 1u);
    FUN_MODERN_DELAY_US(1);
    FUN_MODERN_WRITE32(0x600a0474u, ctl | 3u);
    int r = FUN_MODERN_TIMEOUT;
    while (budget--) {
        if (FUN_MODERN_READ32(0x600a04a0u) & 0x10000u) { r = 0; break; }
        FUN_MODERN_DELAY_US(1);
    }
    if (!r) {
        int32_t raw_i = (int32_t)FUN_MODERN_READ32(0x600a0488u);
        int32_t raw_q = (int32_t)FUN_MODERN_READ32(0x600a048cu);
        if (raw_power_out) *raw_power_out = FUN_MODERN_READ32(0x600a0490u);
        mean_iq[0] = (raw_i >> 6) / (int32_t)samples;
        mean_iq[1] = (raw_q >> 6) / (int32_t)samples;
    }
    FUN_MODERN_WRITE32(0x600a0474u, ctl | 1u);
    FUN_MODERN_DELAY_US(1);
    FUN_MODERN_WRITE32(0x600a0474u, old_ctl);
    FUN_MODERN_WRITE32(0x600a0470u, old_sel);
    return r;
}

static inline int fun_c6_rx_estimate(unsigned samples, unsigned budget,
                                     int32_t mean_iq[2])
{
    return fun_c6_rx_estimate_ex(samples, budget, mean_iq, 0);
}

static inline int fun_c6_dc_set_cb(void *vctx, unsigned index, unsigned code)
{
    (void)vctx;
    if (index > 3u || code > 511u) return -2;
    unsigned unit = 2u + (index & 1u), path = 1u + (index >> 1);
    uint16_t actual = 0u;
    int r = fun_c6_pbus_force(unit, path, code, 20000u);
    if (r) return r;
    r = fun_c6_pbus_read(unit, path, &actual);
    if (r) return r;
    if (actual != code) return -4;
    FUN_MODERN_DELAY_US(200);
    return 0;
}

static inline int fun_c6_dc_measure_cb(void *vctx, int32_t mean[2])
{
    (void)vctx;
    int64_t sum[2] = {0, 0};
    for (unsigned n = 0; n < 8u; ++n) {
        int32_t iq[2] = {0, 0};
        int r = fun_c6_rx_estimate(4096u, 20000u, iq);
        if (r) return r;
        sum[0] += iq[0];
        sum[1] += iq[1];
    }
    mean[0] = (int32_t)(sum[0] / 8);
    mean[1] = (int32_t)(sum[1] / 8);
    return 0;
}

/* ---- C6 80-entry Wi-Fi RX Gain RAM (0..79) ----------------------------- */

static inline void fun_c6_write_rx_gain_table(const uint16_t dc_codes[4])
{
    static const uint8_t rf_tab[8]  = { 0x40u, 0x41u, 0x43u, 0x6bu, 0x77u, 0x79u, 0x7bu, 0x7fu };
    static const uint8_t bbc_tab[7] = { 0x00u, 0x20u, 0x30u, 0x38u, 0x3cu, 0x3eu, 0x3fu };
    static const uint8_t steps[8]   = { 11u, 10u, 6u, 6u, 6u, 6u, 8u, 27u };
    static const uint8_t starts[8]  = { 3u, 8u, 8u, 8u, 8u, 8u, 8u, 8u };
    const uint32_t pbus_0_2 = 0xbfu;
    const uint32_t coarse_i = dc_codes[0] & 0x1ffu;
    const uint32_t coarse_q = dc_codes[1] & 0x1ffu;
    const uint32_t fine_i   = dc_codes[2] & 0x1ffu;
    const uint32_t fine_q   = dc_codes[3] & 0x1ffu;
    unsigned idx = 0u;
    for (unsigned rfi = 0; rfi < 8u && idx < 80u; ++rfi) {
        uint32_t rf_code = rf_tab[rfi];
        for (unsigned k = 0; k < steps[rfi] && idx < 80u; ++k) {
            unsigned bb = starts[rfi] + k;
            unsigned bbc_i = bb / 6u;
            if (bbc_i > 6u) bbc_i = 6u;
            uint32_t bb_coarse = bbc_tab[bbc_i];
            uint32_t bb_fine = bb % 6u;
            uint32_t w0 = (fine_q << 13) | (coarse_q << 22) | ((fine_i & 1u) << 31);
            uint32_t w1 = (fine_i >> 1) | (coarse_i << 8) | ((bb_fine & 7u) << 17) |
                          ((bb_coarse & 0x7fu) << 20) | ((pbus_0_2 & 7u) << 29);
            /* 72-bit C6 gain-RAM layout: matches C5 convention where bit 6 of
             * rf_code is hardware-implied (64u | rf[5:0]) so w2[7:2] holds
             * rf_code[5:0] and w1[31:29]/w2[1:0] hold pbus_0_2[2:0]/[7:6]. */
            uint32_t w2 = (pbus_0_2 >> 6) | ((rf_code & 0x3fu) << 2);
            FUN_MODERN_WRITE32(0x600a08ccu, w0);
            FUN_MODERN_WRITE32(0x600a08d0u, w1);
            FUN_MODERN_WRITE32(0x600a08d4u, w2);
            fun_c6_reg_update(0x600a08c8u, 0x000fffffu, 0x00080000u | (idx << 11));
            ++idx;
        }
    }
}

/* ---- C6 RFPLL SDM + 9-bit VCO Cap Centering (kHz resolution) ----------- */

static inline int fun_c6_rfpll_set_cap(fun_modern_phy_bus *bus, int cap, unsigned budget)
{
    if (cap < 0) cap = 0;
    if (cap > 511) cap = 511;
    int r = fun_modern_phy_write(bus, 0x62u, 1u, (uint8_t)(cap & 0xff), budget);
    if (r) return r;
    return fun_modern_phy_write_field(bus, 0x62u, 2u, 4u, 4u, (unsigned)((cap >> 8) & 1), budget);
}

static inline int fun_c6_rfpll_get_cap(fun_modern_phy_bus *bus, uint16_t *out, unsigned budget)
{
    uint8_t lo = 0u, hi = 0u;
    int r = fun_modern_phy_read(bus, 0x62u, 5u, &lo, budget);
    if (r) return r;
    r = fun_modern_phy_read(bus, 0x62u, 7u, &hi, budget);
    if (r) return r;
    *out = (uint16_t)(lo | (((unsigned)(hi >> 2) & 1u) << 8));
    return 0;
}

static inline int fun_c6_rfpll_tune_khz(fun_c6_rf_rx_ctx *ctx, uint32_t freq_khz, unsigned budget)
{
    uint32_t word = 0u;
    int r = fun_rf_rx_sdm_c6(freq_khz, 40u, &word);
    if (r) return r;
    ctx->last_sdm_word = word;

    /* 1. Enable BBPLL cal clock (phy_bbpll_cal(1)) and release SW cap override. */
    fun_c6_reg_update(0x600af818u, 0x0cu, 0x08u);
    r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 11u, 6u, 6u, 0u, budget);
    if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }

    /* 2. Program 27-bit SDM into block 0x63 regs 3..6 and verify readback. */
    uint8_t sdm_bytes[4] = {
        (uint8_t)((word >> 19) & 0xffu),
        (uint8_t)((word >> 11) & 0xffu),
        (uint8_t)((word >> 3) & 0xffu),
        (uint8_t)(word & 7u)
    };
    r = fun_modern_phy_write_field(&ctx->bus, 0x63u, 0u, 3u, 3u, 0u, budget);
    for (unsigned i = 0; i < 4u && !r; ++i)
        r = fun_modern_phy_write(&ctx->bus, 0x63u, 3u + i, sdm_bytes[i], budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x63u, 0u, 3u, 3u, 1u, budget);
    for (unsigned i = 0; i < 4u && !r; ++i) {
        uint8_t actual = 0u;
        r = fun_modern_phy_read(&ctx->bus, 0x63u, 3u + i, &actual, budget);
        if (!r && actual != sdm_bytes[i]) r = -4;
    }
    if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }

    /* 3. Restart RFPLL calibration (0x62:0 bits 6,5) and wait for lock end (0x62:7[1]). */
    r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 0u, 6u, 6u, 0u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 0u, 5u, 5u, 0u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 0u, 5u, 5u, 1u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 0u, 6u, 6u, 1u, budget);
    if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }

    unsigned done = 0u;
    for (unsigned n = 0; n < 100u; ++n) {
        FUN_MODERN_DELAY_US(20);
        uint8_t reg7 = 0u;
        r = fun_modern_phy_read(&ctx->bus, 0x62u, 7u, &reg7, budget);
        if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }
        if ((reg7 >> 1) & 1u) { done = 1u; break; }
    }
    if (!done) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return FUN_MODERN_TIMEOUT; }

    /* 4. Center VCO capacitor window (rfpll_cap_init_cal). */
    uint16_t auto_cap = 0u;
    r = fun_c6_rfpll_get_cap(&ctx->bus, &auto_cap, budget);
    if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }
    r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 11u, 6u, 6u, 1u, budget);
    if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }

    unsigned sum = 0u, count = 0u;
    for (unsigned dir = 0u; dir < 2u; ++dir) {
        for (unsigned step = 0u; step < 10u; ++step) {
            int cap = dir == 0u ? ((int)auto_cap - (int)step) : ((int)auto_cap + 1 + (int)step);
            if (cap < 0) cap = 0;
            r = fun_c6_rfpll_set_cap(&ctx->bus, cap, budget);
            if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }
            FUN_MODERN_DELAY_US(5);
            uint8_t reg12 = 0u;
            r = fun_modern_phy_read(&ctx->bus, 0x62u, 12u, &reg12, budget);
            if (r) { fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); return r; }
            if (((reg12 >> 2) & 3u) == 0u) {
                sum += (unsigned)cap;
                ++count;
            } else if (count > 0u) {
                break;
            }
        }
    }
    if (!count) {
        (void)fun_c6_rfpll_set_cap(&ctx->bus, (int)auto_cap, budget);
        fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); /* phy_bbpll_cal(0) */
        ctx->last_auto_cap = auto_cap;
        ctx->last_valid_caps = 0u;
        return -4;
    }
    uint16_t sel_cap = (uint16_t)(sum / count);
    r = fun_c6_rfpll_set_cap(&ctx->bus, (int)sel_cap, budget);
    fun_c6_reg_update(0x600af818u, 0x0cu, 0x04u); /* phy_bbpll_cal(0) */
    if (r) return r;
    FUN_MODERN_DELAY_US(5);
    ctx->last_auto_cap = auto_cap;
    ctx->last_sel_cap = sel_cap;
    ctx->last_valid_caps = (uint8_t)count;

    /* 5. Update baseband frequency reciprocal (nrx_freq_set). */
    uint32_t coeff = (uint32_t)(((80ull << 23) * 1000ull) / (uint64_t)freq_khz);
    fun_c6_reg_update(0x600a7848u, 0x1fffffffu, 0x17000000u | (coeff & 0x00ffffffu));
    ctx->last_bb_ref = FUN_MODERN_READ32(0x600a7848u);
    if ((ctx->last_bb_ref & 0x1fffffffu) != (0x17000000u | (coeff & 0x00ffffffu))) return -4;
    return 0;
}

/* ---- C6 Receive-Only Bring-Up & Clean Rollback ------------------------- */

static inline int fun_c6_rf_rx_init_hw(fun_c6_rf_rx_ctx *ctx, uint32_t cur_mhz,
                                       void (*set_mhz)(uint32_t))
{
    const unsigned budget = 20000u;
    int r;

    ctx->init_stage = 1u;
    fun_modern_phy_bus_init(&ctx->bus, FUN_MODERN_C6);
    r = fun_c6_clocks_start(&ctx->clk, cur_mhz, set_mhz);
    if (r) return r;

    /* Hold baseband/TXRX off, reset frequency engine, disable HW freq override. */
    ctx->init_stage = 2u;
    fun_c6_reg_update(0x600a981cu, 2u, 0u);
    fun_c6_force_txrx_off(1);
    fun_c6_reg_update(0x600a00c0u, 0x40000000u, 0u);
    fun_c6_reg_update(0x600a00c0u, 0u, 0x40000000u);
    fun_c6_reg_update(0x600a00c0u, 0u, 0x04000000u); /* SW freq control (phy_dis_hw_set_freq_1) */

    /* i2c_master_reset */
    for (unsigned m = 0u; m < 2u; ++m) {
        uint32_t reg = 0x600af800u + 4u * m;
        if (FUN_MODERN_READ32(reg) & (1u << 25)) {
            FUN_MODERN_WRITE32(reg, 0x04000000u);
            unsigned polls = budget;
            while (FUN_MODERN_READ32(reg) & (1u << 25)) {
                if (!polls--) return FUN_MODERN_TIMEOUT;
            }
        }
    }

    /* Analog bias + RF XPD power-on (bias_reg_set + open_i2c_xpd_new). */
    ctx->init_stage = 3u;
    r = fun_modern_phy_write_field(&ctx->bus, 0x6au, 0u, 3u, 0u, 15u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6au, 1u, 3u, 0u, 12u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6au, 0u, 7u, 4u, 12u, budget);
    if (r) return r;

    fun_c6_reg_update(0x600b0154u, 0xf0000000u, 0u);
    FUN_MODERN_WRITE32(0x600b00ccu, 1u << 3); /* TIE_LOW_XPD_BBPLL_I2C */
    FUN_MODERN_DELAY_US(100);
    fun_c6_reg_update(0x600b0154u, 0u, 0xf0000000u);
    FUN_MODERN_WRITE32(0x600b00ccu, 1u << 28); /* TIE_HIGH_XPD_BBPLL_I2C */
    if (!(FUN_MODERN_READ32(0x600b0154u) & 0x08000000u)) {
        fun_c6_reg_update(0x600b0154u, 0u, 0x08000000u);
        fun_c6_reg_update(0x600b0154u, 0x04000000u, 0u);
        fun_c6_reg_update(0x600b0154u, 0u, 0x04000000u);
    }
    if (!(FUN_MODERN_READ32(0x600b0154u) & 0x04000000u))
        fun_c6_reg_update(0x600b0154u, 0u, 0x04000000u);

    /* Wait for RFPLL SDM analog domain (0x63:0 == 0x5b). */
    {
        unsigned stable = 0u;
        for (unsigned n = 0; n < 500u; ++n) {
            uint8_t id = 0u;
            r = fun_modern_phy_read(&ctx->bus, 0x63u, 0u, &id, budget);
            if (r) return r;
            if (id == 0x5bu) { stable = 1u; break; }
            FUN_MODERN_DELAY_US(20);
        }
        if (!stable) return FUN_MODERN_TIMEOUT;
    }

    /* Clear PBUS registers, configure I2C master clock & FE registers. */
    ctx->init_stage = 4u;
    r = fun_c6_pbus_clear_all(budget);
    if (r) return r;
    for (unsigned k = 0; k < 3u; ++k)
        fun_c6_reg_update(0x600af824u + 4u * k, 0x07ffu, 0x0084u); /* i2c_clk_sel(8) */
    r = fun_modern_phy_write_field(&ctx->bus, 0x66u, 4u, 3u, 2u, 2u, budget); /* i2c_bbpll_set(1) */
    if (r) return r;
    fun_c6_reg_update(0x600af818u, 0x0600u, 0x0440u); /* i2cmst_reg_init */

    /* pwdet_reg_init_new + tx_pwctrl_bg_init bit + fe_reg_init + reg_set_new + fe_txrx_reset */
    FUN_MODERN_WRITE32(0x600a0818u, 0x0f0f0fffu);
    FUN_MODERN_WRITE32(0x600a081cu, 0x00ff0f64u);
    fun_c6_reg_update(0x600a0810u, 0x00700ff0u, 0x00210500u);
    FUN_MODERN_WRITE32(0x600a0820u, 0x0000aaaau);
    fun_c6_reg_update(0x600a0814u, 0xffu, 8u);
    fun_c6_reg_update(0x6000e000u, 0u, 0x20000000u);
    fun_c6_reg_update(0x600b1054u, 0xe0000000u, 0x80000000u);

    fun_c6_reg_update(0x600a0914u, 0u, 0x00100000u);
    fun_c6_reg_update(0x600a044cu, 0x00400000u, 0x0a000000u);
    fun_c6_reg_update(0x600a0468u, 0x00000900u, 0u);
    fun_c6_reg_update(0x600a0410u, 0xff000000u, 0xa0000000u);
    fun_c6_reg_update(0x600a0414u, 0u, 4u);
    fun_c6_reg_update(0x600a0450u, 0u, 0xe000e000u);
    fun_c6_reg_update(0x600a08f8u, 0xffu, 4u);
    fun_c6_reg_update(0x600a046cu, 0x20000000u, 0u);
    fun_c6_reg_update(0x600a0460u, 0x06000000u, 0u);
    fun_c6_reg_update(0x600a0460u, 0u, 0x06000000u);

    /* RC calibration + RX filter DCAP setup. */
    ctx->init_stage = 5u;
    r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 11u, 5u, 4u, 3u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 8u, 7u, 3u, 1u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 13u, 5u, 2u, 9u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x61u, 8u, 2u, 2u, 1u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 13u, 0u, 0u, 1u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 13u, 1u, 1u, 0u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 13u, 1u, 1u, 1u, budget);
    if (r) return r;
    FUN_MODERN_DELAY_US(100);
    uint8_t rc_byte = 0u;
    r = fun_modern_phy_read(&ctx->bus, 0x6bu, 14u, &rc_byte, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x61u, 8u, 2u, 2u, 0u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x6bu, 13u, 0u, 0u, 0u, budget);
    if (r) return r;
    ctx->rc_raw = (uint8_t)(rc_byte & 0x3fu);

    {
        int rc_eff = (int)(ctx->rc_raw > 45u ? 50u : ctx->rc_raw) + 56;
        int d233 = (rc_eff * 82) / 200 - 8;
        int d234 = (rc_eff * 82) / 400 - 8;
        if (d233 < 2) d233 = 2; else if (d233 > 40) d233 = 40;
        if (d234 < 2) d234 = 2; else if (d234 > 20) d234 = 20;
        static const int a2[4] = { 36, 50, 22, 32 };
        uint8_t d[4];
        for (unsigned i = 0; i < 4u; ++i) {
            int v = (rc_eff * 820) / (a2[i] * 104) - 8;
            int hi = (i & 1u) ? 20 : 30;
            if (v < 0) v = 0; else if (v > hi) v = hi;
            d[i] = (uint8_t)v;
        }
        const struct { uint8_t reg; uint8_t val; } dcap_w[] = {
            { 20u, d[0] }, { 21u, d[0] }, { 24u, d[0] }, { 25u, d[0] },
            { 22u, d[1] }, { 23u, d[1] },
            { 28u, d[3] }, { 29u, d[3] }, { 31u, d[3] }, { 30u, (uint8_t)(d[3] | 0x40u) },
            { 4u, (uint8_t)d233 }, { 5u, (uint8_t)d233 }, { 12u, (uint8_t)d233 }, { 13u, (uint8_t)d233 },
            { 6u, (uint8_t)d234 }, { 7u, (uint8_t)d234 }, { 14u, (uint8_t)d234 }, { 15u, (uint8_t)d234 },
        };
        for (unsigned i = 0; i < sizeof(dcap_w) / sizeof(dcap_w[0]) && !r; ++i)
            r = fun_modern_phy_write(&ctx->bus, 0x67u, dcap_w[i].reg, dcap_w[i].val, budget);
        if (r) return r;
    }

    /* phy_i2c_init1 + rfpll_chgp_cal */
    ctx->init_stage = 6u;
    r = fun_modern_phy_read(&ctx->bus, 0x62u, 15u, &ctx->saved_chgp, budget);
    if (r) return r;
    {
        const struct { uint8_t blk; uint8_t reg; uint8_t val; } init1[] = {
            { 0x6bu, 2u, 114u }, { 0x6bu, 3u, 76u }, { 0x6bu, 4u, 244u },
            { 0x6bu, 5u, 2u },   { 0x6bu, 6u, 136u }, { 0x6bu, 7u, 185u }, { 0x6bu, 8u, 129u },
            { 0x62u, 0u, 104u }, { 0x62u, 4u, 40u }, { 0x62u, 15u, ctx->saved_chgp }, { 0x62u, 11u, 68u },
            { 0x67u, 2u, 38u },
        };
        for (unsigned i = 0; i < sizeof(init1) / sizeof(init1[0]) && !r; ++i)
            r = fun_modern_phy_write(&ctx->bus, init1[i].blk, init1[i].reg, init1[i].val, budget);
        if (r) return r;
    }
    r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 15u, 6u, 6u, 0u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 15u, 5u, 5u, 0u, budget);
    if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 15u, 5u, 5u, 1u, budget);
    if (r) return r;
    unsigned chgp_done = 0u;
    for (unsigned n = 0; n < 100u; ++n) {
        FUN_MODERN_DELAY_US(20);
        uint8_t r14 = 0u;
        r = fun_modern_phy_read(&ctx->bus, 0x62u, 14u, &r14, budget);
        if (r) return r;
        if (r14 & 0x80u) {
            unsigned v = ((unsigned)(r14 & 0x1fu) * 7u) / 6u + 9u;
            if (v > 31u) v = 31u;
            r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 15u, 6u, 6u, 1u, budget);
            if (!r) r = fun_modern_phy_write_field(&ctx->bus, 0x62u, 15u, 4u, 0u, v, budget);
            chgp_done = 1u;
            break;
        }
    }
    if (r) return r;
    if (!chgp_done) return FUN_MODERN_TIMEOUT;
    {
        uint8_t sar_hi = 0u;
        r = fun_modern_phy_read(&ctx->bus, 0x69u, 4u, &sar_hi, budget);
        if (!r && (sar_hi & 0x0fu) == 0u) {
            r = fun_modern_phy_write_field(&ctx->bus, 0x69u, 4u, 3u, 0u, (1400u >> 8) & 0x0fu, budget);
            if (!r) r = fun_modern_phy_write(&ctx->bus, 0x69u, 3u, (uint8_t)(1400u & 0xffu), budget);
        }
        if (r) return r;
    }

    /* PBUS state machine memory + initial RFPLL tune (2437 MHz). */
    ctx->init_stage = 7u;
    fun_c6_write_pbus_mem();
    r = fun_c6_rfpll_tune_khz(ctx, 2437000u, budget);
    if (r) return r;

    /* Source RX DC offset search in PBUS debug mode (zero TX/PA enable;
     * unit 4 path 2 = 0 matches rom_pbus_xpd_rx_on so OTA bursts do not
     * perturb DC convergence). */
    ctx->init_stage = 8u;
    fun_c6_pbus_force_mode(1);
    r = fun_c6_pbus_force(4u, 1u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(4u, 2u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(5u, 1u, 0u, budget);
    if (!r) r = fun_c6_pbus_force(0u, 1u, 0x7fu, budget);
    if (!r) r = fun_c6_pbus_force(0u, 2u, 0xbfu, budget);
    if (!r) r = fun_c6_pbus_force(1u, 1u, 393u, budget);
    if (!r) r = fun_c6_pbus_force(1u, 2u, 0x3eu, budget);
    if (r) return r;
    fun_c6_set_rxclk_en(1);
    fun_c6_reg_update(0x600a0474u, 2u, 0u);
    FUN_MODERN_DELAY_US(1);
    fun_c6_reg_update(0x600a0474u, 1u, 0u);
    {
        uint16_t start_dc[4] = { 256u, 256u, 256u, 256u };
        const fun_c5_dc_ops dc_ops = { fun_c6_dc_set_cb, fun_c6_dc_measure_cb, ctx };
        fun_c5_dc_search res = {0};
        uint32_t agc_hold = FUN_MODERN_READ32(0x600a7030u) & 0x20000000u;
        fun_c6_reg_update(0x600a7030u, 0u, 0x20000000u);
        FUN_MODERN_DELAY_US(200);
        int dcr = fun_c5_rx_dc_search(&dc_ops, start_dc, 8u, &res);
        if (dcr == -5)
            dcr = fun_c5_rx_dc_search(&dc_ops, start_dc, 16u, &res);
        if (dcr == -5)
            dcr = fun_c5_rx_dc_search(&dc_ops, start_dc, 24u, &res);
        fun_c6_reg_update(0x600a7030u, 0x20000000u, agc_hold);
        ctx->last_dc_err = dcr;
        ctx->dc_before[0] = res.low;
        ctx->dc_before[1] = res.high;
        if (!dcr) {
            for (unsigned i = 0; i < 4u; ++i) ctx->dc_codes[i] = res.codes[i];
            ctx->dc_after[0] = res.after[0];
            ctx->dc_after[1] = res.after[1];
            ctx->dc_valid = 1u;
        } else {
            for (unsigned i = 0; i < 4u; ++i) ctx->dc_codes[i] = 256u;
            ctx->dc_valid = 0u;
        }
    }

    /* Populate 80-entry Wi-Fi RX gain RAM (0..79) while RX clock is active. */
    ctx->init_stage = 9u;
    fun_c6_write_rx_gain_table(ctx->dc_codes);
    ctx->gain_entries = 80u;

    /* Baseband RX-only initialization (zero TX PA enable). */
    ctx->init_stage = 10u;
    fun_c6_reg_update(0x600a0450u, 0u, 0x60006000u); /* iq_corr_enable */
    /* agc_reg_init_new(79, 79) */
    fun_c6_reg_update(0x600a713cu, 0x01fc0000u, (78u << 18) & 0x01fc0000u);
    fun_c6_reg_update(0x600a7094u, 0x000001fcu, (78u << 2) & 0x000001fcu);
    fun_c6_reg_update(0x600a702cu, 0x00007f00u, (79u << 8) & 0x00007f00u);
    fun_c6_reg_update(0x600a0958u, 0x000ffff0u, (79u << 4) | ((79u + 80u) << 12));
    fun_c6_reg_update(0x600a702cu, 0xff000000u, 0x32000000u);
    fun_c6_reg_update(0x600a702cu, 0u, 0x00800000u);
    fun_c6_reg_update(0x600a702cu, 0x00800000u, 0u);
    fun_c6_reg_update(0x600a7128u, 0xff000000u, 0xd2000000u);
    /* wifi_agc_sat_gain(0x81828) */
    FUN_MODERN_WRITE32(0x600a7064u, 0x00081828u);
    FUN_MODERN_WRITE32(0x600a7114u, 0x00081828u);
    /* bb_reg_init_new + set_rx_comp_new */
    fun_c6_reg_update(0x600a7400u, 0u, 0x00006000u);
    fun_c6_reg_update(0x600a7808u, 0x00003f80u, 0x00003000u);
    fun_c6_reg_update(0x600a78dcu, 0x00003f80u, 0x00000100u);
    fun_c6_reg_update(0x600a78e4u, 0x00400000u, 0u);
    fun_c6_reg_update(0x600a7c30u, 0x000ff000u, 0u);
    fun_c6_reg_update(0x600a790cu, 0x00000800u, 0u);
    fun_c6_reg_update(0x600a7ca8u, 0u, 0x00100000u);
    fun_c6_reg_update(0x600a7980u, 0x02000000u, 0u);
    fun_c6_reg_update(0x600a7890u, 0x02000000u, 0x01000000u);
    fun_c6_reg_update(0x600a7a28u, 0x00400000u, 0u);
    fun_c6_reg_update(0x600a7424u, 0x1fe00000u, 0x01000000u);
    fun_c6_reg_update(0x600a7cd0u, 0u, 0x000f000fu);
    fun_c6_reg_update(0x600a7c00u, 0u, 0x00000200u);
    fun_c6_reg_update(0x600a981cu, 0u, 0x00000800u);
    fun_c6_reg_update(0x600a7438u, 0x000001c0u, 0u);
    fun_c6_reg_update(0x600a702cu, 0xffu, 0xe9u);
    fun_c6_reg_update(0x600a70a0u, 0xff000000u, 0xe9000000u);
    /* bb_wdg_cfg + rx_11b_opt(1) + noise_floor_auto_set_new + phy_ant_init + bt_filter_reg_new */
    fun_c6_reg_update(0x600a7c3cu, 0x4000ffffu, 0x400000aau);
    fun_c6_reg_update(0x600a7c40u, 0u, 0x80000000u);
    fun_c6_reg_update(0x600a7044u, 0x00003f00u, 0x003f2100u);
    fun_c6_reg_update(0x600a7124u, 0x0000fc0fu, 0x00008403u);
    fun_c6_reg_update(0x600a8004u, 0x0000f000u, 0x00009000u);
    fun_c6_reg_update(0x600a7104u, 0x000001ffu, 0x000001e2u);
    fun_c6_reg_update(0x600a7018u, 0u, 0x10800000u);
    fun_c6_reg_update(0x600a711cu, 0x000017ffu, 0u);
    fun_c6_reg_update(0x600a7030u, 0x0003f800u, 0x0001a000u);
    fun_c6_reg_update(0x600a7120u, 0xff00ff00u, 0x1e001e00u);
    fun_c6_reg_update(0x600a0900u, 0x01c00000u, 0x02000000u);
    /* 20 MHz digital CBW + wifi_fbw_sel(0) + mac_tx_chan_offset(0) */
    fun_c6_reg_update(0x600a4400u, 3u, 0u);
    fun_c6_reg_update(0x600a981cu, 0x0cu, 0u);
    fun_c6_reg_update(0x600a7c00u, 0x40u, 0u);
    fun_c6_reg_update(0x600a0900u, 0x003f0000u, 0u);

    /* Open TEE masters and disable APM path filters (matching ESP-IDF
     * bootloader_init_mem) so Wi-Fi MAC DMA can access internal SRAM, then
     * enable BB clock and release PBUS into work mode. */
    ctx->init_stage = 11u;
    r = fun_c5_tee_masters_open(&ctx->tee);
    if (r) return r;
    ctx->saved_hp_apm_ctrl = FUN_MODERN_READ32(0x600990c4u);
    ctx->saved_lp_apm0_ctrl = FUN_MODERN_READ32(0x600998c4u);
    ctx->saved_lp_apm_ctrl = FUN_MODERN_READ32(0x600b38c4u);
    ctx->apm_saved = 1u;
    FUN_MODERN_WRITE32(0x600990c4u, 0u);
    FUN_MODERN_WRITE32(0x600998c4u, 0u);
    FUN_MODERN_WRITE32(0x600b38c4u, 0u);
    fun_c6_reg_update(0x600a981cu, 0x00010000u, 0u); /* keep bit 16 clear (matches SDK 0x10000802) */
    fun_c6_reg_update(0x600a981cu, 2u, 0u);
    fun_c6_reg_update(0x600a981cu, 0u, 2u);
    fun_c6_pbus_force_mode(0);
    fun_c6_set_rxclk_en(0);
    fun_c6_reg_update(0x600a7030u, 0x20000000u, 0u); /* enable_agc */
    fun_c6_reg_update(0x600a702cu, 0u, 0x00800000u);
    FUN_MODERN_DELAY_US(2);
    fun_c6_reg_update(0x600a702cu, 0x00800000u, 0u);
    /* Reset BB FSM & RX memories to clear power-up state. */
    fun_c6_reg_update(0x600a7a34u, 0u, 2u); fun_c6_reg_update(0x600a7a34u, 2u, 0u);
    fun_c6_reg_update(0x600a7c50u, 0u, 0x100u); fun_c6_reg_update(0x600a7c50u, 0x100u, 0u);
    fun_c6_reg_update(0x600a703cu, 0u, 0x100000u); fun_c6_reg_update(0x600a703cu, 0x100000u, 0u);
    fun_c6_reg_update(0x600a7c28u, 0u, 2u); fun_c6_reg_update(0x600a7c28u, 2u, 0u);
    fun_c6_reg_update(0x6000e000u, 0x20000000u, 0u);
    fun_c6_reg_update(0x600a00c0u, 0x18000000u, 0u); /* keep bit 26 (HW freq disabled) set! */
    fun_c6_force_txrx_off(0);

    /* Re-apply 2437 MHz baseband reciprocal now that BB is enabled. */
    r = fun_c6_rfpll_tune_khz(ctx, 2437000u, budget);
    if (r) return r;

    ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
    ctx->last_agc_ctrl = FUN_MODERN_READ32(0x600a7030u);
    ctx->last_bb_ref = FUN_MODERN_READ32(0x600a7848u);
    return 0;
}

#endif

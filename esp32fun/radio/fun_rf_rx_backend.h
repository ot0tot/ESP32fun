/* SPDX-License-Identifier: MIT AND Apache-2.0 */
/* Receive-only 2.4 GHz RF frontend backend bindings for fun_rf_rx.h.
 *
 * Underlying adapted headers retain their own Apache-2.0 notices and pinned
 * provenance manifests. Zero vendor radio archives, zero TX/PA enable.
 *
 * Qualification scope: synthesizer/frontend control, full 2.400-2.484 GHz
 * ISM kHz retune settling, AGC lockout, manual gain readback, and register
 * restore. Calibrated absolute dBm sensitivity and carrier-offset accuracy
 * remain separate RF-instrument measurements.
 */
#ifndef FUN_RF_RX_BACKEND_H
#define FUN_RF_RX_BACKEND_H

#include "fun_rf_rx.h"

#if defined(ESP32FUN_ESP32C3)

#include "legacy/rf_analog_start.h"
#include "legacy/clock80.h"
#include "legacy/pbus_init.h"
#include "legacy/rx_gain.h"

typedef struct {
    legacy_c3_rf_result rf;
    legacy_c3_clock_state clock;
    legacy_c3_pbus_result pbus;
    fun_radio_rfpll_result last_pll;
    unsigned gain_entries;
    uint32_t last_agc_reg;
    uint32_t last_agc_ctrl;
    uint32_t last_bb_ref;
    uint8_t init_stage;
    uint8_t active;
    int last_hw_error;
} fun_rf_rx_hw_ctx;

/* Caller must zero-initialize *ctx before first init so ctx->active is defined.
 * Backend assumes reference crystal frequencies of 40 MHz (ESP32/C3/S3/C6)
 * and 48 MHz (C5); other crystal rates are not supported here. */
static inline int fun_rf_rx_c3_init(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || ctx->active) return FUN_RF_RX_INVALID;
    for (unsigned i = 0; i < sizeof(*ctx); ++i) ((uint8_t *)ctx)[i] = 0u;

    ctx->init_stage = 1u;
    int r = legacy_c3_rf_start(2437u, &ctx->rf);
    if (r) { ctx->last_hw_error = r; goto fail; }
    ctx->last_pll = ctx->rf.pll;

    ctx->init_stage = 2u;
    r = legacy_c3_clock80(&ctx->clock);
    if (r) { ctx->last_hw_error = r; goto fail; }

    ctx->init_stage = 3u;
    r = legacy_c3_pbus_init(&ctx->pbus);
    if (r) { ctx->last_hw_error = r; goto fail; }

    ctx->init_stage = 4u;
    r = legacy_c3_rx_uncalibrated_start(&ctx->gain_entries);
    if (r) { ctx->last_hw_error = r; goto fail; }

    ctx->last_agc_reg = LEGACY_READ(0x6001c02cu);
    ctx->last_agc_ctrl = LEGACY_READ(0x6001c030u);
    ctx->last_bb_ref = LEGACY_READ(0x6001cc48u);
    ctx->active = 1u;
    return FUN_RF_RX_OK;

fail:
    fun_c3_radio_power_off();
    fun_c3_radio_update(C3_RADIO_CLOCK_REG, 64u, 0u);
    if (ctx->clock.active) (void)legacy_c3_clock_restore(&ctx->clock);
    return FUN_RF_RX_IO;
}

static inline void fun_rf_rx_c3_deinit(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return;
    fun_c3_radio_update(C3_RADIO_RESET_REG, 4u, 4u);
    Delay_Us(2);
    fun_c3_radio_update(C3_RADIO_RESET_REG, 4u, 0u);
    Delay_Us(2);
    fun_c3_radio_power_off();
    fun_c3_radio_update(C3_RADIO_CLOCK_REG, 64u, 0u);
    if (ctx->clock.active) (void)legacy_c3_clock_restore(&ctx->clock);
    ctx->active = 0u;
}

static inline int fun_rf_rx_c3_set_freq_khz(void *vctx, uint32_t freq_khz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    unsigned mhz = (unsigned)(freq_khz / 1000u);
    int16_t rem = (int16_t)(freq_khz % 1000u);
    fun_radio_rfpll_result pll = {{0, 0, 0}, 0, 0, 0};
    int r = fun_radio_rfpll_program(mhz, 40u, rem, 10000u, 100u, &pll);
    if (r) {
        ctx->last_hw_error = r;
        return FUN_RF_RX_IO;
    }
    ctx->last_pll = pll;
    /* Update baseband frequency reciprocal (80 << 23) / freq_mhz in low 24 bits. */
    uint32_t coeff = (uint32_t)(((80ull << 23) * 1000ull) / (uint64_t)freq_khz);
    fun_c3_radio_update(0x6001cc48u, 0x00ffffffu, coeff & 0x00ffffffu);
    ctx->last_bb_ref = LEGACY_READ(0x6001cc48u);
    if ((ctx->last_bb_ref & 0x00ffffffu) != (coeff & 0x00ffffffu)) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c3_set_agc(void *vctx, uint8_t enabled)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (!enabled) {
        /* Lock manual RX gain via 0x6001c02c bit23 (rx_gain_force) while
         * keeping 0x6001c030 bit8 clear so the baseband RX pipeline stays live. */
        fun_c3_radio_update(0x6001c030u, 1u << 8, 0u);
        fun_c3_radio_update(0x6001c02cu, 1u << 23, 1u << 23);
        ctx->last_agc_ctrl = LEGACY_READ(0x6001c030u);
        ctx->last_agc_reg = LEGACY_READ(0x6001c02cu);
        if ((ctx->last_agc_ctrl & (1u << 8)) || !(ctx->last_agc_reg & (1u << 23))) {
            ctx->last_hw_error = -4;
            return FUN_RF_RX_IO;
        }
        return FUN_RF_RX_OK;
    }
    fun_c3_radio_update(0x6001c030u, 1u << 8, 0u);
    fun_c3_radio_update(0x6001c02cu, 0xff800000u, 0x3e800000u);
    fun_c3_radio_update(0x6001c02cu, 0xff800000u, 0x3e000000u);
    ctx->last_agc_ctrl = LEGACY_READ(0x6001c030u);
    ctx->last_agc_reg = LEGACY_READ(0x6001c02cu);
    if ((ctx->last_agc_ctrl & (1u << 8)) || (ctx->last_agc_reg & (1u << 23))) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c3_set_gain(void *vctx, uint8_t gain)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (gain > 79u) return FUN_RF_RX_RANGE;
    uint32_t field = ((uint32_t)gain << 24) | (1u << 23);
    fun_c3_radio_update(0x6001c02cu, 0xff800000u, field);
    ctx->last_agc_reg = LEGACY_READ(0x6001c02cu);
    if ((ctx->last_agc_reg & 0xff800000u) != field) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c3_set_bw_mhz(void *vctx, uint8_t bw_mhz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (bw_mhz == 20u) return FUN_RF_RX_OK;
    if (bw_mhz == 40u) return FUN_RF_RX_UNSUPPORTED;
    return FUN_RF_RX_INVALID;
}

static inline int fun_rf_rx_hw_init(fun_rf_rx *rf, fun_rf_rx_hw_ctx *ctx)
{
    fun_rf_rx_caps caps = {0};
    int r = fun_rf_rx_target_caps(FUN_RF_RX_TARGET_ESP32C3, &caps);
    if (r) return r;
    const fun_rf_rx_ops ops = {
        fun_rf_rx_c3_init, fun_rf_rx_c3_deinit,
        fun_rf_rx_c3_set_freq_khz, fun_rf_rx_c3_set_gain,
        fun_rf_rx_c3_set_bw_mhz, fun_rf_rx_c3_set_agc
    };
    return fun_rf_rx_init(rf, &caps, &ops, ctx);
}

#elif defined(ESP32FUN_ESP32S3)

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include "xtensa/rf_analog_start.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include "xtensa/clock80.h"
#include "xtensa/pbus_init.h"
#include "xtensa/rx_gain.h"

typedef struct {
    fun_s3_rf_analog_result rf;
    fun_s3_pbus_result pbus;
    fun_radio_rfpll_result last_pll;
    uint32_t saved_clock, saved_period, saved_ldo, saved_mhz;
    unsigned gain_entries;
    uint32_t last_agc_reg;
    uint32_t last_agc_ctrl;
    uint32_t last_bb_ref;
    uint8_t clock_changed;
    uint8_t init_stage;
    uint8_t active;
    int last_hw_error;
} fun_rf_rx_hw_ctx;

static inline void fun_rf_rx_s3_restore_clock(fun_rf_rx_hw_ctx *ctx)
{
    if (!ctx->clock_changed) return;
    fun_xtensa_update(0x600c0060u, 0xfffu, ctx->saved_clock);
    fun_xtensa_update(0x600c0010u, 3u, ctx->saved_period);
    fun_xtensa_update(0x600081fcu, 0x3fu << 13, ctx->saved_ldo);
    fun_rom_set_cpu_mhz(ctx->saved_mhz);
    ctx->clock_changed = 0u;
}

static inline int fun_rf_rx_s3_init(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || ctx->active) return FUN_RF_RX_INVALID;
    for (unsigned i = 0; i < sizeof(*ctx); ++i) ((uint8_t *)ctx)[i] = 0u;

    ctx->saved_clock = FX_READ(0x600c0060u);
    ctx->saved_period = FX_READ(0x600c0010u);
    ctx->saved_ldo = FX_READ(0x600081fcu);
    ctx->saved_mhz = fun_cpu_mhz();

    ctx->init_stage = 1u;
    int r = fun_s3_rf_analog_start(2437u, &ctx->rf);
    if (r) { ctx->last_hw_error = r; goto fail; }
    ctx->last_pll = ctx->rf.pll;

    ctx->init_stage = 2u;
    ctx->clock_changed = 1u;
    r = fun_s3_clock80();
    if (r) { ctx->last_hw_error = r; goto fail; }

    ctx->init_stage = 3u;
    r = fun_s3_pbus_init(&ctx->pbus);
    if (r) { ctx->last_hw_error = r; goto fail; }

    ctx->init_stage = 4u;
    r = fun_s3_rx_uncalibrated_start(&ctx->gain_entries);
    if (r) { ctx->last_hw_error = r; goto fail; }

    ctx->last_agc_reg = FX_READ(0x6001c02cu);
    ctx->last_agc_ctrl = FX_READ(0x6001c030u);
    ctx->last_bb_ref = FX_READ(0x6001cc48u);
    ctx->active = 1u;
    return FUN_RF_RX_OK;

fail:
    fun_xtensa_power_off();
    fun_xtensa_update(FX_CLOCK_REG, 64u, 0u);
    fun_rf_rx_s3_restore_clock(ctx);
    return FUN_RF_RX_IO;
}

static inline void fun_rf_rx_s3_deinit(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return;
    fun_xtensa_update(FX_RESET_REG, 4u, 4u);
    Delay_Us(2);
    fun_xtensa_update(FX_RESET_REG, 4u, 0u);
    Delay_Us(2);
    fun_xtensa_power_off();
    fun_xtensa_update(FX_CLOCK_REG, 64u, 0u);
    fun_rf_rx_s3_restore_clock(ctx);
    ctx->active = 0u;
}

static inline int fun_rf_rx_s3_set_freq_khz(void *vctx, uint32_t freq_khz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    unsigned mhz = (unsigned)(freq_khz / 1000u);
    int16_t rem = (int16_t)(freq_khz % 1000u);
    fun_radio_rfpll_result pll = {{0, 0, 0}, 0, 0, 0};
    int r = fun_radio_rfpll_program(mhz, 40u, rem, 10000u, 100u, &pll);
    if (r) {
        ctx->last_hw_error = r;
        return FUN_RF_RX_IO;
    }
    ctx->last_pll = pll;
    uint32_t coeff = (uint32_t)(((80ull << 23) * 1000ull) / (uint64_t)freq_khz);
    fun_xtensa_update(0x6001cc48u, 0x00ffffffu, coeff & 0x00ffffffu);
    ctx->last_bb_ref = FX_READ(0x6001cc48u);
    if ((ctx->last_bb_ref & 0x00ffffffu) != (coeff & 0x00ffffffu)) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_s3_set_agc(void *vctx, uint8_t enabled)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (!enabled) {
        /* Lock manual RX gain via 0x6001c02c bit23 (rx_gain_force) while
         * keeping 0x6001c030 bit8 clear so the baseband RX pipeline stays live. */
        fun_xtensa_update(0x6001c030u, 1u << 8, 0u);
        fun_xtensa_update(0x6001c02cu, 1u << 23, 1u << 23);
        ctx->last_agc_ctrl = FX_READ(0x6001c030u);
        ctx->last_agc_reg = FX_READ(0x6001c02cu);
        if ((ctx->last_agc_ctrl & (1u << 8)) || !(ctx->last_agc_reg & (1u << 23))) {
            ctx->last_hw_error = -4;
            return FUN_RF_RX_IO;
        }
        return FUN_RF_RX_OK;
    }
    fun_xtensa_update(0x6001c030u, 1u << 8, 0u);
    fun_xtensa_update(0x6001c02cu, 0xff800000u, 0x3e800000u);
    fun_xtensa_update(0x6001c02cu, 0xff800000u, 0x3e000000u);
    ctx->last_agc_ctrl = FX_READ(0x6001c030u);
    ctx->last_agc_reg = FX_READ(0x6001c02cu);
    if ((ctx->last_agc_ctrl & (1u << 8)) || (ctx->last_agc_reg & (1u << 23))) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_s3_set_gain(void *vctx, uint8_t gain)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (gain > 82u) return FUN_RF_RX_RANGE;
    uint32_t field = ((uint32_t)gain << 24) | (1u << 23);
    fun_xtensa_update(0x6001c02cu, 0xff800000u, field);
    ctx->last_agc_reg = FX_READ(0x6001c02cu);
    if ((ctx->last_agc_reg & 0xff800000u) != field) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_s3_set_bw_mhz(void *vctx, uint8_t bw_mhz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (bw_mhz == 20u) return FUN_RF_RX_OK;
    if (bw_mhz == 40u) return FUN_RF_RX_UNSUPPORTED;
    return FUN_RF_RX_INVALID;
}

static inline int fun_rf_rx_hw_init(fun_rf_rx *rf, fun_rf_rx_hw_ctx *ctx)
{
    fun_rf_rx_caps caps = {0};
    int r = fun_rf_rx_target_caps(FUN_RF_RX_TARGET_ESP32S3, &caps);
    if (r) return r;
    const fun_rf_rx_ops ops = {
        fun_rf_rx_s3_init, fun_rf_rx_s3_deinit,
        fun_rf_rx_s3_set_freq_khz, fun_rf_rx_s3_set_gain,
        fun_rf_rx_s3_set_bw_mhz, fun_rf_rx_s3_set_agc
    };
    return fun_rf_rx_init(rf, &caps, &ops, ctx);
}

#elif defined(ESP32FUN_ESP32C5)

#ifndef FUN_MODERN_DELAY_US
#define FUN_MODERN_DELAY_US(us) Delay_Us(us)
#endif
#include "modern/c5_eco2.h"
#include "modern/c5_rfpll.h"
#include "modern/c5_generic_init.h"
#include "modern/c5_command_memory.h"
#include "modern/c5_bbpll_clock.h"
#include "modern/c5_cpu_clock.h"
#include "modern/c5_hardware_frequency.h"
#include "modern/c5_baseband.h"
#include "modern/c5_rx_gain_mem.h"
#include "modern/c5_rx_gain_ladder.h"
#include "modern/c5_tee_master.h"
#include "modern/c5_rx_dc_search.h"
#include "modern/mac_registers.h"
#define FUN_C5_EST_READ(a) FUN_MODERN_READ32(a)
#define FUN_C5_EST_WRITE(a, v) FUN_MODERN_WRITE32(a, v)
#include "modern/c5_rx_estimator.h"

/* Forward hook used by c5_frontend_production.h for command_memory + hw_freq. */
static struct fun_rf_rx_c5_ctx_s *fun_rf_rx_c5_active_init;
static inline int fun_rf_rx_c5_prepare_pbus(unsigned budget);
#define FUN_MODERN_C5_PRODUCTION_PREPARE_PBUS(budget) fun_rf_rx_c5_prepare_pbus(budget)
#define FUN_MODERN_C5_PRODUCTION_DEFER_BB 1
#define FUN_MODERN_C5_PRODUCTION_COEX_CLOCK 1
#include "modern/c5_frontend_production.h"

typedef struct fun_rf_rx_c5_ctx_s {
    fun_modern_phy_bus bus;
    fun_modern_phy_bus rf_bus;
    fun_modern_c5_eco2_state eco2;
    fun_modern_c5_bbpll_clock_state bbpll;
    fun_modern_c5_cpu_clock_state cpu_clock;
    fun_modern_c5_generic_state generic;
    fun_modern_c5_rfpll_state rfpll;
    fun_modern_c5_command_memory_state command;
    fun_modern_c5_hardware_frequency_state frequency;
    fun_modern_c5_production_fe_state fe3;
    fun_modern_c5_bb_state bb;
    fun_c5_tee_state tee;
    uint16_t dc_codes[4];
    int32_t dc_after[2];
    uint8_t dc_valid;
    uint8_t mac_owned;
    uint32_t rx_clock_saved;
    uint32_t last_agc_reg;
    uint32_t last_agc_ctrl;
    uint32_t last_bb_ref;
    uint32_t last_sdm_word;
    unsigned gain_entries;
    uint8_t rx_clock_owned;
    uint8_t init_stage;
    uint8_t active;
    int last_hw_error;
    int restore_error;
} fun_rf_rx_hw_ctx;

static inline void fun_rf_rx_c5_delay_cb(unsigned us) { Delay_Us(us); }

static inline int fun_rf_rx_c5_dc_set(void *vctx, unsigned index, unsigned code)
{
    (void)vctx;
    if (index > 3u || code > 511u) return -2;
    unsigned unit = 2u + (index & 1u), path = 1u + (index >> 1);
    uint16_t actual = 0u;
    int r = fun_modern_c5_pbus_force(unit, path, code, 20000u);
    if (r) return r;
    r = fun_modern_c5_pbus_read(unit, path, &actual);
    if (r) return r;
    if (actual != code) return -4;
    Delay_Us(200);
    return 0;
}

static inline int fun_rf_rx_c5_dc_measure(void *vctx, int32_t mean[2])
{
    (void)vctx;
    int64_t sum[2] = {0, 0};
    for (unsigned n = 0; n < 8u; ++n) {
        fun_c5_rx_estimation value = {0};
        int r = fun_c5_rx_estimate(4096u, 20000u, fun_rf_rx_c5_delay_cb, &value);
        if (r) return r;
        sum[0] += value.i;
        sum[1] += value.q;
    }
    mean[0] = (int32_t)(sum[0] / 8);
    mean[1] = (int32_t)(sum[1] / 8);
    return 0;
}

static inline int fun_rf_rx_c5_prepare_pbus(unsigned budget)
{
    fun_rf_rx_hw_ctx *ctx = fun_rf_rx_c5_active_init;
    if (!ctx) return FUN_MODERN_INVALID;
    int r = fun_modern_c5_command_memory_start(&ctx->command, &ctx->eco2, budget);
    if (r) return r;
    return fun_modern_c5_hardware_frequency_start(&ctx->rf_bus, &ctx->frequency,
                                                  &ctx->rfpll, 2437u, budget);
}

/* Full kHz-resolution C5 2.400-2.484 GHz RFPLL tune, preserving the exact
 * VCO/TM7 centering calibration sequence from c5_rfpll.h. */
static inline int fun_rf_rx_c5_rfpll_tune_khz(fun_rf_rx_hw_ctx *ctx, uint32_t freq_khz,
                                              unsigned budget)
{
    uint32_t word = 0u;
    int r = fun_rf_rx_sdm_c5(freq_khz, 48u, &word);
    if (r) return r;
    ctx->rfpll.word = word;
    ctx->last_sdm_word = word;

    r = fun_modern_c5_write_sdm(&ctx->rf_bus, word, budget);
    if (r) return r;
    for (unsigned n = 0; n < 4u; ++n) {
        uint8_t actual = 0u, expected = (uint8_t)(word >> (8u * (3u - n)));
        r = fun_modern_phy_read(&ctx->rf_bus, 0x63u, 2u + n, &actual, budget);
        if (r) return r;
        if (actual != expected) {
            ctx->rfpll.failed_block = 0x63u;
            ctx->rfpll.failed_reg = (uint8_t)(2u + n);
            ctx->rfpll.actual = actual;
            ctx->rfpll.expected = expected;
            return -4;
        }
    }

    unsigned mhz = (unsigned)(freq_khz / 1000u);
#define C5_RX_PLL_FIELD(block, reg, msb, lsb, value) do { \
    r = fun_modern_phy_write_field(&ctx->rf_bus, (block), (reg), (msb), (lsb), (value), budget); \
    if (r) return r; \
} while (0)
    C5_RX_PLL_FIELD(0x63u, 0x15u, 4u, 0u, mhz <= 2439u ? 30u : 16u);
    C5_RX_PLL_FIELD(0x6au, 0u, 7u, 4u, 9u);
    r = fun_modern_phy_write(&ctx->rf_bus, 0x63u, 7u, mhz == 2402u ? 128u : 0u, budget);
    if (r) return r;
    uint8_t initial = (uint8_t)(127 + ((int)mhz - 2400) / -3);
    r = fun_modern_phy_write(&ctx->rf_bus, 0x63u, 0x1bu, initial, budget);
    if (r) return r;
    C5_RX_PLL_FIELD(0x63u, 0x17u, 7u, 4u, 15u);
    C5_RX_PLL_FIELD(0x63u, 0u, 0u, 0u, 0u);
    C5_RX_PLL_FIELD(0x63u, 0u, 0u, 0u, 1u);
    C5_RX_PLL_FIELD(0x63u, 0x13u, 1u, 1u, 0u);
    C5_RX_PLL_FIELD(0x63u, 0x13u, 0u, 0u, 0u);
    FUN_MODERN_DELAY_US(5);
    C5_RX_PLL_FIELD(0x63u, 0x13u, 0u, 0u, 1u);
    C5_RX_PLL_FIELD(0x68u, 0u, 5u, 5u, 1u);
    C5_RX_PLL_FIELD(0x68u, 7u, 3u, 2u, 2u);
    C5_RX_PLL_FIELD(0x68u, 0u, 6u, 6u, 1u);
    C5_RX_PLL_FIELD(0x68u, 0u, 6u, 6u, 0u);
    FUN_MODERN_DELAY_US(305);

    unsigned tm7 = 1u, tm7_ok = 0u;
    ctx->rfpll.attempts = 0u;
    do {
        C5_RX_PLL_FIELD(0x63u, 0x0fu, 7u, 7u, tm7);
        C5_RX_PLL_FIELD(0x63u, 0u, 0u, 0u, 0u);
        C5_RX_PLL_FIELD(0x63u, 0u, 0u, 0u, 1u);
        FUN_MODERN_DELAY_US(20);
        r = fun_modern_phy_read(&ctx->rf_bus, 0x63u, 0x0bu, &ctx->rfpll.code, budget);
        if (r) return r;
        ++ctx->rfpll.attempts;
        if ((uint8_t)(ctx->rfpll.code - 125u) > 5u) { tm7_ok = 1u; break; }
        tm7 = !tm7;
    } while (ctx->rfpll.attempts < 10u);
    r = fun_modern_phy_read(&ctx->rf_bus, 0x63u, 0x0cu, &ctx->rfpll.status, budget);
    if (r) return r;
    if (!tm7_ok) return -4;
#undef C5_RX_PLL_FIELD
    return 0;
}

static inline int fun_rf_rx_c5_rollback(fun_rf_rx_hw_ctx *ctx)
{
    int first_err = 0;
    const unsigned budget = 20000u;
    if (ctx->mac_owned) {
        int r = fun_c5_mac_quiesce(budget, fun_rf_rx_c5_delay_cb);
        if (r && !first_err) first_err = r;
        ctx->mac_owned = 0u;
    }
    if (ctx->tee.active) {
        int r = fun_c5_tee_masters_restore(&ctx->tee);
        if (r && !first_err) first_err = r;
    }
    if (ctx->rx_clock_owned) {
        fun_modern_c5_update(0x600a0890u, 0xc000u, ctx->rx_clock_saved);
        if ((FUN_MODERN_READ32(0x600a0890u) & 0xc000u) != ctx->rx_clock_saved && !first_err)
            first_err = -4;
        ctx->rx_clock_owned = 0u;
    }
    if (ctx->bb.active) {
        int r = fun_modern_c5_bb_restore(&ctx->bb, budget);
        if (r && !first_err) first_err = r;
    }
    if (ctx->fe3.active) {
        if (ctx->frequency.active) fun_modern_c5_update(0x600a001cu, 0u, 0x20000000u);
        if (ctx->command.active) {
            int r = fun_modern_c5_command_memory_restore(&ctx->command, budget);
            if (r && !first_err) first_err = r;
        }
        if (ctx->frequency.active) {
            int r = fun_modern_c5_hardware_frequency_restore(&ctx->frequency, budget);
            if (r && !first_err) first_err = r;
        }
        int r = fun_modern_c5_production_fe_stop(&ctx->fe3, budget);
        if (r && !first_err) first_err = r;
    }
    if (ctx->generic.active && ctx->generic.count) {
        int r = fun_modern_c5_generic_restore(&ctx->rf_bus, &ctx->generic, budget);
        if (r && !first_err) first_err = r;
    }
    if (ctx->rfpll.active) {
        int r = fun_modern_c5_rfpll_restore(&ctx->rf_bus, &ctx->rfpll, budget);
        if (r && !first_err) first_err = r;
    }
    if (ctx->generic.active) {
        int r = fun_modern_c5_generic_release(&ctx->rf_bus, &ctx->generic, budget);
        if (r && !first_err) first_err = r;
    }
    if (ctx->cpu_clock.active) {
        int r = fun_modern_c5_cpu_clock_restore(&ctx->cpu_clock, budget, fun_rom_set_cpu_mhz);
        if (r && !first_err) first_err = r;
    }
    if (ctx->bbpll.active) {
        int r = fun_modern_c5_bbpll_clock_restore(&ctx->rf_bus, &ctx->bbpll, budget);
        if (r && !first_err) first_err = r;
    }
    if (ctx->eco2.powered) {
        int r = fun_modern_c5_eco2_stop(&ctx->bus, &ctx->eco2, budget);
        if (r && !first_err) first_err = r;
    }
    ctx->restore_error = first_err;
    return first_err;
}

static inline int fun_rf_rx_c5_init(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || ctx->active) return FUN_RF_RX_INVALID;
    if (*(const volatile uint32_t *)0x40000010u != 0x17u ||
        *(const volatile uint32_t *)0x40000014u != 2u) return FUN_RF_RX_UNSUPPORTED;

    for (unsigned i = 0; i < sizeof(*ctx); ++i) ((uint8_t *)ctx)[i] = 0u;
    const unsigned budget = 20000u;
    fun_modern_phy_bus_init(&ctx->bus, FUN_MODERN_C5_ROM_ECO2);
    fun_modern_phy_bus_init(&ctx->rf_bus, FUN_MODERN_C5_CRATE_030);

    int r;
    ctx->init_stage = 1u;
    r = fun_modern_c5_eco2_power_on(&ctx->bus, &ctx->eco2);
    if (r) goto fail;

    ctx->init_stage = 2u;
    r = fun_modern_c5_bbpll_clock_start(&ctx->rf_bus, &ctx->bbpll, budget);
    if (r) goto fail;

    ctx->init_stage = 3u;
    r = fun_modern_c5_cpu_clock_start(&ctx->cpu_clock, fun_cpu_mhz(), budget, fun_rom_set_cpu_mhz);
    if (r) goto fail;

    ctx->init_stage = 4u;
    r = fun_modern_c5_generic_begin(&ctx->rf_bus, &ctx->generic, budget);
    if (r) goto fail;

    ctx->init_stage = 5u;
    r = fun_modern_c5_eco2_rc_cal(&ctx->bus, &ctx->eco2, budget);
    if (r) goto fail;
    r = fun_modern_c5_eco2_filter_init(&ctx->bus, &ctx->eco2, budget);
    if (r) goto fail;

    ctx->init_stage = 6u;
    r = fun_modern_c5_rfpll_init(&ctx->rf_bus, &ctx->rfpll, budget);
    if (r) goto fail;
    r = fun_modern_c5_generic_defaults(&ctx->rf_bus, &ctx->generic, &ctx->eco2, budget);
    if (r) goto fail;

    ctx->init_stage = 7u;
    r = fun_modern_c5_rfpll_tune(&ctx->rf_bus, &ctx->rfpll, 2437u, budget);
    if (r) goto fail;
    ctx->last_sdm_word = ctx->rfpll.word;

    ctx->init_stage = 8u;
    fun_rf_rx_c5_active_init = ctx;
    r = fun_modern_c5_production_fe_start_profile(&ctx->fe3, budget, 1, 1, 0, 1, 1, 1, 1, 1);
    fun_rf_rx_c5_active_init = 0;
    if (r) goto fail;

    /* Direct receive-only PLL + baseband + DC calibration + work-mode RX gain RAM.
     * Zero TX gain table, zero PA enable, zero MAC TX init. */
    ctx->init_stage = 9u;
    r = fun_c5_tee_masters_open(&ctx->tee);
    if (r) goto fail;
    ctx->mac_owned = 1u;
    r = fun_c5_mac_reset(budget);
    if (r) goto fail;
    fun_modern_c5_update(0x600a001cu, 0u, 0x20000000u);
    r = fun_rf_rx_c5_rfpll_tune_khz(ctx, 2437000u, budget);
    if (r) goto fail;
    r = fun_modern_c5_bb_start(&ctx->bb, 50u, budget);
    if (r) goto fail;

    ctx->init_stage = 10u;
    r = fun_modern_c5_rx_channel_2g(&ctx->rf_bus, 2437u, budget);
    if (r) goto fail;
    r = fun_modern_c5_manual_rx_gain(63u, 127u, 1u, budget);
    if (r) goto fail;

    ctx->init_stage = 11u;
    ctx->rx_clock_saved = FUN_MODERN_READ32(0x600a0890u) & 0xc000u;
    ctx->rx_clock_owned = 1u;
    r = fun_modern_c5_rx_clock_enable(1);
    if (r) goto fail;
    r = fun_modern_c5_mac_bb_clock_enable(1);
    if (r) goto fail;

    /* Run source RX DC search while PBUS force mode & RX clocks are active. */
    ctx->init_stage = 12u;
    {
        fun_modern_c5_update(0x600a0450u, 2u, 0u);
        Delay_Us(1);
        fun_modern_c5_update(0x600a0450u, 1u, 0u);
        uint16_t original[4] = {256u, 256u, 256u, 256u};
        for (unsigned n = 0; n < 4u; ++n)
            (void)fun_modern_c5_pbus_read(2u + (n & 1u), 1u + (n >> 1), original + n);
        const fun_c5_dc_ops dc_ops = { fun_rf_rx_c5_dc_set, fun_rf_rx_c5_dc_measure, ctx };
        fun_c5_dc_search corrected = {0};
        uint32_t agc_hold = FUN_MODERN_READ32(0x600a7030u) & 0x20000000u;
        fun_modern_c5_update(0x600a7030u, 0u, 0x20000000u);
        int dcr = fun_c5_rx_dc_search(&dc_ops, original, 8u, &corrected);
        fun_modern_c5_update(0x600a7030u, 0x20000000u, agc_hold);
        if (!dcr) {
            for (unsigned n = 0; n < 4u; ++n) ctx->dc_codes[n] = corrected.codes[n];
            ctx->dc_after[0] = corrected.after[0];
            ctx->dc_after[1] = corrected.after[1];
            ctx->dc_valid = 1u;
        } else {
            for (unsigned n = 0; n < 4u; ++n) ctx->dc_codes[n] = 256u;
            ctx->dc_valid = 0u;
        }
    }

    /* Populate all 84 entries of the 2.4 GHz RX gain RAM with the verified
     * gain ladder and freshly searched DC trims. */
    ctx->init_stage = 13u;
    for (unsigned n = 0; n < 84u; ++n) {
        fun_c5_rx_gain_entry e = {
            0u, 0u,
            ctx->dc_codes[3], ctx->dc_codes[1],
            ctx->dc_codes[2], ctx->dc_codes[0],
            fun_c5_native_rx_ladder[n][1],
            fun_c5_native_rx_ladder[n][2],
            fun_c5_native_rx_ladder[n][0]
        };
        r = fun_c5_rx_gain_fill(&e, n, 1u);
        if (r) goto fail;
    }
    ctx->gain_entries = 84u;
    r = fun_modern_c5_rx_gain_limit(83u);
    if (r) goto fail;

    /* Exit PBUS debug/force mode into work mode so BB/AGC uses RX gain RAM. */
    fun_modern_c5_update(0x600a0884u, 1u, 0u);
    fun_modern_c5_update(0x600a088cu, 0u, 0x04000000u);
    if (FUN_MODERN_READ32(0x600a9c18u) & 2u) {
        Delay_Us(1);
        fun_modern_c5_update(0x600a702cu, 0xff000000u, 0x32000000u);
        fun_modern_c5_update(0x600a702cu, 0u, 0x00800000u);
        Delay_Us(2);
        fun_modern_c5_update(0x600a702cu, 0x00800000u, 0u);
    }
    fun_modern_c5_update(0x600a0890u, 0xc000u, 0u);
    fun_modern_c5_update(0x600a9c08u, 0x1du, 0u);

    ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
    ctx->last_agc_ctrl = FUN_MODERN_READ32(0x600a7030u);
    ctx->last_bb_ref = FUN_MODERN_READ32(0x600a7848u);
    ctx->active = 1u;
    return FUN_RF_RX_OK;

fail:
    ctx->last_hw_error = r;
    (void)fun_rf_rx_c5_rollback(ctx);
    return FUN_RF_RX_IO;
}

static inline void fun_rf_rx_c5_deinit(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return;
    (void)fun_rf_rx_c5_rollback(ctx);
    ctx->active = 0u;
}

static inline int fun_rf_rx_c5_set_freq_khz(void *vctx, uint32_t freq_khz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    const unsigned budget = 20000u;
    int r = fun_rf_rx_c5_rfpll_tune_khz(ctx, freq_khz, budget);
    if (r) {
        ctx->last_hw_error = r;
        return FUN_RF_RX_IO;
    }
    /* Update 2.4 GHz baseband normal-RX reciprocal for the exact kHz frequency. */
    uint32_t reciprocal = (uint32_t)((((uint64_t)0x7fffffffu * 1000ull) / (uint64_t)freq_khz + 4ull) >> 3);
    fun_modern_c5_update(0x600a7848u, 0x1fffffffu, 0x17000000u | (reciprocal & 0x00ffffffu));
    ctx->last_bb_ref = FUN_MODERN_READ32(0x600a7848u);
    if ((ctx->last_bb_ref & 0x1fffffffu) != (0x17000000u | (reciprocal & 0x00ffffffu))) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c5_set_agc(void *vctx, uint8_t enabled)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (!enabled) {
        /* Force manual RX gain index in work mode via 0x600a702c bit23.
         * Keep 0x600a7030 bit29 clear so the baseband RX/ADC path stays live. */
        fun_modern_c5_update(0x600a702cu, 0u, 0x00800000u);
        ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
        ctx->last_agc_ctrl = FUN_MODERN_READ32(0x600a7030u);
        if (!(ctx->last_agc_reg & 0x00800000u)) {
            ctx->last_hw_error = -4;
            return FUN_RF_RX_IO;
        }
        return FUN_RF_RX_OK;
    }
    fun_modern_c5_update(0x600a7030u, 0x20000000u, 0u);
    /* Pulse 0x600a702c bit23 (matching phy_pbus_force_mode(0) / enable_agc)
     * and reset BB FSM so the AGC loop resumes cleanly after forced gain. */
    fun_modern_c5_update(0x600a702cu, 0xff000000u, 0x32000000u);
    fun_modern_c5_update(0x600a702cu, 0u, 0x00800000u);
    Delay_Us(2);
    fun_modern_c5_update(0x600a702cu, 0x00800000u, 0u);
    fun_modern_c5_update(0x600a7c28u, 0u, 2u);
    fun_modern_c5_update(0x600a7c28u, 2u, 0u);
    ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
    ctx->last_agc_ctrl = FUN_MODERN_READ32(0x600a7030u);
    if ((ctx->last_agc_reg & 0x00800000u) || (ctx->last_agc_ctrl & 0x20000000u)) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c5_set_gain(void *vctx, uint8_t gain)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (gain > 83u) return FUN_RF_RX_RANGE;
    uint32_t field = ((uint32_t)gain << 24) | 0x00800000u;
    fun_modern_c5_update(0x600a702cu, 0xff800000u, field);
    ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
    if ((ctx->last_agc_reg & 0xff800000u) != field) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c5_set_bw_mhz(void *vctx, uint8_t bw_mhz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (bw_mhz == 20u) return FUN_RF_RX_OK;
    if (bw_mhz == 40u) return FUN_RF_RX_UNSUPPORTED;
    return FUN_RF_RX_INVALID;
}

static inline int fun_rf_rx_hw_init(fun_rf_rx *rf, fun_rf_rx_hw_ctx *ctx)
{
    fun_rf_rx_caps caps = {0};
    int r = fun_rf_rx_target_caps(FUN_RF_RX_TARGET_ESP32C5, &caps);
    if (r) return r;
    const fun_rf_rx_ops ops = {
        fun_rf_rx_c5_init, fun_rf_rx_c5_deinit,
        fun_rf_rx_c5_set_freq_khz, fun_rf_rx_c5_set_gain,
        fun_rf_rx_c5_set_bw_mhz, fun_rf_rx_c5_set_agc
    };
    return fun_rf_rx_init(rf, &caps, &ops, ctx);
}

#elif defined(ESP32FUN_ESP32)

#include "esp32/power.h"
#include "esp32/bbpll.h"
#include "esp32/cpu_clock.h"
#include "esp32/precal.h"
#include "esp32/pbus_cold.h"
#include "esp32/rfpll_cold.h"
#include "esp32/gain_cold.h"
#include "esp32/bb_cold.h"
#include "esp32/pbus_program.h"
#include "esp32/gain_table.h"
#include "esp32/coexist.h"
#include "esp32/rx_controls.h"
#include "esp32/rfrx_cap.h"
#include "esp32/rx_request.h"
#include "esp32/channel_hw.h"
#include "esp32/bb_clock.h"
#include "esp32/bg_control.h"

typedef struct {
    esp32_radio_bbpll_state bbpll;
    esp32_radio_cpu_state cpu;
    esp32_radio_pbus_state pbus;
    esp32_radio_rfpll_state rfpll;
    esp32_radio_bb_state bb;
    esp32_radio_pbus_program_state program;
    esp32_radio_coex_state coex;
    esp32_radio_rx_controls_state rx_controls;
    esp32_radio_rfrx_cap_state rx_cap;
    esp32_radio_rx_request_state rx_request;
    esp32_radio_hw_channel_collect_state channel_collect;
    esp32_radio_hw_channel_state hw_channel;
    esp32_radio_hw_channel_input channel_input;
    esp32_radio_bb_clock_state early_bb;
    esp32_radio_bg_control_state bg_control;
    uint32_t gain_table[ESP32_RADIO_RX_GAIN_WORDS];
    uint32_t bb_clock_saved, gain_control_saved;
    uint32_t last_agc_reg, last_agc_ctrl, last_bb_ref;
    unsigned gain_entries;
    uint8_t rc_code;
    uint8_t rx_outer_active;
    uint8_t init_stage;
    uint8_t active;
    int last_hw_error;
    int restore_error;
} fun_rf_rx_hw_ctx;

static inline int fun_rf_rx_esp32_rollback(fun_rf_rx_hw_ctx *ctx)
{
    int first_err = 0, r = 0;
    const unsigned polls = 10000u;
    esp32_radio_force_off(1);
    if (ctx->hw_channel.active) { r = esp32_radio_hw_channel_restore(&ctx->hw_channel, polls); if (r && !first_err) first_err = r; ctx->hw_channel.active = 0u; }
    if (ctx->channel_collect.active) { r = esp32_radio_hw_channel_collect_recover(&ctx->channel_collect, polls); if (r && !first_err) first_err = r; ctx->channel_collect.active = 0u; }
    esp32_radio_coex_restore(&ctx->coex);
    if (ctx->rx_request.active) { r = esp32_radio_rx_request_restore(&ctx->rx_request); if (r && !first_err) first_err = r; ctx->rx_request.active = 0u; }
    if (ctx->bg_control.active) { r = esp32_radio_bg_control_restore(&ctx->bg_control); if (r && !first_err) first_err = r; ctx->bg_control.active = 0u; }
    if (ctx->rx_controls.active) { r = esp32_radio_rx_controls_restore(&ctx->rx_controls, polls); if (r && !first_err) first_err = r; ctx->rx_controls.active = 0u; }
    if (ctx->rx_cap.active) { r = esp32_radio_rfrx_cap_restore(&ctx->rx_cap, polls); if (r && !first_err) first_err = r; ctx->rx_cap.active = 0u; }
    if (ctx->program.active) { r = esp32_radio_pbus_program_restore(&ctx->program); if (r && !first_err) first_err = r; ctx->program.active = 0u; }
    if (ctx->bb.active) { r = esp32_radio_bb_restore(&ctx->bb); if (r && !first_err) first_err = r; ctx->bb.active = 0u; }
    if (ctx->rfpll.active) { r = esp32_radio_rfpll_restore(&ctx->rfpll, polls); if (r && !first_err) first_err = r; ctx->rfpll.active = 0u; }
    if (ctx->pbus.active) { r = esp32_radio_pbus_restore(&ctx->pbus, polls); if (r && !first_err) first_err = r; ctx->pbus.active = 0u; }
    if (ctx->rx_outer_active) {
        ESP32_RADIO_WRITE(0x3ff450dcu, ctx->gain_control_saved);
        ESP32_RADIO_WRITE(0x3ff00024u, ctx->bb_clock_saved);
        ctx->rx_outer_active = 0u;
    }
    if (ctx->early_bb.active) { r = esp32_radio_bb_clock_restore(&ctx->early_bb); if (r && !first_err) first_err = r; ctx->early_bb.active = 0u; }
    if (ctx->cpu.active) { r = esp32_radio_cpu_restore(&ctx->cpu); if (r && !first_err) first_err = r; ctx->cpu.active = 0u; }
    if (ctx->bbpll.saved) { r = esp32_radio_bbpll_restore(&ctx->bbpll, polls); if (r && !first_err) first_err = r; ctx->bbpll.saved = 0u; }
    esp32_radio_power_off();
    ctx->restore_error = first_err;
    return first_err;
}

/* Update the active hardware-frequency slot with the freshly tuned RFPLL SDM,
 * VCO cap, correction, and LNA/VGA codes so live MAC RX keeps the new frequency. */
static inline int fun_rf_rx_esp32_sync_hw_channel(fun_rf_rx_hw_ctx *ctx, unsigned polls)
{
    int r = esp32_radio_hw_channel_collect_owned(&ctx->channel_collect, 6u,
                                                 ctx->rfpll.sdm, &ctx->channel_input, polls);
    if (r) return r;
    uint32_t words[3];
    uint8_t data[11];
    r = esp32_radio_hw_channel_pack(&ctx->channel_input, words, data);
    if (r) return r;
    for (unsigned i = 0; i < 3u; ++i) {
        unsigned index = (unsigned)ctx->hw_channel.frequency_index * 3u + i;
        esp32_radio_update(0x3ff4e0c4u, 255u, index);
        ESP32_RADIO_WRITE(0x3ff4e148u, words[i]);
        esp32_radio_update(0x3ff4e0c4u, 0x200u, 0x200u);
        esp32_radio_update(0x3ff4e0c4u, 0x200u, 0u);
        if (ESP32_RADIO_READ(0x3ff4e0c0u) != words[i]) return -4;
    }
    for (unsigned i = 0; i < 11u; ++i) {
        unsigned shift = (i & 3u) * 8u;
        esp32_radio_update(0x3ff4e130u + (i / 4u) * 4u, 255u << shift, (uint32_t)data[i] << shift);
    }
    esp32_radio_update(0x3ff4e0c4u, 255u, (unsigned)ctx->hw_channel.frequency_index << 1);
    return 0;
}

static inline int fun_rf_rx_esp32_init(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || ctx->active) return FUN_RF_RX_INVALID;
    for (unsigned i = 0; i < sizeof(*ctx); ++i) ((uint8_t *)ctx)[i] = 0u;
    const unsigned polls = 10000u;
    esp32_phy_sleep_state filters = {0};
    uint8_t regulator = 0u;
    int r;

    ctx->init_stage = 1u;
    r = esp32_radio_power_on() ? 0 : -1;
    if (!r) r = esp32_radio_bbpll_320(&ctx->bbpll, 40u, polls);
    if (!r) r = esp32_radio_cpu80_start(&ctx->cpu, 40u);
    if (r) goto fail;

    ctx->init_stage = 2u;
    esp32_radio_reset_digital();
    r = esp32_radio_precal(polls, &regulator);
    if (!r) r = esp32_radio_rc_calibrate(&filters, 0u, 95u, 195u, polls);
    if (r) goto fail;
    ctx->rc_code = filters.rc_dout;

    ctx->init_stage = 3u;
    r = esp32_radio_bb_clock_start(&ctx->early_bb);
    if (!r) r = esp32_radio_pbus_start(&ctx->pbus, polls);
    if (!r) r = esp32_radio_pbus_neutral_off(&ctx->pbus, polls);
    if (!r) r = esp32_radio_pbus_program_start(&ctx->program);
    if (!r) r = esp32_radio_bb_start(&ctx->bb);
    if (r) goto fail;

    ctx->init_stage = 4u;
    r = esp32_radio_rfpll_start(&ctx->rfpll, polls);
    if (!r) r = esp32_radio_rfpll_tune_mhz(&ctx->rfpll, 2437u, 40u, 0, polls);
    if (!r) r = esp32_radio_rfrx_cap_start(&ctx->rx_cap, polls);
    if (!r) r = esp32_radio_hw_channel_collect_owned(&ctx->channel_collect, 6u,
                                                     ctx->rfpll.sdm, &ctx->channel_input, polls);
    if (!r) r = esp32_radio_hw_channel_start(&ctx->hw_channel, &ctx->channel_input, polls);
    if (!r) r = esp32_radio_bg_control_start(&ctx->bg_control);
    if (r) goto fail;

    ctx->init_stage = 5u;
    esp32_radio_rx_gain_result gains = {0};
    r = esp32_radio_wifi_rx_gain_generate(ctx->gain_table, ESP32_RADIO_RX_GAIN_WORDS, 3u, &gains);
    if (!r) r = esp32_radio_rx_gain_install_neutral(ctx->gain_table, gains.words, gains.entries, 0u);
    if (r) goto fail;
    ctx->gain_entries = gains.entries;
    ctx->bb_clock_saved = ESP32_RADIO_READ(0x3ff00024u);
    ctx->gain_control_saved = ESP32_RADIO_READ(0x3ff450dcu);
    ctx->rx_outer_active = 1u;
    r = esp32_radio_rx_gain_enable_wifi(gains.last_index);
    if (!r) r = esp32_radio_rx_controls_start(&ctx->rx_controls, polls);
    if (!r) r = esp32_radio_rx_channel_reference(6u);
    if (!r) r = esp32_radio_coex_priority(&ctx->coex);
    if (!r) r = esp32_radio_rx_request_start(&ctx->rx_request);
    if (!r) {
        /* Seed PBUS RX-on and mid-ladder gain, then hand back to work mode
         * with automatic RX clocks (matching cold/main.c seeded RX bring-up). */
        esp32_radio_update(0x3ff460a0u, 0xc000u, 0xc000u);
        esp32_radio_update(0x3ff4609cu, 1u << 27, 0u);
        esp32_radio_update(0x3ff46094u, 1u, 1u);
        r = esp32_radio_pbus_rx_on(&ctx->pbus, 0u, polls);
        if (!r) {
            unsigned idx = 48u;
            unsigned code = (ctx->gain_table[idx / 2u] >> (16u * (idx & 1u))) & 65535u;
            r = esp32_radio_pbus_set_rxgain(&ctx->pbus, code, polls);
        }
        if (!r) r = esp32_radio_pbus_work_mode(&ctx->pbus, polls);
        if (!r) {
            esp32_radio_update(0x3ff460a0u, 0xc000u, 0u);
            esp32_radio_rx_watchdog_auto();
        }
    }
    if (r) goto fail;

    ctx->last_agc_reg = ESP32_RADIO_READ(0x3ff5c02cu);
    ctx->last_agc_ctrl = ESP32_RADIO_READ(0x3ff5c030u);
    ctx->last_bb_ref = ESP32_RADIO_READ(0x3ff5cc48u);
    ctx->active = 1u;
    return FUN_RF_RX_OK;

fail:
    ctx->last_hw_error = r;
    (void)fun_rf_rx_esp32_rollback(ctx);
    return FUN_RF_RX_IO;
}

static inline void fun_rf_rx_esp32_deinit(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return;
    (void)fun_rf_rx_esp32_rollback(ctx);
    ctx->active = 0u;
}

static inline int fun_rf_rx_esp32_set_freq_khz(void *vctx, uint32_t freq_khz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    const unsigned polls = 10000u;
    unsigned mhz = (unsigned)(freq_khz / 1000u);
    int offset = (int)(((freq_khz % 1000u) * 1024u + 500u) / 1000u);

    /* Pause HW frequency sequencer while retuning RFPLL and updating slot RAM. */
    esp32_radio_update(0x3ff4e0c4u, 0x02000000u, 0x02000000u);
    unsigned wait_p = polls;
    int r = esp32_radio_wait_clear(0x3ff4e168u, 0x80000000u, &wait_p);
    if (!r) r = esp32_radio_rfpll_tune_mhz(&ctx->rfpll, mhz, 40u, offset, polls);
    if (!r) {
        uint8_t actual[3] = {0};
        for (unsigned n = 0; n < 3u && !r; ++n) {
            r = esp32_analog_read(99, 0, (uint8_t)(3u + n), &actual[n], polls);
            if (!r && actual[n] != ctx->rfpll.sdm[n]) r = -4;
        }
    }
    if (!r) {
        uint8_t cap = 0u, lna = 0u, vga = 0u;
        r = esp32_analog_read(98, 1, 5, &cap, polls);
        if (!r) r = esp32_radio_rfrx_cap_values(cap, &lna, &vga);
        if (!r) r = esp32_analog_write(100, 0, 4, lna, polls);
        if (!r) r = esp32_analog_write(100, 0, 7, vga, polls);
        if (!r) { ctx->rx_cap.cap = cap; ctx->rx_cap.lna_code = lna; ctx->rx_cap.vga_code = vga; }
    }
    if (!r) r = fun_rf_rx_esp32_sync_hw_channel(ctx, polls);
    esp32_radio_update(0x3ff4e0c4u, 0x02000000u, 0u);
    wait_p = polls;
    if (!r) r = esp32_radio_wait_clear(0x3ff4e168u, 0x80000000u, &wait_p);
    if (r) {
        ctx->last_hw_error = r;
        return FUN_RF_RX_IO;
    }

    uint32_t coeff = (uint32_t)(((80ull << 23) * 1000ull) / (uint64_t)freq_khz);
    esp32_radio_update(0x3ff5cc48u, 0x00ffffffu, coeff & 0x00ffffffu);
    ctx->last_bb_ref = ESP32_RADIO_READ(0x3ff5cc48u);
    if ((ctx->last_bb_ref & 0x00ffffffu) != (coeff & 0x00ffffffu)) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_esp32_set_agc(void *vctx, uint8_t enabled)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (!enabled) {
        esp32_radio_update(0x3ff5c030u, 1u << 8, 0u);
        esp32_radio_update(0x3ff5c02cu, 1u << 23, 1u << 23);
        ctx->last_agc_ctrl = ESP32_RADIO_READ(0x3ff5c030u);
        ctx->last_agc_reg = ESP32_RADIO_READ(0x3ff5c02cu);
        if ((ctx->last_agc_ctrl & (1u << 8)) || !(ctx->last_agc_reg & (1u << 23))) {
            ctx->last_hw_error = -4;
            return FUN_RF_RX_IO;
        }
        return FUN_RF_RX_OK;
    }
    esp32_radio_update(0x3ff5c030u, 1u << 8, 0u);
    esp32_radio_update(0x3ff5c02cu, 0xff800000u, 0x32800000u);
    Delay_Us(2);
    esp32_radio_update(0x3ff5c02cu, 0xff800000u, 0x32000000u);
    ctx->last_agc_ctrl = ESP32_RADIO_READ(0x3ff5c030u);
    ctx->last_agc_reg = ESP32_RADIO_READ(0x3ff5c02cu);
    if ((ctx->last_agc_ctrl & (1u << 8)) || (ctx->last_agc_reg & (1u << 23))) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_esp32_set_gain(void *vctx, uint8_t gain)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (gain > 72u) return FUN_RF_RX_RANGE;
    uint32_t field = ((uint32_t)gain << 24) | (1u << 23);
    esp32_radio_update(0x3ff5c02cu, 0xff800000u, field);
    ctx->last_agc_reg = ESP32_RADIO_READ(0x3ff5c02cu);
    if ((ctx->last_agc_reg & 0xff800000u) != field) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_esp32_set_bw_mhz(void *vctx, uint8_t bw_mhz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (bw_mhz == 20u) return FUN_RF_RX_OK;
    if (bw_mhz == 40u) return FUN_RF_RX_UNSUPPORTED;
    return FUN_RF_RX_INVALID;
}

static inline int fun_rf_rx_hw_init(fun_rf_rx *rf, fun_rf_rx_hw_ctx *ctx)
{
    fun_rf_rx_caps caps = {0};
    int r = fun_rf_rx_target_caps(FUN_RF_RX_TARGET_ESP32, &caps);
    if (r) return r;
    const fun_rf_rx_ops ops = {
        fun_rf_rx_esp32_init, fun_rf_rx_esp32_deinit,
        fun_rf_rx_esp32_set_freq_khz, fun_rf_rx_esp32_set_gain,
        fun_rf_rx_esp32_set_bw_mhz, fun_rf_rx_esp32_set_agc
    };
    return fun_rf_rx_init(rf, &caps, &ops, ctx);
}

#elif defined(ESP32FUN_ESP32C6)

#ifndef FUN_MODERN_DELAY_US
#define FUN_MODERN_DELAY_US(us) Delay_Us(us)
#endif
#include "modern/c6_rf_rx.h"
#include "modern/mac_registers.h"

typedef fun_c6_rf_rx_ctx fun_rf_rx_hw_ctx;

static inline void fun_rf_rx_c6_delay_cb(unsigned us) { Delay_Us(us); }

static inline int fun_rf_rx_c6_rollback(fun_rf_rx_hw_ctx *ctx)
{
    int first_err = 0;
    const unsigned budget = 20000u;
    if (ctx->mac_owned) {
        int r = fun_c5_mac_quiesce(budget, fun_rf_rx_c6_delay_cb);
        if (r && !first_err) first_err = r;
        ctx->mac_owned = 0u;
    }
    if (ctx->clk.clocks_saved) {
        fun_c6_force_txrx_off(1);
        fun_c6_reg_update(0x600a7030u, 0u, 0x20000000u);
        fun_c6_reg_update(0x600a981cu, 2u, 0u);
        fun_c6_set_rxclk_en(0);
    }
    if (ctx->apm_saved) {
        FUN_MODERN_WRITE32(0x600990c4u, ctx->saved_hp_apm_ctrl);
        FUN_MODERN_WRITE32(0x600998c4u, ctx->saved_lp_apm0_ctrl);
        FUN_MODERN_WRITE32(0x600b38c4u, ctx->saved_lp_apm_ctrl);
        ctx->apm_saved = 0u;
    }
    if (ctx->tee.active) {
        int r = fun_c5_tee_masters_restore(&ctx->tee);
        if (r && !first_err) first_err = r;
    }
    fun_c6_clocks_restore(&ctx->clk, fun_rom_set_cpu_mhz);
    ctx->restore_error = first_err;
    return first_err;
}

static inline int fun_rf_rx_c6_init(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || ctx->active) return FUN_RF_RX_INVALID;
    for (unsigned i = 0; i < sizeof(*ctx); ++i) ((uint8_t *)ctx)[i] = 0u;

    int r = fun_c6_rf_rx_init_hw(ctx, fun_cpu_mhz(), fun_rom_set_cpu_mhz);
    if (r) goto fail;

    ctx->mac_owned = 1u;
    r = fun_c5_mac_reset(20000u);
    if (r) goto fail;

    ctx->active = 1u;
    return FUN_RF_RX_OK;

fail:
    ctx->last_hw_error = r;
    (void)fun_rf_rx_c6_rollback(ctx);
    return FUN_RF_RX_IO;
}

static inline void fun_rf_rx_c6_deinit(void *vctx)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return;
    (void)fun_rf_rx_c6_rollback(ctx);
    ctx->active = 0u;
}

static inline int fun_rf_rx_c6_set_freq_khz(void *vctx, uint32_t freq_khz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    int r = fun_c6_rfpll_tune_khz(ctx, freq_khz, 20000u);
    if (r) {
        ctx->last_hw_error = r;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c6_set_agc(void *vctx, uint8_t enabled)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (!enabled) {
        /* Force manual RX gain index in work mode via 0x600a702c bit23.
         * Keep 0x600a7030 bit29 clear so the baseband RX/ADC path stays live. */
        fun_c6_reg_update(0x600a7030u, 0x20000000u, 0u);
        fun_c6_reg_update(0x600a702cu, 0u, 0x00800000u);
        ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
        ctx->last_agc_ctrl = FUN_MODERN_READ32(0x600a7030u);
        if (!(ctx->last_agc_reg & 0x00800000u) || (ctx->last_agc_ctrl & 0x20000000u)) {
            ctx->last_hw_error = -4;
            return FUN_RF_RX_IO;
        }
        return FUN_RF_RX_OK;
    }
    fun_c6_reg_update(0x600a7030u, 0x20000000u, 0u);
    fun_c6_reg_update(0x600a702cu, 0xff000000u, 0x32000000u);
    fun_c6_reg_update(0x600a702cu, 0u, 0x00800000u);
    Delay_Us(2);
    fun_c6_reg_update(0x600a702cu, 0x00800000u, 0u);
    fun_c6_reg_update(0x600a7c28u, 0u, 2u);
    fun_c6_reg_update(0x600a7c28u, 2u, 0u);
    ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
    ctx->last_agc_ctrl = FUN_MODERN_READ32(0x600a7030u);
    if ((ctx->last_agc_reg & 0x00800000u) || (ctx->last_agc_ctrl & 0x20000000u)) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c6_set_gain(void *vctx, uint8_t gain)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (gain > 79u) return FUN_RF_RX_RANGE;
    uint32_t field = ((uint32_t)gain << 24) | 0x00800000u;
    fun_c6_reg_update(0x600a702cu, 0xff800000u, field);
    ctx->last_agc_reg = FUN_MODERN_READ32(0x600a702cu);
    if ((ctx->last_agc_reg & 0xff800000u) != field) {
        ctx->last_hw_error = -4;
        return FUN_RF_RX_IO;
    }
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_c6_set_bw_mhz(void *vctx, uint8_t bw_mhz)
{
    fun_rf_rx_hw_ctx *ctx = (fun_rf_rx_hw_ctx *)vctx;
    if (!ctx || !ctx->active) return FUN_RF_RX_STATE;
    if (bw_mhz == 20u) return FUN_RF_RX_OK;
    if (bw_mhz == 40u) return FUN_RF_RX_UNSUPPORTED;
    return FUN_RF_RX_INVALID;
}

static inline int fun_rf_rx_hw_init(fun_rf_rx *rf, fun_rf_rx_hw_ctx *ctx)
{
    fun_rf_rx_caps caps = {0};
    int r = fun_rf_rx_target_caps(FUN_RF_RX_TARGET_ESP32C6, &caps);
    if (r) return r;
    const fun_rf_rx_ops ops = {
        fun_rf_rx_c6_init, fun_rf_rx_c6_deinit,
        fun_rf_rx_c6_set_freq_khz, fun_rf_rx_c6_set_gain,
        fun_rf_rx_c6_set_bw_mhz, fun_rf_rx_c6_set_agc
    };
    return fun_rf_rx_init(rf, &caps, &ops, ctx);
}

#else
#error "fun_rf_rx_backend.h currently supports ESP32, ESP32-C3, ESP32-S3, ESP32-C5, and ESP32-C6"
#endif

#endif

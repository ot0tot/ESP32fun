/* SPDX-License-Identifier: MIT
 * Receive-only 2.4 GHz RF frontend & frequency-tuning contract.
 *
 * Header-only, opt-in, caller-owned storage, zero vendor radio archives.
 * Provides:
 * - Full 2.400-2.484 GHz ISM frequency validation (kHz resolution) plus
 *   Wi-Fi (1..14) and BLE (0..39) channel-to-kHz mapping helpers.
 * - Fixed-point RFPLL SDM coordinate calculators matching the source backends
 *   for legacy/Xtensa (ESP32-C3 / ESP32-S3) and modern (ESP32-C5) synthesizers.
 * - Target capability descriptors and a validated receive-only RF control
 *   state machine (manual gain bounds, explicit AGC lockout, bandwidth mask,
 *   retune/gain/bandwidth accounting).
 *
 * Physical RF sensitivity, carrier-offset repeatability, and frequency-step
 * settling times need independent measurements. Capability
 * records set hardware_validated = 0 accordingly.
 */
#ifndef FUN_RF_RX_H
#define FUN_RF_RX_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_RF_RX_MIN_FREQ_KHZ 2400000u
#define FUN_RF_RX_MAX_FREQ_KHZ 2484000u

enum {
    FUN_RF_RX_OK = 0,
    FUN_RF_RX_INVALID = -1,
    FUN_RF_RX_STATE = -2,
    FUN_RF_RX_UNSUPPORTED = -3,
    FUN_RF_RX_RANGE = -4,
    FUN_RF_RX_IO = -5
};

enum {
    FUN_RF_RX_TARGET_ESP32C3 = 1,
    FUN_RF_RX_TARGET_ESP32S3 = 2,
    FUN_RF_RX_TARGET_ESP32C5 = 3,
    FUN_RF_RX_TARGET_ESP32C6 = 4,
    FUN_RF_RX_TARGET_ESP32   = 5
};

enum {
    FUN_RF_RX_BW_20MHZ = 1u << 0,
    FUN_RF_RX_BW_40MHZ = 1u << 1
};

typedef struct {
    uint8_t target;
    uint8_t xtal_mhz;
    uint8_t gain_max;
    uint8_t bw_mask;
    uint32_t min_freq_khz;
    uint32_t max_freq_khz;
    uint8_t iq_capture_supported;
    uint8_t hardware_validated; /* 0 until characterized on target silicon */
} fun_rf_rx_caps;

typedef struct {
    int (*init)(void *ctx);
    void (*deinit)(void *ctx);
    int (*set_freq_khz)(void *ctx, uint32_t freq_khz);
    int (*set_gain)(void *ctx, uint8_t gain);
    int (*set_bw_mhz)(void *ctx, uint8_t bw_mhz);
    int (*set_agc)(void *ctx, uint8_t enabled);
} fun_rf_rx_ops;

typedef struct {
    fun_rf_rx_caps caps;
    fun_rf_rx_ops ops;
    void *ctx;
    uint32_t freq_khz;
    uint8_t gain;
    uint8_t bw_mhz;
    uint8_t agc_enabled;
    uint8_t active;
    uint32_t retunes;
    uint32_t gain_updates;
    uint32_t bw_updates;
    int last_error;
} fun_rf_rx;

/* ---- Target capability descriptors ------------------------------------- */

static inline int fun_rf_rx_target_caps(unsigned target, fun_rf_rx_caps *out)
{
    if (!out) return FUN_RF_RX_INVALID;
    switch (target) {
    case FUN_RF_RX_TARGET_ESP32C3:
        *out = (fun_rf_rx_caps){
            FUN_RF_RX_TARGET_ESP32C3, 40u, 79u,
            FUN_RF_RX_BW_20MHZ | FUN_RF_RX_BW_40MHZ,
            FUN_RF_RX_MIN_FREQ_KHZ, FUN_RF_RX_MAX_FREQ_KHZ, 1u, 0u
        };
        return FUN_RF_RX_OK;
    case FUN_RF_RX_TARGET_ESP32S3:
        *out = (fun_rf_rx_caps){
            FUN_RF_RX_TARGET_ESP32S3, 40u, 82u,
            FUN_RF_RX_BW_20MHZ | FUN_RF_RX_BW_40MHZ,
            FUN_RF_RX_MIN_FREQ_KHZ, FUN_RF_RX_MAX_FREQ_KHZ, 1u, 0u
        };
        return FUN_RF_RX_OK;
    case FUN_RF_RX_TARGET_ESP32C5:
        *out = (fun_rf_rx_caps){
            FUN_RF_RX_TARGET_ESP32C5, 48u, 83u,
            FUN_RF_RX_BW_20MHZ | FUN_RF_RX_BW_40MHZ,
            FUN_RF_RX_MIN_FREQ_KHZ, FUN_RF_RX_MAX_FREQ_KHZ, 1u, 0u
        };
        return FUN_RF_RX_OK;
    case FUN_RF_RX_TARGET_ESP32C6:
        *out = (fun_rf_rx_caps){
            FUN_RF_RX_TARGET_ESP32C6, 40u, 79u,
            FUN_RF_RX_BW_20MHZ,
            FUN_RF_RX_MIN_FREQ_KHZ, FUN_RF_RX_MAX_FREQ_KHZ, 1u, 0u
        };
        return FUN_RF_RX_OK;
    case FUN_RF_RX_TARGET_ESP32:
        *out = (fun_rf_rx_caps){
            FUN_RF_RX_TARGET_ESP32, 40u, 72u,
            FUN_RF_RX_BW_20MHZ | FUN_RF_RX_BW_40MHZ,
            FUN_RF_RX_MIN_FREQ_KHZ, FUN_RF_RX_MAX_FREQ_KHZ, 1u, 0u
        };
        return FUN_RF_RX_OK;
    default:
        return FUN_RF_RX_UNSUPPORTED;
    }
}

/* ---- Frequency & channel conversion helpers ---------------------------- */

static inline uint32_t fun_rf_rx_wifi_channel_khz(unsigned channel)
{
    if (channel >= 1u && channel <= 13u) return 2407000u + channel * 5000u;
    if (channel == 14u) return 2484000u;
    return 0u;
}

static inline uint32_t fun_rf_rx_ble_channel_khz(unsigned channel)
{
    if (channel <= 10u) return 2404000u + channel * 2000u;
    if (channel <= 36u) return 2428000u + (channel - 11u) * 2000u;
    if (channel == 37u) return 2402000u;
    if (channel == 38u) return 2426000u;
    if (channel == 39u) return 2480000u;
    return 0u;
}

/* Legacy / Xtensa RFPLL (ESP32-C3 / ESP32-S3): converts a 2.4 GHz ISM
 * frequency in kHz (2400000..2484000) and reference crystal (26/32/40/48 MHz)
 * into the three SDM bytes. Matches fun_radio_rfpll_sdm() bit-for-bit. */
static inline int fun_rf_rx_sdm_legacy(uint32_t freq_khz, unsigned crystal_mhz,
                                       uint8_t out[3])
{
    if (!out || freq_khz < FUN_RF_RX_MIN_FREQ_KHZ || freq_khz > FUN_RF_RX_MAX_FREQ_KHZ ||
        (crystal_mhz != 26u && crystal_mhz != 32u && crystal_mhz != 40u && crystal_mhz != 48u))
        return FUN_RF_RX_INVALID;
    uint64_t denominator = 3000ull * crystal_mhz;
    uint64_t scaled = 4ull * freq_khz;
    if (scaled < 32ull * denominator) return FUN_RF_RX_RANGE;
    uint64_t remainder = scaled - 32ull * denominator;
    for (unsigned i = 0; i < 3u; ++i) {
        uint64_t digit = remainder / denominator;
        if (digit > 255ull) return FUN_RF_RX_RANGE;
        out[i] = (uint8_t)digit;
        remainder = (remainder - digit * denominator) * 256ull;
    }
    return FUN_RF_RX_OK;
}

/* Modern RFPLL (ESP32-C5): converts a 2.4 GHz ISM frequency in kHz
 * (2400000..2484000) and reference crystal (26/32/40/48 MHz) into the 32-bit
 * SDM coordinate word. Matches fun_modern_c5_pll_word() bit-for-bit. */
static inline int fun_rf_rx_sdm_c5(uint32_t freq_khz, unsigned crystal_mhz,
                                   uint32_t *word)
{
    if (!word || freq_khz < FUN_RF_RX_MIN_FREQ_KHZ || freq_khz > FUN_RF_RX_MAX_FREQ_KHZ ||
        (crystal_mhz != 26u && crystal_mhz != 32u && crystal_mhz != 40u && crystal_mhz != 48u))
        return FUN_RF_RX_INVALID;
    uint32_t mhz = freq_khz / 1000u;
    int64_t offset_khz = (int64_t)(freq_khz % 1000u);
    int64_t offset = offset_khz * 262144 / 1000;
    uint32_t coordinate = (uint32_t)((int64_t)mhz * 262144 + offset);
    uint64_t divided = (uint64_t)coordinate * 3u / crystal_mhz;
    *word = (uint32_t)(divided - 0x01000000u);
    return FUN_RF_RX_OK;
}

/* Modern RFPLL (ESP32-C6): converts a 2.4 GHz ISM frequency in kHz
 * (2400000..2484000) and reference crystal (26/32/40/48 MHz) into the 27-bit
 * SDM coordinate word written to analog block 0x63 regs 3..6. */
static inline int fun_rf_rx_sdm_c6(uint32_t freq_khz, unsigned crystal_mhz,
                                   uint32_t *word)
{
    if (!word || freq_khz < FUN_RF_RX_MIN_FREQ_KHZ || freq_khz > FUN_RF_RX_MAX_FREQ_KHZ ||
        (crystal_mhz != 26u && crystal_mhz != 32u && crystal_mhz != 40u && crystal_mhz != 48u))
        return FUN_RF_RX_INVALID;
    uint32_t mhz = freq_khz / 1000u;
    int64_t offset_khz = (int64_t)(freq_khz % 1000u);
    uint64_t scaled = ((uint64_t)mhz << 20) + (uint64_t)((offset_khz << 20) / 1000);
    uint64_t divided = scaled / (3ull * (uint64_t)crystal_mhz);
    *word = (uint32_t)(divided - 0x01000000ull);
    return FUN_RF_RX_OK;
}

/* ---- Receive-only frontend state machine ------------------------------- */

static inline int fun_rf_rx_init(fun_rf_rx *rf, const fun_rf_rx_caps *caps,
                                 const fun_rf_rx_ops *ops, void *ctx)
{
    if (!rf || !caps || !ops || !ops->init || !ops->deinit ||
        !ops->set_freq_khz || !ops->set_gain || !ops->set_bw_mhz || !ops->set_agc)
        return FUN_RF_RX_INVALID;
    if (!caps->bw_mask || caps->min_freq_khz < FUN_RF_RX_MIN_FREQ_KHZ ||
        caps->max_freq_khz > FUN_RF_RX_MAX_FREQ_KHZ || caps->min_freq_khz > caps->max_freq_khz)
        return FUN_RF_RX_INVALID;
    *rf = (fun_rf_rx){0};
    rf->caps = *caps;
    rf->ops = *ops;
    rf->ctx = ctx;
    int r = rf->ops.init(rf->ctx);
    if (r) {
        rf->last_error = r;
        return r < 0 ? r : FUN_RF_RX_IO;
    }
    rf->active = 1u;
    rf->bw_mhz = (caps->bw_mask & FUN_RF_RX_BW_20MHZ) ? 20u : 40u;
    rf->agc_enabled = 1u;
    return FUN_RF_RX_OK;
}

static inline void fun_rf_rx_deinit(fun_rf_rx *rf)
{
    if (!rf || !rf->active) return;
    if (rf->ops.deinit) rf->ops.deinit(rf->ctx);
    rf->active = 0u;
}

static inline int fun_rf_rx_set_freq_khz(fun_rf_rx *rf, uint32_t freq_khz)
{
    if (!rf || !rf->active) return FUN_RF_RX_STATE;
    if (freq_khz < rf->caps.min_freq_khz || freq_khz > rf->caps.max_freq_khz)
        return FUN_RF_RX_RANGE;
    int r = rf->ops.set_freq_khz(rf->ctx, freq_khz);
    if (r) {
        rf->last_error = r;
        return r < 0 ? r : FUN_RF_RX_IO;
    }
    rf->freq_khz = freq_khz;
    ++rf->retunes;
    return FUN_RF_RX_OK;
}

/* Setting a manual RX gain explicitly disables AGC first (when AGC is active)
 * so gain does not drift during SDR/RSSI capture. */
static inline int fun_rf_rx_set_manual_gain(fun_rf_rx *rf, uint8_t gain)
{
    if (!rf || !rf->active) return FUN_RF_RX_STATE;
    if (gain > rf->caps.gain_max) return FUN_RF_RX_RANGE;
    if (rf->agc_enabled) {
        int ar = rf->ops.set_agc(rf->ctx, 0u);
        if (ar) {
            rf->last_error = ar;
            return ar < 0 ? ar : FUN_RF_RX_IO;
        }
        rf->agc_enabled = 0u;
    }
    int r = rf->ops.set_gain(rf->ctx, gain);
    if (r) {
        rf->last_error = r;
        return r < 0 ? r : FUN_RF_RX_IO;
    }
    rf->gain = gain;
    ++rf->gain_updates;
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_set_agc(fun_rf_rx *rf, uint8_t enabled)
{
    if (!rf || !rf->active) return FUN_RF_RX_STATE;
    if (enabled > 1u) return FUN_RF_RX_INVALID;
    int r = rf->ops.set_agc(rf->ctx, enabled);
    if (r) {
        rf->last_error = r;
        return r < 0 ? r : FUN_RF_RX_IO;
    }
    rf->agc_enabled = enabled;
    return FUN_RF_RX_OK;
}

static inline int fun_rf_rx_set_bw_mhz(fun_rf_rx *rf, uint8_t bw_mhz)
{
    if (!rf || !rf->active) return FUN_RF_RX_STATE;
    uint8_t bit = (bw_mhz == 20u) ? FUN_RF_RX_BW_20MHZ :
                  (bw_mhz == 40u) ? FUN_RF_RX_BW_40MHZ : 0u;
    if (!bit) return FUN_RF_RX_INVALID;
    if (!(rf->caps.bw_mask & bit)) return FUN_RF_RX_UNSUPPORTED;
    int r = rf->ops.set_bw_mhz(rf->ctx, bw_mhz);
    if (r) {
        rf->last_error = r;
        return r < 0 ? r : FUN_RF_RX_IO;
    }
    rf->bw_mhz = bw_mhz;
    ++rf->bw_updates;
    return FUN_RF_RX_OK;
}

#ifdef __cplusplus
}
#endif
#endif

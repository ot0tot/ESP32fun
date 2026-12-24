/* SPDX-License-Identifier: MIT */
#ifndef FUN_SDR_TX_H
#define FUN_SDR_TX_H

/* Bounded playback of packed I/Q words from iq.h. The rate is in complex
 * samples per second. A zero interval requests one full pass. No implicit
 * resampling or fallback between hardware and software playback. */
#if defined(ESP32FUN_ESP32C5)
#include "c5_tx.h"
#define FUN_SDR_TX_RATE 80000000u
#else
#include "tx_backend.h"
#endif

static inline int fun_sdr_transmit(const fun_rf_rx *rf, const uint32_t *words,
                                   unsigned count, unsigned rate_hz, unsigned repeat_us)
{
#if defined(ESP32FUN_ESP32C5)
    if (rate_hz != 40000000u && rate_hz != 80000000u) return FUN_RF_RX_INVALID;
    const fun_sdr_playback cfg = {rate_hz / 1000000u, repeat_us, FUN_SDR_FILTER_KEEP, 0};
    return fun_sdr_c5_play(rf, &cfg, words, count);
#else
    return fun_sdr_tx_run(rf, words, count, rate_hz, repeat_us, 0);
#endif
}

#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32C6)
/* Independent of the software sample clock. Use raw ten-bit step and
 * eight-bit level fields. Step zero selects a carrier. */
static inline int fun_sdr_oscillator(const fun_rf_rx *rf, unsigned step,
                                     unsigned level, unsigned duration_us)
{
    if (step > 1023u || !level || level > 255u || !duration_us)
        return FUN_RF_RX_INVALID;
    return fun_sdr_tx_run(rf, 0, 0, 0, duration_us, (1u << 18) | (level << 10) | step);
}
#endif
#endif

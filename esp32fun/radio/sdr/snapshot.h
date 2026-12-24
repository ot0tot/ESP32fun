/* SPDX-License-Identifier: GPL-3.0-only
 * Adapted register sequences from ESPARGOS/esp-sdr
 * e74f2a470972ec163c247f1fe88d32e08579242a.
 * Original target opening comments retained:
 * ESP32-C3 burst SDR over native USB Serial/JTAG and UART0.
 * ESP32-S3 burst SDR over native USB Serial/JTAG and UART0.
 * Shared ESP32-C5/C6/C61 burst receiver. Chip differences: target-selected chip.h.
 * Original ring module opening comment:
 * Continuous RF capture: S3/C6/C61 bank rotation.
 * Modified: ESP32fun frontend and bounded CPU-bank ownership experiments.
 * C3/S3 qualification uses optional native Wi-Fi/RTOS/heap initialization.
 */
// Adapted from ESPARGOS/esp-sdr ac627b0b7cb1b31da6e41e08ee38e9ae9e21863e,
// main/targets/esp32c3/receiver.c. Original individual header:
/* ESP32-C3 burst SDR over native USB Serial/JTAG and UART0. */
/* Modified for a single source-only capture. See licenses/GPL-3.0-only.txt. */
// SPDX-License-Identifier: GPL-3.0-only
// Adapted 2026 for ESP32fun from ESPARGOS/esp-sdr,
// ac627b0b7cb1b31da6e41e08ee38e9ae9e21863e, main/targets/esp32/receiver.c.
// Upstream individual header is retained verbatim below:
/* Original ESP32 RX-only backend for the ESP-SDR burst protocol.
 * Register sequence derived from ESP-IDF's ESP32 librftest.a: adctrig/mac_init.
 */
// Modified for bounded ESP32fun capture with a dedicated linker layout.
#ifndef FUN_SDR_SNAPSHOT_H
#define FUN_SDR_SNAPSHOT_H
#include "../fun_rf_rx.h"
#ifndef FUN_SDR_MODEL
#include "esp32fun.h"
#include "../fun_rf_rx_backend.h"
#define FUN_SDR_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SDR_WRITE(a,v) (FUN_SDR_READ(a) = (v))
#if FUN_ARCH_XTENSA
#define FUN_SDR_FENCE() __asm__ volatile("memw" ::: "memory")
#else
#define FUN_SDR_FENCE() __asm__ volatile("fence iorw,iorw" ::: "memory")
#endif
#endif

#if defined(ESP32FUN_ESP32)
#if !defined(FUN_SDR_MODEL) && !FUN_SDR_RESERVED
#error "Classic ESP32 capture requires the --sdr linker layout"
#endif
#define FUN_SDR_RX_TARGET FUN_RF_RX_TARGET_ESP32
#define FUN_SDR_CAPTURE_BASE 0x3ffe8000u
#define FUN_SDR_OWNER 0x3ff000a8u
#define FUN_SDR_GRANT (3u << 5)
#elif defined(ESP32FUN_ESP32C3)
#define FUN_SDR_RX_TARGET FUN_RF_RX_TARGET_ESP32C3
#define FUN_SDR_CAPTURE_BASE 0x3fcb0000u
#define FUN_SDR_OWNER 0x600c1020u
#define FUN_SDR_GRANT 10u
#elif defined(ESP32FUN_ESP32S3)
#define FUN_SDR_RX_TARGET FUN_RF_RX_TARGET_ESP32S3
#define FUN_SDR_CAPTURE_BASE 0x3fcb0000u
#define FUN_SDR_OWNER 0x600c101cu
#define FUN_SDR_GRANT 1u
#elif defined(ESP32FUN_ESP32C6)
#define FUN_SDR_RX_TARGET FUN_RF_RX_TARGET_ESP32C6
#define FUN_SDR_CAPTURE_BASE 0x40820000u
#define FUN_SDR_OWNER 0x60095004u
#define FUN_SDR_GRANT 0x200u
#else
#error "This snapshot driver requires ESP32, C3, S3 or C6"
#endif

#if defined(ESP32FUN_ESP32)
#define FUN_SDR_ADC 0x60033d90u
#define FUN_SDR_CFG 0x60033dc4u
#define FUN_SDR_MASK FUN_SDR_GRANT
#elif defined(ESP32FUN_ESP32C6)
#define FUN_SDR_ADC 0x600a9004u
#define FUN_SDR_CFG 0x600a9014u
#define FUN_SDR_MASK 0x10f00u
#else
#define FUN_SDR_ADC 0x60033d5cu
#define FUN_SDR_CFG 0x60033d90u
#define FUN_SDR_MASK 15u
#endif
#define FUN_SDR_INDEX (FUN_SDR_ADC + 4u)

/* The ADC writes into the dedicated bank. Copy only after returning the
 * entire bank to the CPU. Caller buffers must be outside the aperture.
 * Classic ESP32 and C3 use the finite trigger. S3/C6 stop a live writer after a short
 * prefix and reject timeouts and unwritten words. */
static inline int fun_sdr_snapshot(const fun_rf_rx *rf, uint32_t *dst, unsigned count)
{
    if (!rf || !rf->active || rf->caps.target != FUN_SDR_RX_TARGET ||
        !rf->freq_khz || rf->last_error) return FUN_RF_RX_STATE;
    if (!dst || !count || count > 8192u || ((uintptr_t)dst & 3u) ||
        (uintptr_t)dst > UINTPTR_MAX - 4u * count)
        return FUN_RF_RX_INVALID;
    if ((uintptr_t)dst < FUN_SDR_CAPTURE_BASE + 65536u &&
        (uintptr_t)dst + 4u * count > FUN_SDR_CAPTURE_BASE) return FUN_RF_RX_INVALID;
    const uint32_t saved = FUN_SDR_READ(FUN_SDR_OWNER);
    const uint32_t adc = FUN_SDR_READ(FUN_SDR_ADC);
    const uint32_t cfg = FUN_SDR_READ(FUN_SDR_CFG);
    if ((saved & FUN_SDR_MASK) || (adc & 0x80000000u)) return FUN_RF_RX_STATE;
    const uint32_t marker = 0xa5a0055au;
    unsigned first = 0;
    int rc = FUN_RF_RX_IO;
    for (unsigned k = 0; k < 16384; ++k)
        FUN_SDR_WRITE(FUN_SDR_CAPTURE_BASE + 4u*k, marker);
#if defined(ESP32FUN_ESP32C6)
    const uint32_t clocks[] = {0x600a9804u, 0x600a9814u, 0x600a980cu, 0x600a20b4u};
    uint32_t old[4];
    for (unsigned n = 0; n < 4; ++n) old[n] = FUN_SDR_READ(clocks[n]);
    uint32_t index = FUN_SDR_READ(FUN_SDR_INDEX);
    FUN_SDR_WRITE(clocks[0], ~0u);
    FUN_SDR_WRITE(clocks[1], 0x7ffffu);
    FUN_SDR_WRITE(clocks[2], ~0u);
    FUN_SDR_WRITE(clocks[3], old[3] & ~1u);
    FUN_SDR_WRITE(FUN_SDR_INDEX, index | 0x78000u);
#endif
#if defined(ESP32FUN_ESP32)
    FUN_SDR_WRITE(FUN_SDR_CFG, 0x03020100u);
#else
    FUN_SDR_WRITE(FUN_SDR_CFG, 0x000c2040u);
#endif
    FUN_SDR_FENCE();
    FUN_SDR_WRITE(FUN_SDR_OWNER, saved | FUN_SDR_GRANT);
    FUN_SDR_FENCE();
    if ((FUN_SDR_READ(FUN_SDR_OWNER) & FUN_SDR_MASK) == FUN_SDR_GRANT) {
#if defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32)
        uint32_t ctrl = 0x80000000u | count;
#if defined(ESP32FUN_ESP32)
        ctrl |= 1u << 16;
#endif
        FUN_SDR_WRITE(FUN_SDR_ADC, 0);
        FUN_SDR_WRITE(FUN_SDR_ADC, ctrl);
        FUN_SDR_WRITE(FUN_SDR_ADC, ctrl | (1u << 19));
        FUN_SDR_WRITE(FUN_SDR_ADC, ctrl);
        for (unsigned n = 0; n < 2000; ++n) {
            if (FUN_SDR_READ(FUN_SDR_ADC) & (1u << 18)) { rc = 0; break; }
            Delay_Us(1);
        }
#if defined(ESP32FUN_ESP32)
        if ((FUN_SDR_READ(FUN_SDR_INDEX) & 0x7fffu) != count) rc = FUN_RF_RX_IO;
#endif
#else
        const uint32_t ctrl = 16384u | (1u << 17);
        FUN_SDR_WRITE(FUN_SDR_ADC, ctrl | (1u << 18));
        FUN_SDR_WRITE(FUN_SDR_ADC, ctrl);
        FUN_SDR_WRITE(FUN_SDR_ADC, ctrl | (1u << 31));
        first = FUN_SDR_READ(FUN_SDR_INDEX) & 16383u;
        /* Start beyond any samples still in the ADC pipeline. */
        first = (first + 128u) & 16383u;
        for (unsigned n = 0; n < 2000; ++n) {
            unsigned advanced = (FUN_SDR_READ(FUN_SDR_INDEX) - first) & 16383u;
            if (advanced >= count + 64u && advanced < 12288u) { rc = 0; break; }
            Delay_Us(1);
        }
#endif
    }
    FUN_SDR_WRITE(FUN_SDR_ADC, 0);
    FUN_SDR_FENCE();
    Delay_Us(10);
    FUN_SDR_WRITE(FUN_SDR_OWNER, saved);
    FUN_SDR_WRITE(FUN_SDR_CFG, cfg);
#if defined(ESP32FUN_ESP32C6)
    FUN_SDR_WRITE(FUN_SDR_INDEX, index);
    for (unsigned n = 4; n-- > 0;) FUN_SDR_WRITE(clocks[n], old[n]);
#endif
    FUN_SDR_WRITE(FUN_SDR_ADC, adc & ~(1u << 18));
    FUN_SDR_FENCE();
    if (rc || FUN_SDR_READ(FUN_SDR_OWNER) != saved ||
        (FUN_SDR_READ(FUN_SDR_ADC) & 0x80000000u)) return FUN_RF_RX_IO;
    for (unsigned n = 0; n < count; ++n) {
        uint32_t x = FUN_SDR_READ(FUN_SDR_CAPTURE_BASE + 4u*((first+n) & 16383u));
        if (x == marker) return FUN_RF_RX_IO;
        dst[n] = x;
    }
#if defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32)
    if (FUN_SDR_READ(FUN_SDR_CAPTURE_BASE + 4u*count) != marker) return FUN_RF_RX_IO;
#endif
    return 0;
}
#endif

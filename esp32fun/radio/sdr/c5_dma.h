/* SPDX-License-Identifier: GPL-3.0-only
 * RF ungating adapted from C5VRX main/rf.c at
 * a165e19db47ebd49051217d7c968a1b8220c20fb.
 * Modified: receive-only 2437 MHz, native PARLIO driver, bounded diagnostics,
 * complete RF register restoration and no IDF application dependencies.
 */
/**
 * rf.c - ESP32-C5 Wi-Fi/PHY receive-only frontend initialization.
 *
 * Configures the RF frontend to receive at 5865 MHz (channel 173) / BW40
 * and routes MODEM_DIAG Q4/I4 to the PARLIO RX GPIO pins.
 *
 * Reference: Seamless Golden 16K (proven best live build).
 * Derived from C5VRX-2 wifi5.c -- stripped of all research/debug baggage.
 *
 * IMPORTANT: BW40 failure returns an error. NO BW20 fallback.
 */
/**
 * video.c - Realtime MODEM_DIAG -> PARLIO RX -> 32K ring -> Phase5 TX -> DAC.
 *
 * Implements the complete production datapath for C5VRX-3:
 *
 *   MODEM_DIAG full Q4/I4 @ 40 MS/s
 *     -> PARLIO RX POS edge @ 40 MHz
 *     -> 32 KiB cyclic raw DMA ring (HP SRAM)
 *     -> PARLIO TX + selectable Golden Phase5 / Trajectory v2 BitScrambler
 *     -> [D,D] CVBS @ 20 MS/s unique / 40 MHz DAC clock
 *     -> configured 6-bit or experimental 8-bit resistor DAC
 *
 * Reference: Seamless Golden 16K (build-golden-notel) -- proven best live build.
 *
 * Fixed production constants (NOT configurable at runtime):
 *   IQ rate:        40 MHz
 *   DAC rate:       40 MHz physical ([D,D] = 20 MS/s unique CVBS)
 *   Ring:           32768 bytes (HP SRAM, DMA-aligned)
 *   Pedestal:       20   (hardcoded in FM LUT)
 *   Gain:           2    (hardcoded in FM LUT)
 *   Polarity:       current-minus-previous (hardcoded in FM LUT)
 *   RX sample edge: POS
 *   TX shift edge:  NEG
 *   BS EOF:         downstream (PARLIO TX loop never generates downstream EOF)
 *   BS tail:        0 bytes
 *
 * DMA owns sample pacing; tasks handle AGC, buttons and console commands.
 */
// SPDX-License-Identifier: GPL-3.0-only
// Native PARLIO adapter for the C5VRX MODEM_DIAG receive path. No IDF driver.
/*
 * SPDX-FileCopyrightText: 2023-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
// Divider encoding follows Espressif's C5 parlio_ll_rx_set_clock_div.
/* ESP32fun source-only driver for XIAO ESP32-C5, adapted for a smaller
 * bounded ring. Original notices are retained above the implementation. */
#ifndef FUN_SDR_C5_DMA_H
#define FUN_SDR_C5_DMA_H
#include "../fun_rf_rx.h"
#ifndef FUN_SDR_MODEL
#ifndef ESP32FUN_ESP32C5
#error "The PARLIO capture path requires ESP32-C5"
#endif
#include "esp32fun.h"
#include "../fun_rf_rx_backend.h"
#ifndef FUN_SDR_READ
#define FUN_SDR_READ(a) FUN_MODERN_READ32(a)
#define FUN_SDR_WRITE(a,v) FUN_MODERN_WRITE32(a,v)
#define FUN_SDR_FENCE() __asm__ volatile("fence iorw,iorw" ::: "memory")
#endif
#endif

/* This path drives GPIO1,0,25,7,23,24,8,9. UART0 stays free. The caller
 * must explicitly grant all eight disconnected pads. No logging while live. */
#define FUN_SDR_C5_PADS 0x03800383u
#define FUN_SDR_C5_BLOCK 1024u
#define FUN_SDR_C5_BLOCKS 8u
typedef struct {
    volatile uint8_t samples[FUN_SDR_C5_BLOCKS][FUN_SDR_C5_BLOCK];
    volatile uint32_t desc[FUN_SDR_C5_BLOCKS][3];
    unsigned first, valid;
} __attribute__((aligned(64))) fun_sdr_c5_ring;

static inline int fun_sdr_c5_dma_index(uint32_t base, uint32_t addr)
{
    uint32_t offset = addr - base;
    if (offset >= FUN_SDR_C5_BLOCKS * 12u || offset % 12u) return -1;
    return (int)(offset / 12u);
}

/* Return the last four complete blocks in time order, after DMA has
 * stopped. Each byte holds I[9:6] above Q[9:6]. */
static inline const volatile uint8_t *fun_sdr_c5_block(const fun_sdr_c5_ring *ring,
                                                        unsigned n)
{
    if (!ring || n >= ring->valid || n >= 4u) return 0;
    return ring->samples[(ring->first + n) & 7u];
}

static inline int fun_sdr_c5_capture(const fun_rf_rx *rf, fun_sdr_c5_ring *ring,
                                     uint32_t granted_pads, unsigned turns)
{
    if (!ring || ((uintptr_t)ring & 63u)) return FUN_RF_RX_INVALID;
    ring->valid = 0;
    if (granted_pads != FUN_SDR_C5_PADS || !turns || turns > 1000u)
        return FUN_RF_RX_INVALID;
    if (!rf || !rf->active || rf->caps.target != FUN_RF_RX_TARGET_ESP32C5 ||
        !rf->freq_khz || rf->last_error) return FUN_RF_RX_STATE;
#ifndef FUN_SDR_MODEL
    if ((uintptr_t)ring < 0x40810000u || (uintptr_t)ring > 0x40820000u - sizeof(*ring))
        return FUN_RF_RX_RANGE;
#endif
    const uint32_t dma = 0x60080000u, par = 0x60015000u, gpio = 0x60091000u;
    const uint32_t pcr = 0x60096000u;
    static const uint8_t pin[] = {1,0,25,7,23,24,8,9};
    static const uint8_t lane[] = {6,7,8,9,16,17,18,19};
    static const uint32_t modem[] = {
        0x60095004,0x600a08cc,0x600a70b8,0x600a9c04,0x600a0800,
        0x600a20b4,0x600a9018,0x600a9008,0x600a9004
    };
    static const uint16_t gdma_regs[] = {0x64,0x70,0x74,0xa0,0x3ac};
    static const uint8_t par_regs[] = {0,4,8,0x44};
    uint32_t old[9], mux[8], output[8], input[8], d[5], p[4];
    uint32_t enabled = FUN_SDR_READ(gpio + 0x34);
    uint32_t pc = FUN_SDR_READ(pcr + 0xac), rx = FUN_SDR_READ(pcr + 0xb0);
    uint32_t dc = FUN_SDR_READ(pcr + 0xc0);
    for (unsigned n = 0; n < 9; ++n) old[n] = FUN_SDR_READ(modem[n]);
    if ((old[0] & 0x10f00u) || ((old[8] | FUN_SDR_READ(0x600a900cu)) & 0x80000000u) ||
        (rx & (1u << 18))) return FUN_RF_RX_STATE;
    FUN_SDR_WRITE(pcr + 0xac, (pc & ~2u) | 1u);
    FUN_SDR_WRITE(pcr + 0xc0, (dc & ~2u) | 1u);
    int result = FUN_RF_RX_STATE;
    unsigned last = 0, steps = 0;
    uint32_t base = (uint32_t)(uintptr_t)&ring->desc[0][0];
    if (!(FUN_SDR_READ(dma + 0x80) & 16u) || FUN_SDR_READ(dma + 8) ||
        FUN_SDR_READ(par + 0x28) || (FUN_SDR_READ(par + 12) & 0x80000000u))
        goto clocks;
    for (unsigned n = 0; n < 5; ++n) d[n] = FUN_SDR_READ(dma + gdma_regs[n]);
    for (unsigned n = 0; n < 4; ++n) p[n] = FUN_SDR_READ(par + par_regs[n]);
    for (unsigned n = 0; n < 8; ++n) {
        unsigned pad = pin[n];
        mux[n] = FUN_SDR_READ(0x60090000u + pad*4);
        input[n] = FUN_SDR_READ(gpio + 0x2d4 + (48+n)*4);
        output[n] = FUN_SDR_READ(gpio + 0xad4 + pad*4);
        FUN_SDR_WRITE(0x60090000u + pad*4, (mux[n] & ~0x7180u) | 0x1200u);
        FUN_SDR_WRITE(gpio + 0x2d4 + (48+n)*4, 0x100u | pad);
        FUN_SDR_WRITE(gpio + 0xad4 + pad*4, 0x400u | (106u+lane[n]));
        for (unsigned i = 0; i < FUN_SDR_C5_BLOCK; ++i)
            ring->samples[n][i] = (uint8_t)(0xa5u ^ i);
        ring->desc[n][0] = 0x80000000u | FUN_SDR_C5_BLOCK;
        ring->desc[n][1] = (uint32_t)(uintptr_t)ring->samples[n];
        ring->desc[n][2] = base + 12u*((n+1u)&7u);
    }
    FUN_SDR_WRITE(gpio + 0x38, granted_pads);
    FUN_SDR_WRITE(modem[0], old[0] | 0x10000u);
    FUN_SDR_WRITE(modem[1], old[1] & 0xff87ffffu);
    FUN_SDR_WRITE(modem[2], (old[2] & ~7u) | 1u);
    FUN_SDR_WRITE(modem[3], ~0u);
    FUN_SDR_WRITE(modem[4], old[4] | 4u);
    FUN_SDR_WRITE(modem[5], old[5] & ~1u);
    FUN_SDR_WRITE(modem[6], (old[6] & 0xfe000000u) | 0x016da658u);
    FUN_SDR_WRITE(modem[7], (old[7] & ~0x01fe0000u) | 0x60000u);
    FUN_SDR_WRITE(modem[8], (old[8] & ~0x000fffffu) | 0x24000u);
    FUN_SDR_FENCE();
    FUN_SDR_WRITE(modem[8], (old[8] & ~0x000fffffu) | 0x80024000u);
    /* PLL240 / (5+1), positive edge, software gate, eight lanes, LSB first.
     * Reset the RX clock until GDMA and PARLIO are both armed. */
    FUN_SDR_WRITE(pcr + 0xb0, 0xe0005u);
    FUN_SDR_WRITE(par, 0x82000000u);
    FUN_SDR_WRITE(par + 4, 0x70000000u);
    FUN_SDR_WRITE(par + 8, 0x40000000u);
    FUN_SDR_WRITE(par + 0x44, 0);
    FUN_SDR_WRITE(dma + 0x64, d[0] | 8u);
    FUN_SDR_WRITE(dma + 0x70, 1);
    FUN_SDR_WRITE(dma + 0x70, 0);
    FUN_SDR_WRITE(dma + 0x74, 0);
    FUN_SDR_WRITE(dma + 0xa0, 9);
    FUN_SDR_WRITE(dma + 0x3ac, base);
    FUN_SDR_WRITE(dma + 12, ~0u);
    FUN_SDR_WRITE(par + 0x34, 2u);
    FUN_SDR_FENCE();
    uint32_t auto_return = FUN_SDR_READ(dma + 0x80) & 1u;
    FUN_SDR_WRITE(dma + 0x80, 5u);
    FUN_SDR_WRITE(par + 0x20, 0x80000000u);
    FUN_SDR_WRITE(par + 12, 0x80000000u);
    FUN_SDR_WRITE(pcr + 0xb0, 0x60005u);
    result = FUN_RF_RX_IO;
    for (unsigned budget = 8192u; budget; --budget) {
        if ((FUN_SDR_READ(dma) & 0x7cu) || (FUN_SDR_READ(par + 0x2c) & 2u)) break;
        int index = fun_sdr_c5_dma_index(base, FUN_SDR_READ(dma + 0x90));
        if (index < 0) {
            if (steps) break;
            continue;
        }
        if ((unsigned)index == last) continue;
        if ((unsigned)index != ((last + 1u) & 7u)) break;
        last = (unsigned)index;
        budget = 8192u;
        if (++steps == turns * 8u) { result = 0; break; }
    }
    FUN_SDR_WRITE(par + 12, 0);
    FUN_SDR_WRITE(dma + 0x80, 3u);
    FUN_SDR_FENCE();
    for (unsigned budget = 1000; !(FUN_SDR_READ(dma + 0x80) & 16u);) {
        if (--budget == 0) {
            FUN_SDR_WRITE(dma + 0x70, 1u);
            result = FUN_RF_RX_IO;
            break;
        }
    }
    if ((FUN_SDR_READ(dma) & 0x7cu) || (FUN_SDR_READ(par + 0x2c) & 2u))
        result = FUN_RF_RX_IO;
    FUN_SDR_WRITE(modem[8], 0);
    FUN_SDR_FENCE();
    for (unsigned n = 0; n < 9; ++n) FUN_SDR_WRITE(modem[n], old[n]);
    FUN_SDR_WRITE(gpio + 0x3c, granted_pads & ~enabled);
    for (unsigned n = 0; n < 8; ++n) {
        FUN_SDR_WRITE(gpio + 0xad4 + pin[n]*4, output[n]);
        FUN_SDR_WRITE(gpio + 0x2d4 + (48+n)*4, input[n]);
        FUN_SDR_WRITE(0x60090000u + pin[n]*4, mux[n]);
    }
    for (unsigned n = 0; n < 4; ++n) FUN_SDR_WRITE(par + par_regs[n], p[n]);
    FUN_SDR_WRITE(par + 0x20, 0x80000000u);
    FUN_SDR_WRITE(dma + 0x80, auto_return);
    for (unsigned n = 5; n-- > 0;) FUN_SDR_WRITE(dma + gdma_regs[n], d[n]);
    FUN_SDR_FENCE();
    if (!result) {
        ring->first = (last + 8u - 5u) & 7u; /* skip one possibly buffered descriptor */
        for (unsigned b = 0; b < 4; ++b) {
            unsigned changed = 0;
            for (unsigned i = 0; i < FUN_SDR_C5_BLOCK; ++i)
                changed |= ring->samples[(ring->first + b) & 7u][i] ^ (uint8_t)(0xa5u ^ i);
            if (!changed) result = FUN_RF_RX_IO;
        }
        if (!result) ring->valid = 4;
    }
clocks:
    FUN_SDR_WRITE(pcr + 0xb0, rx);
    FUN_SDR_WRITE(pcr + 0xc0, dc);
    FUN_SDR_WRITE(pcr + 0xac, pc);
    return result;
}
#endif

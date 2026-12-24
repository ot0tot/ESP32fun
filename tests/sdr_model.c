/* SPDX-License-Identifier: GPL-3.0-only */
/* No MMIO on the host. Give each register a cell and emulate only the
 * observable handshakes, not the analog or sample-clock behavior. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#define FUN_SDR_MODEL 1
#define FUN_SDR_READ(a) model_read(a)
#define FUN_SDR_WRITE(a,v) model_write(a,v)
#define FUN_SDR_FENCE() ((void)0)

static uint32_t model_read(uintptr_t);
static void model_write(uintptr_t, uint32_t);
static unsigned waits, fault;
static void Delay_Us(unsigned us) { waits += us; }
static struct { uintptr_t addr; uint32_t word; } regs[192];
static uint32_t *cell(uintptr_t addr)
{
    assert(addr && !(addr & 3u));
    for (unsigned n = 0; n < 192; ++n) {
        if (!regs[n].addr) regs[n].addr = addr;
        if (regs[n].addr == addr) return &regs[n].word;
    }
    assert(0);
    return 0;
}
static uint32_t bank[16384];
static unsigned starts;

#if defined(ESP32FUN_ESP32C5)
static uint16_t pbus[11][3], original[11][3];
static unsigned force_count, fail_at, key;
static int fun_modern_c5_pbus_read(unsigned unit, unsigned path, uint16_t *value)
{
    *value = pbus[unit][path];
    return 0;
}
static int fun_modern_c5_pbus_force(unsigned unit, unsigned path, unsigned value, unsigned budget)
{
    assert(unit < 11 && path && path <= 2 && value < 512 && budget);
    pbus[unit][path] = (uint16_t)value;
    if (unit == 6 && value) ++key;
    return ++force_count == fail_at;
}
#include "radio/sdr/tx.h"
#include "radio/sdr/c5_dma.h"
static fun_sdr_c5_ring ring;
static unsigned dma_step;
static uint32_t launched;

static uint32_t model_read(uintptr_t a)
{
    if (a >= FUN_SDR_C5_BANK && a < FUN_SDR_C5_BANK + sizeof(bank)) {
        assert(!(*cell(0x60095004u) & 0x10000u));
        return bank[(a-FUN_SDR_C5_BANK)/4] ^ (fault == 2);
    }
    if (a == 0x60080090u) {
        if (fault == 3) return 0;
        unsigned step = dma_step++ & 7u;
        if (fault == 4 && step == 3) ++step;
        if (fault != 5) ring.samples[step][0] = (uint8_t)step;
        return *cell(0x600803acu) + 12u * step;
    }
    if (a == 0x60080000u && fault == 6) return 4;
    return *cell(a);
}
static void model_write(uintptr_t a, uint32_t v)
{
    if (a >= FUN_SDR_C5_BANK && a < FUN_SDR_C5_BANK + sizeof(bank)) {
        assert(!(*cell(0x60095004u) & 0x10000u));
        bank[(a-FUN_SDR_C5_BANK)/4] = v;
        return;
    }
    if (a == FUN_SDR_C5_DAC && (v & FUN_SDR_C5_RUN)) {
        assert(*cell(0x60095004u) == 0x10200u);
        assert(pbus[6][1] == 487 && pbus[5][1] == 3);
        launched = v;
        ++starts;
        if (!(v & FUN_SDR_C5_HOLD) && !fault) v |= FUN_SDR_C5_DONE;
        if (fault == 7) v = 0;
    }
    if (a == 0x60080080u && !(v & 4u)) v |= 16u;
    if (a == 0x60091038u) *cell(0x60091034u) |= v;
    if (a == 0x6009103cu) *cell(0x60091034u) &= ~v;
    *cell(a) = v;
}
static void restored(void)
{
    assert(!memcmp(original, pbus, sizeof(pbus)));
    assert(!*cell(FUN_SDR_C5_DAC) && !*cell(0x60095004u));
    assert(*cell(0x600a0890u) == 0xc000u && *cell(0x600a7440u) == 0x654321u);
    assert(*cell(0x600a088cu) == 0x04000000u && !*cell(0x600a0884u));
}
static int ramp(void *ctx, unsigned n, uint32_t *word)
{
    (void)ctx;
    *word = n;
    return 0;
}
int main(void)
{
    fun_sdr_filter f = {0};
    int16_t pair[2] = {0};
    assert(fun_sdr_filter_init(&f, 3) && fun_sdr_filter_init(&f, 0));
    for (unsigned r = 1; r <= 128; r *= 2) {
        assert(!fun_sdr_filter_init(&f, r));
        for (unsigned k = 1; k <= 4096; ++k) {
            int ready = fun_sdr_filter_push(&f, -32768, 32767, pair);
            assert(ready == (k % r == 0));
            if (ready && k >= 2*r) assert(pair[0] == -32768 && pair[1] == 32767);
        }
    }
    assert(!fun_sdr_filter_init(&f, 4));
    for (unsigned k = 0; k < 32; ++k)
        fun_sdr_filter_push(&f, k & 1 ? 80 : -80, 0, pair);
    assert(!pair[0] && !pair[1]);
    assert(fun_sdr_filter_push(0, 0, 0, pair) == -1);
    assert(fun_sdr_filter_push(&f, 0, 0, 0) == -1);
    f.ratio = 0;
    assert(fun_sdr_filter_push(&f, 0, 0, pair) == -1);
    f.ratio = 129;
    assert(fun_sdr_filter_push(&f, 0, 0, pair) == -1);
    /* FNV-1a over the 258 register words from the earlier C5 filter sweep. */
    uint32_t digest = 2166136261u;
    for (unsigned n = 0; n < 258; ++n) {
        fun_sdr_playback sweep = {80, 0, n < 2 ? n : 2, n < 2 ? 0 : n-2};
        digest = (digest ^ fun_sdr_c5_filter(0xa1829u, &sweep)) * 16777619u;
    }
    assert(digest == 0x0543a8c7u);
    uint32_t data[16];
    assert(!fun_sdr_pack(-512, 511, data) && data[0] == 0x7fe00);
    assert(fun_sdr_pack(-513, 0, data) && fun_sdr_pack(0, 512, data));
    {
        static const int pairs[][2] = {{-512, 511}, {-1, 0}, {0, -1}, {511, -512}};
        for (unsigned n = 0; n < 4; ++n) {
            uint32_t w = 0;
            int ui = 0, uq = 0;
            assert(!fun_sdr_pack(pairs[n][0], pairs[n][1], &w));
            assert(!fun_sdr_unpack(w, &ui, &uq) && ui == pairs[n][0] && uq == pairs[n][1]);
        }
        int ui = 0, uq = 0;
        assert(fun_sdr_unpack(0, 0, &uq) == -1 && fun_sdr_unpack(0, &ui, 0) == -1);
        assert(fun_sdr_unpack(1u << 20, &ui, &uq) == -1);
        int8_t i4 = 0, q4 = 0;
        assert(fun_sdr_unpack_iq4(0x87u, 0, &q4) == -1 && fun_sdr_unpack_iq4(0x87u, &i4, 0) == -1);
        assert(!fun_sdr_unpack_iq4(0x87u, &i4, &q4) && i4 == -8 && q4 == 7);
        assert(!fun_sdr_unpack_iq4(0x78u, &i4, &q4) && i4 == 7 && q4 == -8);
        assert(!fun_sdr_unpack_iq4(0xffu, &i4, &q4) && i4 == -1 && q4 == -1);
        assert(!fun_sdr_unpack_iq4(0x00u, &i4, &q4) && i4 == 0 && q4 == 0);
    }
    assert(fun_sdr_tone(data, 0, 0, 0) && fun_sdr_tone(data, 8, 4, 20));
    assert(!fun_sdr_tone(data, 16, 0, 17));
    for (unsigned i = 0; i < 16; ++i) assert(data[i] == 17);
    assert(!fun_sdr_tone(data, 16, -1, 100) && data[4] == (924u << 10));
    assert(!fun_sdr_tone(data, 16, 1, 100) && data[4] == (100u << 10));
    fun_rf_rx rf = {.active=1, .freq_khz=2437000, .caps={.target=FUN_RF_RX_TARGET_ESP32C5}};
    fun_sdr_playback cfg = {80, 0, FUN_SDR_FILTER_CUSTOM, 31};
    *cell(0x600a0890u) = 0xc000;
    *cell(0x600a7440u) = 0x654321;
    *cell(0x600a088cu) = 0x04000000;
    pbus[4][1] = 71;
    pbus[3][2] = 252;
    memcpy(original, pbus, sizeof(pbus));
    assert(fun_sdr_transmit(&rf, data, 8, 40000001, 0) == FUN_RF_RX_INVALID);
    assert(fun_sdr_c5_play(&rf, &cfg, data, 0) == FUN_RF_RX_INVALID);
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16385) == FUN_RF_RX_INVALID);
    {
        fun_sdr_playback bad = cfg;
        bad.repeat_us = 500001u;
        assert(fun_sdr_c5_play(&rf, &bad, data, 16) == FUN_RF_RX_INVALID);
        bad = (fun_sdr_playback){80, 0, FUN_SDR_FILTER_CUSTOM + 1u, 0};
        assert(fun_sdr_c5_play(&rf, &bad, data, 16) == FUN_RF_RX_INVALID);
        bad = (fun_sdr_playback){80, 0, FUN_SDR_FILTER_KEEP, 1u};
        assert(fun_sdr_c5_play(&rf, &bad, data, 16) == FUN_RF_RX_INVALID);
        bad = (fun_sdr_playback){80, 0, FUN_SDR_FILTER_DEFAULT, 1u};
        assert(fun_sdr_c5_play(&rf, &bad, data, 16) == FUN_RF_RX_INVALID);
    }
    data[8] |= 1u<<20;
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_RF_RX_INVALID);
    data[8] &= 0xfffff;
    *cell(0x600a9004u) = 1u << 31;
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_RF_RX_STATE);
    *cell(0x600a9004u) = 0;
    fault = 2;
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_RF_RX_IO);
    assert(!key && !starts);
    fault = 0;
    for (fail_at = 1; fail_at <= 20; ++fail_at) {
        force_count = 0;
        assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_RF_RX_IO);
        assert(!starts);
        restored();
    }
    fail_at = 0;
    {
        fun_sdr_playback keep = {80, 0, FUN_SDR_FILTER_KEEP, 0};
        fun_sdr_playback def = {80, 0, FUN_SDR_FILTER_DEFAULT, 0};
        assert(!fun_sdr_c5_play(&rf, &keep, data, 16));
        restored();
        assert(!fun_sdr_c5_play(&rf, &def, data, 16));
        restored();
    }
    assert(!fun_sdr_c5_play_from(&rf, &cfg, 16384, ramp, 0));
    assert(launched == 0x80003fffu && bank[16383] == 16383);
    restored();
    fault = 1;
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_SDR_TIMEOUT);
    restored();
    fault = 0;
    cfg.rate_msps = 40;
    cfg.repeat_us = 500000;
    waits = 0;
    assert(!fun_sdr_c5_play(&rf, &cfg, data, 16));
    assert(waits == 500000 && launched == 0x800a000fu);
    restored();
    fault = 7;
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_RF_RX_IO);
    restored();
    fault = 0;
    force_count = 0;
    fail_at = 21;
    assert(fun_sdr_c5_play(&rf, &cfg, data, 16) == FUN_SDR_RESTORE);
    restored();

    assert(fun_sdr_c5_capture(&rf, &ring, 0, 1) == FUN_RF_RX_INVALID);
    *cell(0x60080080u) = 17;
    *cell(0x60091034u) = 1;
    for (fault = 3; fault <= 6; ++fault) {
        dma_step = 0;
        assert(fun_sdr_c5_capture(&rf, &ring, FUN_SDR_C5_PADS, 2) == FUN_RF_RX_IO);
        assert(!ring.valid && !fun_sdr_c5_block(&ring, 0));
        assert(*cell(0x60091034u) == 1 && !*cell(0x600a9004u));
    }
    fault = dma_step = 0;
    assert(!fun_sdr_c5_capture(&rf, &ring, FUN_SDR_C5_PADS, 2));
    assert(ring.valid == 4 && fun_sdr_c5_block(&ring, 0)[0] == 3);
    assert(!fun_sdr_c5_block(&ring, 4));
    assert(ring.desc[7][2] == (uint32_t)(uintptr_t)ring.desc);
    assert(!*cell(0x60095004u) && !*cell(0x600960b0u));
    return 0;
}
#else
#include "radio/sdr/snapshot.h"
static uint32_t model_read(uintptr_t a)
{
    if (a >= FUN_SDR_CAPTURE_BASE && a < FUN_SDR_CAPTURE_BASE+sizeof(bank)) {
        assert(!(*cell(FUN_SDR_OWNER) & FUN_SDR_MASK));
        return bank[(a-FUN_SDR_CAPTURE_BASE)/4];
    }
#ifndef ESP32FUN_ESP32
    if (a == FUN_SDR_INDEX && (*cell(FUN_SDR_ADC) >> 31) && !fault)
        *cell(a) += 64;
#endif
    return *cell(a);
}
static void model_write(uintptr_t a, uint32_t v)
{
    if (a >= FUN_SDR_CAPTURE_BASE && a < FUN_SDR_CAPTURE_BASE + sizeof(bank)) {
        assert(!(*cell(FUN_SDR_OWNER) & FUN_SDR_MASK));
        bank[(a-FUN_SDR_CAPTURE_BASE)/4] = v;
        return;
    }
    if (a == FUN_SDR_ADC && (v >> 31)) {
        assert((*cell(FUN_SDR_OWNER) & FUN_SDR_MASK) == FUN_SDR_GRANT);
        ++starts;
        if (fault != 1) {
#if defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32)
            unsigned count = v & 16383u;
#ifdef ESP32FUN_ESP32
            assert((v & (1u << 16)) && *cell(FUN_SDR_CFG) == 0x03020100u);
            *cell(FUN_SDR_INDEX) = count - (fault == 2);
#endif
            v |= 1u<<18;
#else
            unsigned count = 16384u;
#endif
            for (unsigned i = 0; i < count; ++i)
                bank[i] = (fault == 3 && i == 10u) ? 0xa5a0055au : (i + 1u);
#if defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32)
            if (fault == 4) bank[count] = 0xdeadbeefu;
#endif
        }
    }
    *cell(a) = v;
}
int main(void)
{
    uint32_t out[1024];
    fun_rf_rx rf = {.active=1, .freq_khz=2437000, .caps={.target=FUN_SDR_RX_TARGET}};
    *cell(FUN_SDR_CFG) = 99;
#if defined(ESP32FUN_ESP32C6)
    *cell(0x600a9804u) = 0x11111111u;
    *cell(0x600a9814u) = 0x22222222u;
    *cell(0x600a980cu) = 0x33333333u;
    *cell(0x600a20b4u) = 0x44444444u;
    *cell(FUN_SDR_INDEX) = 0x55550011u;
#endif
    assert(fun_sdr_snapshot(&rf, out, 0) == FUN_RF_RX_INVALID);
    assert(fun_sdr_snapshot(&rf, out, 8193) == FUN_RF_RX_INVALID);
    assert(fun_sdr_snapshot(&rf, (uint32_t *)((uintptr_t)out + 1u), 4) == FUN_RF_RX_INVALID);
    assert(fun_sdr_snapshot(&rf, (uint32_t *)(uintptr_t)FUN_SDR_CAPTURE_BASE, 4) == FUN_RF_RX_INVALID);
    *cell(FUN_SDR_OWNER) = FUN_SDR_GRANT;
    assert(fun_sdr_snapshot(&rf, out, 10) == FUN_RF_RX_STATE);
    assert(!starts);
    *cell(FUN_SDR_OWNER) = 0;
    fault = 1;
    assert(fun_sdr_snapshot(&rf, out, 1024) == FUN_RF_RX_IO);
    assert(!*cell(FUN_SDR_ADC) && !*cell(FUN_SDR_OWNER) && *cell(FUN_SDR_CFG) == 99);
#if defined(ESP32FUN_ESP32C6)
    assert(*cell(0x600a9804u) == 0x11111111u && *cell(0x600a9814u) == 0x22222222u);
    assert(*cell(0x600a980cu) == 0x33333333u && *cell(0x600a20b4u) == 0x44444444u);
    assert(*cell(FUN_SDR_INDEX) == 0x55550011u);
#endif
#ifdef ESP32FUN_ESP32
    fault = 2;
    assert(fun_sdr_snapshot(&rf, out, 1024) == FUN_RF_RX_IO);
    assert(!*cell(FUN_SDR_ADC) && !*cell(FUN_SDR_OWNER) && *cell(FUN_SDR_CFG) == 99);
#endif
    fault = 3;
    assert(fun_sdr_snapshot(&rf, out, 1024) == FUN_RF_RX_IO);
    assert(!*cell(FUN_SDR_ADC) && !*cell(FUN_SDR_OWNER) && *cell(FUN_SDR_CFG) == 99);
#if defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32)
    fault = 4;
    assert(fun_sdr_snapshot(&rf, out, 1024) == FUN_RF_RX_IO);
    assert(!*cell(FUN_SDR_ADC) && !*cell(FUN_SDR_OWNER) && *cell(FUN_SDR_CFG) == 99);
#endif
    fault = 0;
    assert(!fun_sdr_snapshot(&rf, out, 1024));
    assert(out[0] && out[1023] == out[0] + 1023);
    assert(!*cell(FUN_SDR_ADC) && !*cell(FUN_SDR_OWNER) && *cell(FUN_SDR_CFG) == 99);
#if defined(ESP32FUN_ESP32C6)
    assert(*cell(0x600a9804u) == 0x11111111u && *cell(0x600a9814u) == 0x22222222u);
    assert(*cell(0x600a980cu) == 0x33333333u && *cell(0x600a20b4u) == 0x44444444u);
    assert(*cell(FUN_SDR_INDEX) == 0x55550011u);
#endif
    return 0;
}
#endif

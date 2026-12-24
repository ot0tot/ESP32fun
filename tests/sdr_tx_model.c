/* SPDX-License-Identifier: MIT */
/* Model the bus command, SRAM arbitration and clock. No RF assumptions. */
#include <stdint.h>
#include <assert.h>
#include <string.h>
#define FUN_SDR_MODEL 1
#define FUN_SDR_READ(a) read_reg(a)
#define FUN_SDR_WRITE(a,v) write_reg(a,v)
#define FUN_SDR_FENCE() ((void)0)
static uint32_t read_reg(uintptr_t);
static void write_reg(uintptr_t, uint32_t);
static unsigned ticks, step = 10, commands, fail_command, starts, fault;
static unsigned fun_cpu_mhz(void) { return 40; }
static unsigned fun_cycle_count(void) { ticks += step; return ticks; }
static void Delay_Us(unsigned us) { ticks += 40*us; }
static uint16_t pbus[6][3], saved[6][3];
#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32C6)
static int mirror(unsigned u, unsigned p, uint16_t *code)
{
    *code = pbus[u][p];
    return 0;
}
#define fun_c6_pbus_read mirror
#define esp32_radio_pbus_read mirror
#endif
#include "radio/sdr/tx.h"

static struct { uintptr_t a; uint32_t v; } regs[32];
static uint32_t *cell(uintptr_t a)
{
    assert(a && !(a & 3));
    for (unsigned n = 0; n < 32; ++n) {
        if (!regs[n].a) regs[n].a = a;
        if (a == regs[n].a) return &regs[n].v;
    }
    assert(0);
    return 0;
}

#ifdef FUN_SDR_TX_DAC
static uint32_t bank[16384], last;
#else
static uint32_t trace[64];
#endif
static uint32_t read_reg(uintptr_t a)
{
#ifdef FUN_SDR_TX_DAC
    if (a >= FUN_SDR_TX_BANK && a < FUN_SDR_TX_BANK + sizeof(bank)) {
        assert(!(*cell(FUN_SDR_TX_OWNER) & 15u));
        return bank[(a-FUN_SDR_TX_BANK)/4] ^ (fault == 2);
    }
    if (a == 0x60006118u) return pbus[1][1] | (pbus[0][1]<<9);
    if (a == 0x6000611cu) return pbus[2][2] | (pbus[2][1]<<9) | (pbus[1][2]<<18);
    if (a == 0x60006120u) return pbus[4][1] | (pbus[3][2]<<9) | (pbus[3][1]<<18);
    if (a == 0x60006124u) return pbus[5][1] | (pbus[4][2]<<9);
#endif
    if (a == FUN_SDR_TX_CLOCK && fault == 4) return FUN_SDR_TX_RUN;
    return *cell(a);
}

static void write_reg(uintptr_t a, uint32_t v)
{
    if (a == FUN_SDR_TX_REQ && (v & 2)) {
        unsigned u = (v>>2)&15, p = (v>>15)&3, code = (v>>6)&511;
        assert((v & 1) && u < 6 && p && p < 3);
        pbus[u][p] = code ^ (++commands == fail_command || (fault == 5 && commands == 4));
#if defined(ESP32FUN_ESP32)
        if (pbus[5][1] && u == 3 && p == 2) {
            assert(starts < 64 && pbus[2][1] == pbus[2][2] && pbus[3][1] == pbus[3][2]);
            trace[starts++] = pbus[2][1] | (pbus[3][1] << 9);
        }
#endif
    }
#ifdef FUN_SDR_TX_DAC
    if (a >= FUN_SDR_TX_BANK && a < FUN_SDR_TX_BANK + sizeof(bank)) {
        assert(!(*cell(FUN_SDR_TX_OWNER) & 15u) && !pbus[5][1]);
        bank[(a-FUN_SDR_TX_BANK)/4] = v;
        return;
    }
    if (a == FUN_SDR_TX_OWNER && fault == 3) v &= ~15u;
    if (a == FUN_SDR_TX_DAC && (v & FUN_SDR_TX_RUN)) {
        assert((*cell(FUN_SDR_TX_OWNER) & 15u) == FUN_SDR_TX_GRANT);
        assert(pbus[4][1] && pbus[5][1]);
        assert(!(*cell(FUN_SDR_TX_TONE) & (1u<<18)));
        last = v;
        ++starts;
        if (fault != 1) v |= FUN_SDR_TX_DONE;
        ticks += (v & 0x3fff) + 4;
    }
#else
#ifdef ESP32FUN_ESP32C6
    if (a == FUN_SDR_TX_DC && pbus[5][1]) {
        assert(starts < 64);
        trace[starts++] = v & 0xfffffu;
        if (fault == 1) v ^= 1;
    }
#endif
    if (a == FUN_SDR_TX_TONE && (v & (1u<<18))) {
        assert(pbus[4][1] && pbus[5][1]);
        trace[starts++] = v;
    }
#endif
    if (a == FUN_SDR_TX_CLOCK && fault == 6 && v == 0xc000u) v ^= 0x10000u;
    *cell(a) = v;
}

static void restored(void)
{
    assert(!memcmp(saved, pbus, sizeof(saved)));
    assert(read_reg(FUN_SDR_TX_CLOCK) == 0xc000);
    assert(read_reg(FUN_SDR_TX_MODE) == (1u<<27));
    assert(!read_reg(FUN_SDR_TX_REQ) && read_reg(FUN_SDR_TX_TONE) == 17);
#ifdef FUN_SDR_TX_DAC
    assert(!read_reg(FUN_SDR_TX_DAC) && !read_reg(FUN_SDR_TX_OWNER));
#elif defined(ESP32FUN_ESP32C6)
    assert(read_reg(FUN_SDR_TX_DC) == 0x81000017u);
#endif
}

int main(void)
{
    fun_rf_rx rf = {.active=1, .freq_khz=2437000, .caps={.target=FUN_SDR_TX_TARGET}};
    static uint32_t data[16384];
    unsigned rate = FUN_SDR_TX_RATE;
    *cell(FUN_SDR_TX_CLOCK) = 0xc000;
    *cell(FUN_SDR_TX_MODE) = 1u<<27;
    *cell(FUN_SDR_TX_TONE) = 17;
#ifdef ESP32FUN_ESP32C6
    *cell(FUN_SDR_TX_DC) = 0x81000017u;
#endif
    for (unsigned i=1; i<=3; ++i)
        for (unsigned j=1; j<=2; ++j) pbus[i][j] = i*10+j;
    memcpy(saved, pbus, sizeof(saved));
    assert(fun_sdr_transmit(0, data, 8, rate, 0) == FUN_RF_RX_STATE);
    assert(fun_sdr_transmit(&rf, data, 0, rate, 0) == FUN_RF_RX_INVALID);
    assert(fun_sdr_transmit(&rf, (const uint32_t *)((uintptr_t)data + 1u), 8, rate, 0) == FUN_RF_RX_INVALID);
#ifdef FUN_SDR_TX_DAC
    assert(fun_sdr_transmit(&rf, (const uint32_t *)(uintptr_t)FUN_SDR_TX_BANK, 8, rate, 0) == FUN_RF_RX_INVALID);
#endif
    assert(fun_sdr_transmit(&rf, data, 16385, rate, 0) == FUN_RF_RX_INVALID);
    assert(fun_sdr_transmit(&rf, data, 8, 0, 0) == FUN_RF_RX_INVALID);
    assert(fun_sdr_transmit(&rf, data, 8, rate, 500001) == FUN_RF_RX_INVALID);
    data[7] = 1u<<20;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_RF_RX_INVALID);
    assert(!fun_sdr_tone(data, 8, -1, 100));
    pbus[5][1] = 1;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_RF_RX_STATE);
    pbus[5][1] = 0;
    fault = 4;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_RF_RX_STATE);
    fault = 0;
    assert(!commands && !starts);
    for (unsigned k=1; k<=9; ++k) {
        fail_command = k;
        commands = 0;
        assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_RF_RX_IO);
        assert(!starts);
        restored();
    }
    /* A failed unkey must not be hidden by success on the second stage. */
    fail_command = 3;
    commands = 0;
    fault = 5;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_SDR_RESTORE);
    assert(!starts && !pbus[5][1]);
    pbus[4][1] = 0;
    restored();
    fault = 0;
    fail_command = commands = 0;
    ticks = UINT32_MAX-100;
    assert(!fun_sdr_transmit(&rf, data, 8, rate, 0));
    restored();
#ifdef FUN_SDR_TX_DAC
    assert(starts == 1 && last == 0x80008007u && !memcmp(bank, data, 32));
    assert(!fun_sdr_transmit(&rf, data, 16384, 40000000, 5000));
    assert(starts > 2 && last == 0x80003fffu);
    restored();
    *cell(FUN_SDR_TX_OWNER) = 8;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_RF_RX_STATE);
    *cell(FUN_SDR_TX_OWNER) = 0;
    for (fault=1; fault<=3; ++fault) {
        starts = 0;
        assert(fun_sdr_transmit(&rf, data, 8, rate, 0) ==
               (fault == 1 ? FUN_SDR_TIMEOUT : FUN_RF_RX_IO));
        assert(starts == (fault == 1));
        restored();
    }
#else
    assert(starts == 8);
#ifdef ESP32FUN_ESP32
    assert(trace[0] == (306u | (256u << 9)));
    assert(trace[2] == (256u | (206u << 9)));
#else
    assert(!memcmp(trace, data, 32));
    fault = 1;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_RF_RX_IO);
    fault = 0;
    restored();
#endif
    starts = 0;
    assert(!fun_sdr_transmit(&rf, data, 8, rate, 16*(1000000/rate)));
    assert(starts == 16 && trace[8] == trace[0]);
    assert(fun_sdr_transmit(&rf, data, 8, rate, 1) == FUN_RF_RX_INVALID);
    step = 50000;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_SDR_TIMEOUT);
    step = 0;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_SDR_TIMEOUT);
    restored();
    starts = 0;
    assert(fun_sdr_oscillator(&rf, 1024, 40, 5000) == FUN_RF_RX_INVALID);
    assert(!fun_sdr_oscillator(&rf, 8, 40, 5000));
    assert(starts == 1 && trace[0] == ((1u<<18) | (40u<<10) | 8));
    restored();
#endif
    fault = 6;
    assert(fun_sdr_transmit(&rf, data, 8, rate, 0) == FUN_SDR_RESTORE);
    fault = 0;
    *cell(FUN_SDR_TX_CLOCK) = 0xc000u;
    restored();
    return 0;
}

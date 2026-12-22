/* SPDX-License-Identifier: Apache-2.0 */
/* Behavioral source reconstruction of S3 rfpll_set_freq, write_rfpll_sdm,
 * restart_cal, wait_rfpll_cal_end, read_pll_cap and rfpll_cap_init_cal from
 * the pinned libphy.a/phy_rfpll.o. Exact input/license hashes are recorded
 * in docs/radio-sources.json. No source opening notice is embedded in that ELF object.
 * Changes: explicit crystal MHz, bounded source bus operations, bounded
 * capacitor range and failure reporting instead of printf-only timeout.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_RADIO_RFPLL_H
#define FUN_RADIO_RFPLL_H
#include <stdint.h>

/* Convert frequency and the signed native correction into the three SDM
 * bytes. Crystal selector decoding belongs to each target, not this formula. */
static inline int fun_radio_rfpll_sdm(unsigned frequency_mhz, unsigned crystal_mhz,
                                      int16_t correction, uint8_t out[3])
{
    if (!out || frequency_mhz < 2400u || frequency_mhz > 2500u ||
        (crystal_mhz != 26u && crystal_mhz != 32u && crystal_mhz != 40u && crystal_mhz != 48u))
        return -2;
    unsigned denominator=3000u*crystal_mhz;
    unsigned scaled=(unsigned)(4*((int32_t)(1000u*frequency_mhz)+correction));
    unsigned remainder=scaled-32u*denominator;
    for (unsigned i=0; i<3; ++i) {
        unsigned digit=remainder/denominator;
        if (digit > 255u) return -2;
        out[i]=(uint8_t)digit;
        remainder=(remainder-digit*denominator)*256u;
    }
    return 0;
}

/* Other targets may use the recovered sequence with their own verified bus
 * implementation by defining FXPLL_EXTERNAL_BUS and the four FXPLL_* hooks.
 * This does not qualify their analog routing, bias setup or RF calibration. */
#if defined(ESP32FUN_ESP32S3) || defined(FXPLL_EXTERNAL_BUS)
#ifndef FXPLL_EXTERNAL_BUS
#include "analog.h"
#define FXPLL_READ(block, reg, out, budget) fun_xtensa_analog_read(block, reg, out, budget)
#define FXPLL_WRITE(block, reg, value, budget) fun_xtensa_analog_write(block, reg, value, budget)
#define FXPLL_UPDATE(block, reg, msb, lsb, value, budget) fun_xtensa_analog_update(block, reg, msb, lsb, value, budget)
#endif
#ifndef FXPLL_DELAY_US
#ifdef FX_DELAY_US
#define FXPLL_DELAY_US(us) FX_DELAY_US(us)
#else
#define FXPLL_DELAY_US(us) Delay_Us(us)
extern void Delay_Us(uint32_t us);
#endif
#endif
typedef struct {
    uint8_t sdm[3], valid_cap_samples;
    uint16_t automatic_cap, selected_cap;
} fun_radio_rfpll_result;

static inline int fun_radio_rfpll_write_cap(unsigned cap, unsigned budget)
{
    if (cap > 511u || budget < 2u) return -2;
    int result=FXPLL_WRITE(0x62,1,(uint8_t)cap,budget);
    if (result) return result;
    return FXPLL_UPDATE(0x62,2,4,4,(uint8_t)(cap>>8),budget);
}

static inline int fun_radio_rfpll_read_cap(uint16_t *cap, unsigned budget)
{
    if (!cap || budget < 2u) return -2;
    uint8_t low, status;
    int result=FXPLL_READ(0x62,5,&low,budget);
    if (result) return result;
    result=FXPLL_READ(0x62,7,&status,budget);
    if (result) return result;
    *cap=(uint16_t)(low+((unsigned)((status>>2)&1u)<<8));
    return 0;
}

static inline int fun_radio_rfpll_cap_sweep(fun_radio_rfpll_result *out, unsigned budget)
{
    if (!out || budget < 2u) return -2;
    uint16_t initial;
    int result=fun_radio_rfpll_read_cap(&initial,budget);
    if (result) return result;
    result=FXPLL_UPDATE(0x62,11,6,6,1,budget);
    if (result) return result;
    unsigned sum=0, count=0;
    for (unsigned direction=0; direction<2; ++direction) {
        for (unsigned step=0; step<10; ++step) {
            int candidate=direction ? (int)initial+1+(int)step : (int)initial-(int)step;
            if (candidate < 0 || candidate > 511) break;
            result=fun_radio_rfpll_write_cap((unsigned)candidate,budget);
            if (result) return result;
            FXPLL_DELAY_US(20);
            uint8_t monitor;
            result=FXPLL_READ(0x62,12,&monitor,budget);
            if (result) return result;
            if (!(monitor & 12u)) { sum+=(unsigned)candidate; ++count; }
            else if (count) break;
        }
    }
    unsigned selected=count ? sum/count : initial;
    result=fun_radio_rfpll_write_cap(selected,budget);
    if (result) return result;
    FXPLL_DELAY_US(5);
    out->automatic_cap=initial; out->selected_cap=(uint16_t)selected;
    out->valid_cap_samples=(uint8_t)count;
    return count ? 0 : -3; /* No observed valid plateau, never report ready. */
}

/* Caller establishes RF analog power/bias and bus ownership first. This
 * programs and calibrates only the synthesizer; it enables no TX engine/PA. */
static inline int fun_radio_rfpll_program(unsigned frequency_mhz, unsigned crystal_mhz,
                                          int16_t correction, unsigned bus_budget,
                                          unsigned completion_attempts, fun_radio_rfpll_result *out)
{
    if (!out || bus_budget < 2u || !completion_attempts || completion_attempts > 100u) return -2;
    fun_radio_rfpll_result local={{0,0,0},0,0,0};
    int result=fun_radio_rfpll_sdm(frequency_mhz,crystal_mhz,correction,local.sdm);
    if (result) return result;
#define FXPLL_CHECK(expression) do { result=(expression); if (result) return result; } while (0)
    FXPLL_CHECK(FXPLL_UPDATE(0x62,11,6,6,0,bus_budget));
    FXPLL_CHECK(FXPLL_WRITE(0x63,0,7,bus_budget));
    for (unsigned i=0; i<3; ++i)
        FXPLL_CHECK(FXPLL_WRITE(0x63,(uint8_t)(3u+i),local.sdm[i],bus_budget));
    FXPLL_CHECK(FXPLL_WRITE(0x63,0,0x17,bus_budget));
    FXPLL_CHECK(FXPLL_UPDATE(0x62,0,6,6,1,bus_budget));
    FXPLL_CHECK(FXPLL_UPDATE(0x62,0,5,5,0,bus_budget));
    FXPLL_CHECK(FXPLL_UPDATE(0x62,0,5,5,1,bus_budget));
    FXPLL_CHECK(FXPLL_UPDATE(0x62,0,6,6,0,bus_budget));
    unsigned completed=0;
    for (unsigned i=0; i<completion_attempts; ++i) {
        FXPLL_DELAY_US(20);
        uint8_t status;
        FXPLL_CHECK(FXPLL_READ(0x62,7,&status,bus_budget));
        if (status & 2u) { completed=1; break; }
    }
    if (!completed) return -1;
    FXPLL_DELAY_US(5);
    result=fun_radio_rfpll_cap_sweep(&local,bus_budget);
    if (result && result != -3) return result;
    *out=local;
#undef FXPLL_CHECK
    return result;
}
#endif
#endif

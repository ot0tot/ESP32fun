/* SPDX-License-Identifier: Apache-2.0 */
/* S3 RF analog startup reconstructed from the pinned libphy rf_init,
 * ram_fe_i2c_reg_renew and tsens_read_init_new, using bounded source analog,
 * RC/filter/PLL helpers and individually identified immutable ROM primitives.
 * Input hashes and service list are in docs/radio-sources.json. No archive is linked.
 * This is analog/synthesizer bring-up, not complete Wi-Fi/BLE initialization.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_S3_RF_ANALOG_START_H
#define FUN_S3_RF_ANALOG_START_H
#include "phy_power.h"
#include "init_analog.h"
#include "rc_cal.h"
#include "filter_init.h"
#include "rfpll.h"
#ifdef ESP32FUN_ESP32S3
typedef struct {
    unsigned stage, package, rc_code, usb_enabled;
    fun_radio_rfpll_result pll;
} fun_s3_rf_analog_result;
#ifndef FX_RF_STAGE
#define FX_RF_STAGE(stage) ((void)(stage))
#endif

static inline int fun_s3_rf_reset_bus(unsigned budget)
{
    if (budget < 2u) return -2;
    for (unsigned i=0; i<2; ++i) {
        uintptr_t address=0x6000e000u+4u*i;
        if (FXA_READ(address)&FXA_BUSY) FXA_WRITE(address,0x04000000u);
        unsigned remaining=budget;
        if (fun_xtensa_analog_idle_at(address,&remaining)) return -1;
    }
    return 0;
}

static inline int fun_s3_rf_analog_start(unsigned frequency_mhz, fun_s3_rf_analog_result *out)
{
    if (!out || frequency_mhz<2400u || frequency_mhz>2500u) return -2;
    typedef uintptr_t (*getter)(void);
    /* Silicon-revision gate: these 8 immutable ROM PHY helpers are verified
     * only against ESP32-S3 v0.2 (table 0x3fcef3d8). Other revisions return -4
     * rather than jumping into mismatched ROM entries. */
    uintptr_t address=((getter)(uintptr_t)0x40005c58u)();
    if (address!=0x3fcef3d8u) return -4;
    const uint32_t *rom=(const uint32_t *)address;
    /* Exact immutable helpers matched against the physical v0.2 table. */
    if (rom[40]!=0x400389f0u || rom[42]!=0x40038b44u || rom[118]!=0x40035e7cu ||
        rom[108]!=0x40035b6cu || rom[115]!=0x40035d60u || rom[113]!=0x40035c80u ||
        rom[111]!=0x40035bf8u || rom[109]!=0x40035b80u) return -4;
    fun_s3_rf_analog_result result={0};
    unsigned budget=10000u;
    int error;
#define FX_RF_STEP(number, expression) do { \
    result.stage=(number); *out=result; FX_RF_STAGE(number); \
    error=(expression); *out=result; if (error) { fun_xtensa_power_off(); return error; } \
} while (0)
    fun_xtensa_power_off(); FX_DELAY_US(10);
    FX_RF_STEP(1,fun_xtensa_power_on() ? 0 : -5);
    fun_xtensa_update(0x6000e0c4u,1u<<25,1u<<25);FX_DELAY_US(2);
    FX_RF_STEP(2,fun_s3_rf_reset_bus(budget));
    result.package=(FX_READ(0x60007050u)>>21)&7u;
    FX_RF_STEP(3,fun_s3_bias_set(result.package,1,budget));
    result.stage=4;*out=result;FX_RF_STAGE(4);
    ((void (*)(void))(uintptr_t)rom[118])(); /* rom_open_i2c_xpd */
    fun_s3_bbpll_state bbpll={0};
    FX_RF_STEP(5,fun_s3_bbpll_prepare(1,budget,&bbpll));
    fun_xtensa_update(0x6000e130u,1u<<17,0);
    fun_xtensa_update(0x6000e130u,1u<<17,1u<<17);
    result.stage=6;*out=result;FX_RF_STAGE(6);
    ((void (*)(void))(uintptr_t)rom[40])(); /* rom_i2cmst_reg_init */
    result.stage=7;*out=result;FX_RF_STAGE(7);
    ((void (*)(void))(uintptr_t)rom[42])(); /* rom_fe_reg_init */
    /* Internal temperature clock/power, matching the newer RAM workaround. */
    fun_xtensa_update(0x60008034u,1u<<22,1u<<22);
    fun_xtensa_update(0x60008904u,0xa0000000u,0xa0000000u);
    fun_xtensa_update(0x60008850u,0x01c00000u,0x00c00000u);
    /* Front-end analog renewal plus shared Wi-Fi/BLE baseband clock enables. */
    fun_xtensa_update(0x6000e058u,255u,100u);
    fun_xtensa_update(0x6000e060u,0xff00u,0x5000u);
    fun_xtensa_update(0x60006000u,0x0c000000u,0x0c000000u);
    fun_xtensa_update(0x6000e048u,0x0001fff0u,0x0001fe00u);
    fun_xtensa_update(0x600060fcu,0xff00u,0xc800u);
    fun_xtensa_update(0x60026010u,0x000f000bu,0x000f000bu);
    FX_RF_STEP(8,fun_xtensa_analog_write(0x66,5,bbpll.reg5,budget));
    fun_xtensa_update(0x60006110u,0x300u,0);
    result.stage=9;*out=result;FX_RF_STAGE(9);
    ((void (*)(void))(uintptr_t)rom[108])(); /* rom_pbus_debugmode */
    const uint16_t dco[4]={256,256,256,256};
    ((void (*)(const uint16_t *))(uintptr_t)rom[115])(dco); /* rom_pbus_set_dco */
    ((void (*)(void))(uintptr_t)rom[113])(); /* rom_pbus_xpd_tx_off */
    ((void (*)(void))(uintptr_t)rom[111])(); /* rom_pbus_xpd_rx_off */
    ((void (*)(void))(uintptr_t)rom[109])(); /* rom_pbus_workmode */
    FX_RF_STEP(10,fun_s3_analog_defaults(result.package,budget));
    uint8_t rc, coefficients[8];
    FX_RF_STEP(11,fun_xtensa_rc_measure(0,&rc,budget));
    result.rc_code=rc;
    FX_RF_STEP(12,fun_xtensa_rc_coefficients(rc,0,coefficients));
    FX_RF_STEP(13,fun_xtensa_filter_init(coefficients,budget));
    FX_RF_STEP(14,fun_radio_rfpll_write_cap(200,budget));
    FX_RF_STEP(15,fun_xtensa_analog_update(0x62,2,7,7,0,budget));
    FX_RF_STEP(16,fun_radio_rfpll_program(frequency_mhz,40,0,budget,100,&result.pll));
    uint8_t usb;
    FX_RF_STEP(17,fun_xtensa_analog_read(0x66,5,&usb,budget));
    result.usb_enabled=(usb>>7)&1u;
    result.stage=18;*out=result;FX_RF_STAGE(18);
#undef FX_RF_STEP
    if (!result.usb_enabled) { fun_xtensa_power_off(); return -6; }
    return 0;
}
#endif
#endif

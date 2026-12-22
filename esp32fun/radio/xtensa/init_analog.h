/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* SAR2 calibration writes adapted from ESP-IDF adc_ll.h. Other helpers are
 * behavioral reconstructions of S3 bias_reg_set, i2c_bbpll_set,
 * phy_get_i2c_data and ram_phy_i2c_init1 from licensed libphy.a. The original
 * ELF objects embed no source header. All input hashes: docs/radio-sources.json.
 * Changes: explicit package/USB inputs, sequential bounded source bus
 * transactions instead of parallel ROM batching and opaque global context.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_S3_ANALOG_INIT_H
#define FUN_S3_ANALOG_INIT_H
#include "analog.h"
#ifdef ESP32FUN_ESP32S3
typedef struct { uint8_t reg5, reg9, reg10; } fun_s3_bbpll_state;

static inline int fun_s3_bias_set(unsigned package, unsigned enabled, unsigned budget)
{
    if (package > 7u || enabled > 1u || budget < 2u) return -2;
    int result=fun_xtensa_analog_write(0x6a,0,enabled ? 0xfc : 0x77,budget);
    if (result) return result;
    return fun_xtensa_analog_write(0x6a,1,enabled ? (package==1u ? 0x7f : 0x7c) : 0x77,budget);
}

static inline int fun_s3_bbpll_prepare(unsigned keep_usb, unsigned budget, fun_s3_bbpll_state *out)
{
    if (keep_usb > 1u || budget < 2u || !out) return -2;
    int result=fun_xtensa_analog_update(0x66,9,3,2,3,budget);
    if (result) return result;
    result=fun_xtensa_analog_update(0x66,9,5,4,2,budget);
    if (result) return result;
    result=fun_xtensa_analog_update(0x66,10,1,0,1,budget);
    if (result) return result;
    fun_s3_bbpll_state local;
    result=fun_xtensa_analog_read(0x66,9,&local.reg9,budget);
    if (result) return result;
    result=fun_xtensa_analog_read(0x66,10,&local.reg10,budget);
    if (result) return result;
    /* Published I2C_BBPLL_EN_USB. The archive default clears it unless its
     * phy_bbpll_en_usb flag was set before startup. Preserve it on USB hosts. */
    if (!keep_usb) {
        result=fun_xtensa_analog_update(0x66,5,7,7,0,budget);
        if (result) return result;
    }
    result=fun_xtensa_analog_read(0x66,5,&local.reg5,budget);
    if (!result) *out=local;
    return result;
}

static inline int fun_s3_sar2_initial_code(unsigned code, unsigned budget)
{
    if (code > 4095u || budget < 2u) return -2;
    int result=fun_xtensa_analog_update(0x69,4,3,0,(uint8_t)(code>>8),budget);
    if (result) return result;
    return fun_xtensa_analog_write(0x69,3,(uint8_t)code,budget);
}

/* Analog parameter loading after front-end reset. These are identified
 * block/register fields from phy_get_i2c_data and the two ten-entry arrays in
 * ram_phy_i2c_init1, not a captured board-specific startup trace. */
static inline int fun_s3_analog_defaults(unsigned package, unsigned budget)
{
    if (package > 7u || budget < 2u) return -2;
    static const uint8_t registers0[10]={1,2,3,4,5,6,7,8,10,11};
    uint8_t values0[10]={27,119,package==1u ? 7u : 8u,package==1u ? 148u : 164u,
                         10,8,95,10,116,5};
    static const uint8_t blocks1[10]={0x62,0x62,0x62,0x62,0x62,0x62,0x63,0x64,0x64,0x67};
    static const uint8_t registers1[10]={3,8,10,9,4,0,1,8,4,2};
    static const uint8_t values1[10]={127,0,240,2,63,168,243,145,68,38};
    for (unsigned i=0; i<10; ++i) {
        int result=fun_xtensa_analog_write(0x6b,registers0[i],values0[i],budget);
        if (result) return result;
        result=fun_xtensa_analog_write(blocks1[i],registers1[i],values1[i],budget);
        if (result) return result;
    }
    uint8_t sar2;
    int result=fun_xtensa_analog_read(0x69,4,&sar2,budget);
    if (result) return result;
    return (sar2&15u) ? 0 : fun_s3_sar2_initial_code(1400u,budget);
}
#endif
#endif

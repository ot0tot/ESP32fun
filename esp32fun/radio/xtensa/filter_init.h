/* SPDX-License-Identifier: Apache-2.0 */
/* Behavioral C reconstruction of S3 phy_i2c_init2 from licensed libphy.a,
 * phy_i2c.o. Original input has no source opening notice; exact source and
 * LICENSE hashes are in docs/radio-sources.json. Changes: caller-owned RC coefficients,
 * bounded source analog transactions and explicit failure propagation.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_XTENSA_FILTER_INIT_H
#define FUN_XTENSA_FILTER_INIT_H
#include "analog.h"
#ifdef ESP32FUN_ESP32S3
/* Program the paired filter-bank controls and RC-derived codes. The mapping
 * below is register evidence; it does not assert a qualified bandwidth or
 * I/Q fidelity. This stage is necessary but not sufficient for RF startup. */
static inline int fun_xtensa_filter_init(const uint8_t coefficients[8], unsigned budget)
{
    if (!coefficients || budget < 2u) return -2;
    for (unsigned i=0; i<8; ++i)
        if (coefficients[i] < 2u || coefficients[i] > 63u) return -2;
    static const uint8_t fixed_regs[12] = {36,40,37,41,44,48,45,49,52,53,54,55};
    static const uint8_t fixed_values[12] = {0x48,0x48,8,8,0x88,0x88,0x88,0x88,0x11,0x11,0,0};
    for (unsigned i=0; i<12; ++i) {
        int result=fun_xtensa_analog_write(0x67,fixed_regs[i],fixed_values[i],budget);
        if (result) return result;
    }
    /* Order follows the original routine, including coefficient6 before5. */
    static const uint8_t pair_regs[8] = {4,12,6,14,20,28,22,30};
    static const uint8_t coefficient_index[8] = {0,1,2,3,4,6,5,7};
    for (unsigned i=0; i<8; ++i) {
        uint8_t value=coefficients[coefficient_index[i]];
        int result=fun_xtensa_analog_write(0x67,pair_regs[i],value,budget);
        if (result) return result;
        result=fun_xtensa_analog_write(0x67,(uint8_t)(pair_regs[i]+1u),value,budget);
        if (result) return result;
    }
    int result=fun_xtensa_analog_write(0x67,56,0xff,budget);
    if (result) return result;
    result=fun_xtensa_analog_update(0x67,2,3,2,1,budget);
    if (result) return result;
    result=fun_xtensa_analog_write(0x62,0,0xa8,budget);
    if (result) return result;
    result=fun_xtensa_analog_write(0x62,11,0x48,budget);
    if (result) return result;
    return fun_xtensa_analog_write(0x62,2,0x88,budget);
}
#endif
#endif

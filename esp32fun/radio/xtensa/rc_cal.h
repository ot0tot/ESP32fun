/* SPDX-License-Identifier: Apache-2.0 */
/* Behavioral C reconstruction of S3 get_rc_dout and rc_cal from the pinned
 * Apache-2.0 libphy.a (phy_analog_cal.o). No original source header is embedded
 * in the input object. Source references in docs/radio-sources.json.
 * Changes: bounded source analog transactions, explicit result values, and
 * exact integer/rational coefficient math instead of software double helpers.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_XTENSA_RC_CAL_H
#define FUN_XTENSA_RC_CAL_H
#include <stdint.h>

static inline int fun_xtensa_rc_coefficients(unsigned code, unsigned variant, uint8_t out[8])
{
    if (code > 63u || variant > 1u || !out) return -2;
    unsigned n = 82u*(code+56u);
    unsigned raw[8] = {n/190u, n/(variant ? 155u : 190u), n/410u,
                       n/(variant ? 355u : 410u), n/260u, n/312u,
                       (5u*n)/988u, n/312u};
    for (unsigned i = 0; i < 8; ++i) {
        int value = (int)raw[i]-8;
        out[i] = (uint8_t)(value < 2 ? 2 : value > 63 ? 63 : value);
    }
    return 0;
}

#ifdef ESP32FUN_ESP32S3
#include "analog.h"
#ifndef FX_DELAY_US
#define FX_DELAY_US(us) Delay_Us(us)
extern void Delay_Us(uint32_t us);
#endif
/* Measure the RC code only. Other RF PLL, TXDC/IQ and gain calibration is not
 * implied. The successful sequence leaves reference-mode setup as in the
 * source routine and clears the measurement trigger and bias measurement bit.
 * On a bus timeout, stop and recover the controller rather than issuing more
 * commands against a potentially active transaction. No ROM PHY helpers. */
static inline int fun_xtensa_rc_measure(unsigned mode, uint8_t *code, unsigned budget)
{
    if (!code || mode > 255u || budget < 2u) return -2;
    int result;
#define FX_RC_UPDATE(block, reg, msb, lsb, val) do { \
    result = fun_xtensa_analog_update(block, reg, msb, lsb, val, budget); \
    if (result) return result; \
} while (0)
    FX_RC_UPDATE(0x6a, 2, 6, 5, 2);
    FX_RC_UPDATE(0x6a, 6, 4, 0, 2);
    FX_RC_UPDATE(0x6a, 4, 7, 4, mode == 1u ? 7u : mode == 2u ? 6u : 11u);
    FX_RC_UPDATE(0x61, 8, 2, 2, 1);
    FX_RC_UPDATE(0x6a, 4, 0, 0, 1);
    FX_RC_UPDATE(0x6a, 4, 3, 3, 0);
    FX_RC_UPDATE(0x6a, 4, 3, 3, 1);
    FX_DELAY_US(100);
    uint8_t measured;
    result = fun_xtensa_analog_read(0x6a, 5, &measured, budget);
    if (result) return result;
    FX_RC_UPDATE(0x61, 8, 2, 2, 0);
    FX_RC_UPDATE(0x6a, 4, 0, 0, 0);
#undef FX_RC_UPDATE
    *code = measured & 63u;
    return 0;
}
#endif
#endif

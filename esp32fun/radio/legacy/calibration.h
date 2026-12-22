/* SPDX-License-Identifier: Apache-2.0 */
/* Behavioral reconstruction of C2 ram_rfpll_set_freq and C3 rfpll_set_freq,
 * get_rc_dout/rc_cal in the pinned libphy.a references. No executable archive
 * bytes or calibration snapshots are embedded. Original archives supply no
 * source opening headers; exact archive/object/license hashes are recorded in
 * docs/radio-sources.json. Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_LEGACY_RADIO_CALIBRATION_H
#define FUN_LEGACY_RADIO_CALIBRATION_H
#include <stdint.h>

static inline int legacy_c3_sdm(unsigned mhz, unsigned crystal_mode, int offset_khz, uint8_t out[3])
{
    static const unsigned crystals[3] = {26, 32, 48};
    if (!out || mhz < 2400u || mhz > 2500u || crystal_mode > 3u ||
        offset_khz < -1000 || offset_khz > 1000) return -2;
    unsigned xtal = crystal_mode ? crystals[crystal_mode-1u] : 40u;
    uint32_t divisor = xtal * 3000u;
    uint32_t rest = (uint32_t)((int32_t)(mhz*1000u)+offset_khz)*4u - divisor*32u;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned part = rest/divisor;
        if (part > 255u) return -2;
        out[i] = (uint8_t)part;
        rest = (rest-part*divisor)*256u;
    }
    return 0;
}

static inline int legacy_c2_sdm(unsigned mhz, unsigned crystal_mode, int offset_khz, uint8_t out[5])
{
    if (!out || mhz < 2400u || mhz > 2500u || crystal_mode > 2u ||
        offset_khz < -1000 || offset_khz > 1000) return -2;
    unsigned xtal = crystal_mode == 1u ? 26u : crystal_mode == 2u ? 32u : 40u;
    /* Match RV32 signed offset truncation, then the unsigned synthesizer divide. */
    int32_t offset = (int32_t)(((int64_t)offset_khz * 1048576)/1000);
    uint32_t word = ((mhz << 20) + (uint32_t)offset)/(xtal*3u) - 0x01000000u;
    out[0] = (uint8_t)(word & 7u);
    out[1] = (uint8_t)(word >> 3);
    out[2] = (uint8_t)(word >> 11);
    out[3] = (uint8_t)(word >> 19);
    out[4] = (uint8_t)((word >> 27) & 1u);
    return 0;
}

static inline int legacy_c3_rc_coefficients(unsigned code, unsigned variant, uint8_t out[8])
{
    if (!out || code > 63u || variant > 1u) return -2;
    /* C3 LC2 is156.0; S3 uses197.6 and must not use this table. */
    unsigned denominators[8] = {190u, variant ? 155u : 190u, 410u,
        variant ? 355u : 410u, 260u, 312u, 156u, 312u};
    unsigned scale = 82u*(code+56u);
    for (unsigned i = 0; i < 8; ++i) {
        int value = (int)(scale/denominators[i])-8;
        out[i] = (uint8_t)(value < 2 ? 2 : value > 63 ? 63 : value);
    }
    return 0;
}

#ifdef FUN_LEGACY_C3_ANALOG_H
static inline int legacy_c3_rc_measure(unsigned crystal_mode, void (*delay_us)(uint32_t), uint8_t *out)
{
    static const uint8_t timing[4] = {11, 7, 6, 13};
    if (!out || !delay_us || crystal_mode > 3u) return -2;
    /* Source get_rc_dout sequence. Save every changed analog byte so a failed
     * diagnostic does not silently leave a measurement path enabled. */
    uint8_t saved2=0, saved4=0, saved6=0, bias=0;
    int result = legacy_c3_read(LEGACY_ROUTE_PHY, 0x6a, 2, &saved2);
    if (result) return result;
    if ((result=legacy_c3_read(LEGACY_ROUTE_PHY, 0x6a, 4, &saved4)) ||
        (result=legacy_c3_read(LEGACY_ROUTE_PHY, 0x6a, 6, &saved6)) ||
        (result=legacy_c3_read(LEGACY_ROUTE_PHY, 0x61, 8, &bias))) return result;
    uint8_t measured = 0;
    if (!(result=legacy_c3_mask_write(0x6a,2,6,5,2)) &&
        !(result=legacy_c3_mask_write(0x6a,6,4,0,2)) &&
        !(result=legacy_c3_mask_write(0x6a,4,7,4,timing[crystal_mode])) &&
        !(result=legacy_c3_mask_write(0x61,8,2,2,1)) &&
        !(result=legacy_c3_mask_write(0x6a,4,0,0,1)) &&
        !(result=legacy_c3_mask_write(0x6a,4,3,3,0)) &&
        !(result=legacy_c3_mask_write(0x6a,4,3,3,1))) {
        delay_us(100);
        uint8_t raw = 0;
        result = legacy_c3_read(LEGACY_ROUTE_PHY,0x6a,5,&raw);
        if (!result) measured = raw & 63u;
    }
    /* A busy timeout requires controller recovery; further transactions could
     * conflict with the still-active command, so leave state for diagnosis. */
    if (result == LEGACY_BUS_TIMEOUT) return result;
    int restore = legacy_c3_write(LEGACY_ROUTE_PHY,0x61,8,bias);
    if (!restore) restore=legacy_c3_write(LEGACY_ROUTE_PHY,0x6a,4,saved4);
    if (!restore) restore=legacy_c3_write(LEGACY_ROUTE_PHY,0x6a,6,saved6);
    if (!restore) restore=legacy_c3_write(LEGACY_ROUTE_PHY,0x6a,2,saved2);
    if (!result && !restore) *out = measured;
    return result ? result : restore;
}
#endif
#endif

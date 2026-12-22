/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of classic pre-calibration setup in licensed libphy.a:
 * i2c_bias_init, reg_init_begin, fe_reg_init, i2cmst_reg_init, rfpll_1p2_opt and
 * phy_i2c_init's register programming. See docs/radio-sources.json for exact inputs.
 * No reference archive or ROM radio function is called. Full license:
 * ../../../licenses/Apache-2.0.txt.
 *
 * This is one cold-start phase, not RF calibration. Serialized analog writes
 * replace the reference's parallel-master batches; settling and resulting
 * RF behavior still need qualification. BT filter/calibration parameter setup
 * and the RF PLL/calibration stages are deliberately separate dependencies. */
#ifndef ESP32_RADIO_PRECAL_H
#define ESP32_RADIO_PRECAL_H
#include "analog.h"

static inline void esp32_radio_fe_setup(void)
{
    esp32_radio_update(0x3ff460a0u, 0x01000000u, 0x01000000u);
    esp32_radio_update(0x3ff45114u, 0x200u, 0x200u);
    esp32_radio_update(0x3ff450dcu, 0xc0000000u, 0xc0000000u);
    esp32_radio_update(0x3ff450d8u, 0x02000000u, 0x02000000u);
    esp32_radio_update(0x3ff460b8u, 0x20000000u, 0x20000000u);
    esp32_radio_update(0x3ff4609cu, 0x4000u, 0x4000u);
    esp32_radio_update(0x3ff4604cu, 0xff00u, 0xc800u);
}
static inline void esp32_radio_i2cmst_setup(void)
{
    esp32_radio_update(0x3ff4e0c4u, 0x000f0000u, 0x00020000u);
    esp32_radio_update(0x3ff4e0c4u, 0x00f00000u, 0x00400000u);
    esp32_radio_update(0x3ff4e0c4u, 0x01000000u, 0x01000000u);
    esp32_radio_update(0x3ff4e0c4u, 0x40000000u, 0x40000000u);
    esp32_radio_update(0x3ff4e0c4u, 0x20000000u, 0);
    esp32_radio_update(0x3ff4e0c4u, 0x7c00u, 0x2400u);
}

static inline int esp32_radio_precal(unsigned polls, uint8_t *regulator_out)
{
    if (!regulator_out || polls < 2u) return ESP32_ANALOG_INVALID;
    /* Analog software owner: stop hardware channel updates before hosts 0/1.
     * Bound the reference's wait for a live hardware frequency transition. */
    while (ESP32_RADIO_READ(0x3ff4e168u) & 0x80000000u) {
        if (ESP32_RADIO_READ(0x3ff4e0c4u) & 0x100u) break;
        if (!polls--) return ESP32_ANALOG_TIMEOUT;
    }
    esp32_radio_update(0x3ff4e0c4u, 0x02000100u, 0x02000000u);
    ESP32_RADIO_DELAY(2);
    uint8_t regulator = 0x26u; /* dreg_1p2_set's pinned initial value */
    int result = esp32_analog_write(106, 2, 2, 0x68, polls);
    if (!result) result = esp32_analog_write(106, 2, 0, regulator, polls);
    if (!result) result = esp32_analog_write(102, 4, 12, 0, polls);
    if (result) return result;
    esp32_radio_update(0x3ff48030u, 0xf8000000u, 0xf8000000u);
    esp32_radio_update(0x3ff66000u, 0x400u, 0x400u);
    esp32_radio_fe_setup();
    esp32_radio_i2cmst_setup();
    static const uint8_t reset_pll[4] = {0x30, 0x80, 0x08, 0x71};
    unsigned differences = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t value = 0;
        result = esp32_analog_read(98, 1, (uint8_t)i, &value, polls);
        if (result) return result;
        differences += value != reset_pll[i];
    }
    if (differences) {
        regulator = 0x2au;
        result = esp32_analog_write(106, 2, 0, regulator, polls);
        if (result) return result;
    }
    uint8_t pll10 = 0, pll11 = 0, pll9 = 0;
    result = esp32_analog_read(102, 4, 10, &pll10, polls);
    if (!result) result = esp32_analog_read(102, 4, 11, &pll11, polls);
    if (!result) result = esp32_analog_read(102, 4, 9, &pll9, polls);
    if (result) return result;
    /* block, host, register, data. These are the actual source-level batches,
     * including preservation of live PLL fields, not a captured MMIO replay. */
    const uint8_t setup[][4] = {
        {99,0,1,0xf3}, {107,2,3,0xa8}, {98,1,3,0x77},
        {98,1,8,0}, {107,2,4,7}, {102,4,10,(uint8_t)((pll10 & 0xcfu)|0x10u)},
        {98,1,10,0xb0}, {107,2,5,8}, {102,4,11,(uint8_t)(pll11 & 0xfeu)},
        {98,1,9,7}, {107,2,6,0xb8}, {98,1,0,0x30}, {107,2,7,0x5d},
        {98,1,4,0xbf}, {107,2,10,0x74},
        {103,1,9,0x71}, {104,3,0,0x63}, {106,2,2,0x68}, {102,4,8,0x21},
        {103,1,11,0x61}, {104,3,1,0x80}, {106,2,0,regulator},
        {102,4,9,(uint8_t)((pll9 & 0xf0u)|4u)}
    };
    for (unsigned i = 0; i < sizeof(setup)/sizeof(setup[0]); ++i) {
        result = esp32_analog_write(setup[i][0], setup[i][1], setup[i][2], setup[i][3], polls);
        if (result) return result;
    }
    *regulator_out = regulator;
    return 0;
}
#endif

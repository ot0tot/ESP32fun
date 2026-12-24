/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of classic internal-I2C register operations observed
 * in Espressif's Apache-2.0 libphy.a, phy_chip_v7_ana.o. No instruction bytes or
 * reference archive are linked. Bounded polling and control restoration replace
 * the unbounded single-owner reference operations. Full source/input hashes:
 * docs/radio-sources.json. Full license: ../../../licenses/Apache-2.0.txt.
 *
 * Cold-initialization owner only: hardware channel updates must be stopped and
 * CPU1/interrupt analog users excluded. This is not a concurrent bus arbiter. */
#ifndef ESP32_RADIO_ANALOG_H
#define ESP32_RADIO_ANALOG_H
#include "io.h"
#define ESP32_ANALOG_COMMAND 0x3ff4e000u
#define ESP32_ANALOG_ENABLE 0x3ff4e044u
#define ESP32_ANALOG_BUSY (1u << 25)
#define ESP32_ANALOG_TIMEOUT (-1)
#define ESP32_ANALOG_INVALID (-2)

static inline uint32_t esp32_analog_block_mask(uint8_t block)
{
    static const uint32_t masks[12] = {
        0x00000800u, 0x00000200u, 0x00000100u, 0x00010000u,
        0x00020000u, 0x00000400u, 0x00008000u, 0,
        0x00002000u, 0x00001000u, 0, 0x00004000u
    };
    return block >= 98u && block <= 109u ? masks[block-98u] : 0;
}

static inline int esp32_analog_transfer(uint8_t block, uint8_t host, uint8_t reg,
                                       uint8_t *value, int write, unsigned polls)
{
    uint32_t mask = esp32_analog_block_mask(block);
    if (!mask || host > 4u || !value || (write != 0 && write != 1) || polls < 2u)
        return ESP32_ANALOG_INVALID;
    uint32_t command_reg = ESP32_ANALOG_COMMAND + 4u*host;
    if (esp32_radio_wait_clear(command_reg, ESP32_ANALOG_BUSY, &polls)) return ESP32_ANALOG_TIMEOUT;
    uint32_t saved = ESP32_RADIO_READ(ESP32_ANALOG_ENABLE);
    uint32_t enabled = ((saved & 0xfffc00ffu) | 0x0003f000u) & ~mask;
    ESP32_RADIO_WRITE(ESP32_ANALOG_ENABLE, enabled);
    /* Classic read has no C3-style bit26. This difference is intentional. */
    uint32_t command = block | ((uint32_t)reg << 8);
    if (write) command |= (1u << 24) | ((uint32_t)*value << 16);
    ESP32_RADIO_WRITE(command_reg, command);
    if (esp32_radio_wait_clear(command_reg, ESP32_ANALOG_BUSY, &polls))
        return ESP32_ANALOG_TIMEOUT; /* Leave active block powered on for recovery. */
    if (!write) *value = (uint8_t)(ESP32_RADIO_READ(command_reg) >> 16);
    ESP32_RADIO_WRITE(ESP32_ANALOG_ENABLE, saved);
    return 0;
}
static inline int esp32_analog_read(uint8_t block, uint8_t host, uint8_t reg,
                                   uint8_t *value, unsigned polls)
{
    return esp32_analog_transfer(block, host, reg, value, 0, polls);
}
static inline int esp32_analog_write(uint8_t block, uint8_t host, uint8_t reg,
                                    uint8_t value, unsigned polls)
{
    return esp32_analog_transfer(block, host, reg, &value, 1, polls);
}
#endif

/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Adapted from ESP-IDF phy_init.c and classic clk_gate_ll.h. Changes: one
 * bare-metal owner, opposing force bits made mutually exclusive, explicit
 * control-word preservation and readback. No SDK runtime or reference archive.
 * Full license: ../../../licenses/Apache-2.0.txt. See docs/radio-sources.json. */
#ifndef ESP32_RADIO_POWER_H
#define ESP32_RADIO_POWER_H
#include "io.h"
#define ESP32_RADIO_POWER 0x3ff48084u
#define ESP32_RADIO_ISOLATION 0x3ff48088u
#define ESP32_RADIO_CLOCK 0x3ff000ccu
#define ESP32_RADIO_RESET 0x3ff000d0u
#define ESP32_RADIO_POWER_MASK ((1u << 18) | (1u << 17))
#define ESP32_RADIO_ISOLATION_MASK ((1u << 29) | (1u << 28))
#define ESP32_RADIO_CLOCK_MASK 0x000007cfu /* common 0x3c9 plus Wi-Fi 0x406 */
#define ESP32_RADIO_RESET_MASK 0x0000021du
typedef struct { uint32_t power, isolation, clock, reset; } esp32_radio_power_state;
static inline esp32_radio_power_state esp32_radio_power_snapshot(void)
{
    esp32_radio_power_state state = {
        ESP32_RADIO_READ(ESP32_RADIO_POWER), ESP32_RADIO_READ(ESP32_RADIO_ISOLATION),
        ESP32_RADIO_READ(ESP32_RADIO_CLOCK), ESP32_RADIO_READ(ESP32_RADIO_RESET)
    };
    return state;
}
static inline void esp32_radio_power_off(void)
{
    esp32_radio_update(ESP32_RADIO_ISOLATION, ESP32_RADIO_ISOLATION_MASK, 1u << 28);
    esp32_radio_update(ESP32_RADIO_POWER, ESP32_RADIO_POWER_MASK, 1u << 17);
    esp32_radio_update(ESP32_RADIO_CLOCK, ESP32_RADIO_CLOCK_MASK, 0);
}
static inline int esp32_radio_power_on(void)
{
    esp32_radio_update(ESP32_RADIO_POWER, ESP32_RADIO_POWER_MASK, 1u << 18);
    ESP32_RADIO_DELAY(10);
    esp32_radio_update(ESP32_RADIO_CLOCK, ESP32_RADIO_CLOCK_MASK, ESP32_RADIO_CLOCK_MASK);
    esp32_radio_update(ESP32_RADIO_RESET, ESP32_RADIO_RESET_MASK, ESP32_RADIO_RESET_MASK);
    esp32_radio_update(ESP32_RADIO_RESET, ESP32_RADIO_RESET_MASK, 0);
    esp32_radio_update(ESP32_RADIO_ISOLATION, ESP32_RADIO_ISOLATION_MASK, 1u << 29);
    esp32_radio_power_state state = esp32_radio_power_snapshot();
    return (state.power & ESP32_RADIO_POWER_MASK) == (1u << 18) &&
           (state.isolation & ESP32_RADIO_ISOLATION_MASK) == (1u << 29) &&
           (state.clock & ESP32_RADIO_CLOCK_MASK) == ESP32_RADIO_CLOCK_MASK &&
           !(state.reset & ESP32_RADIO_RESET_MASK);
}
static inline void esp32_radio_power_restore(esp32_radio_power_state state)
{
    esp32_radio_update(ESP32_RADIO_ISOLATION, ESP32_RADIO_ISOLATION_MASK, 1u << 28);
    esp32_radio_update(ESP32_RADIO_POWER, ESP32_RADIO_POWER_MASK, state.power);
    if (!(state.power & (1u << 17))) ESP32_RADIO_DELAY(10);
    esp32_radio_update(ESP32_RADIO_CLOCK, ESP32_RADIO_CLOCK_MASK, state.clock);
    esp32_radio_update(ESP32_RADIO_RESET, ESP32_RADIO_RESET_MASK, state.reset);
    esp32_radio_update(ESP32_RADIO_ISOLATION, ESP32_RADIO_ISOLATION_MASK, state.isolation);
}
#endif

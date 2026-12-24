/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Isolated final RMW of classic ram_tx_pwctrl_bg_init, with saved ownership.
 * Exact native/ROM/callback evidence and limits: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, power detector, SAR2 setup, PA or TX start is invoked. */
#ifndef ESP32_RADIO_BG_CONTROL_H
#define ESP32_RADIO_BG_CONTROL_H
#include "io.h"
typedef struct {uint32_t saved,actual;unsigned active;} esp32_radio_bg_control_state;
/* Native final normal-PHY control. Its public field name and shared-RX
 * function remain unproven; do not call it a qualified RX clock. Native
 * calls ram_en_pwdet/SAR2 before this RMW; those TX detector operations
 * are intentionally separate. Caller owns stopped MAC and RF-off init. */
static inline int esp32_radio_bg_control_start(esp32_radio_bg_control_state *s)
{
    if(!s||s->active)return -2;
    s->saved=ESP32_RADIO_READ(0x3ff4e060u);s->active=1;
    esp32_radio_update(0x3ff4e060u,2u,2u);
    s->actual=ESP32_RADIO_READ(0x3ff4e060u);
    return (s->actual&2u)?0:-4;
}
/* Stop MAC/RF and restore other users before releasing this normal-PHY
 * control. Preserve every unrelated field, retain ownership on failure. */
static inline int esp32_radio_bg_control_restore(esp32_radio_bg_control_state *s)
{
    if(!s||!s->active)return -2;
    esp32_radio_update(0x3ff4e060u,2u,s->saved);
    s->actual=ESP32_RADIO_READ(0x3ff4e060u);
    if((s->actual&2u)!=(s->saved&2u))return -4;
    s->active=0;return 0;
}
#endif

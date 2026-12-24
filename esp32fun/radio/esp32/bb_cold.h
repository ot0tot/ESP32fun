/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic bb_reg_init and agc_reg_init. Inputs:
 * docs/radio-sources.json. Full license: ../../../licenses/Apache-2.0.txt.
 * Caller snapshots, explicit lifetime and signature checks are additions.
 * Defaults initialize digital BB/AGC only; gain/channel/calibration prerequisites
 * remain separate. No vendor archive or ROM radio controller is called. */
#ifndef ESP32_RADIO_BB_COLD_H
#define ESP32_RADIO_BB_COLD_H
#include "io.h"
static const uint32_t esp32_radio_bb_registers[]={
    0x3ff5cc48u,0x3ff5cce4u,0x3ff5c400u,0x3ff5cd04u,0x3ff5cd08u,
    0x3ff5cc0cu,0x3ff5cc08u,0x3ff5ccdcu,0x3ff5c044u,0x3ff5c024u,
    0x3ff5c094u,0x3ff5cc04u,0x3ff5ccd8u,0x3ff5c004u,0x3ff5c0a4u,
    0x3ff5c0c4u,0x3ff5c030u,0x3ff5c02cu,0x3ff5c018u,0x3ff5c01cu,
    0x3ff5c028u,0x3ff5c0f8u,0x3ff5c038u,0x3ff5c088u,0x3ff5c104u,0x3ff5c07cu};
#define ESP32_RADIO_BB_REG_COUNT (sizeof(esp32_radio_bb_registers)/sizeof(esp32_radio_bb_registers[0]))
typedef struct {uint32_t saved[ESP32_RADIO_BB_REG_COUNT];unsigned active;} esp32_radio_bb_state;
static inline int esp32_radio_bb_start(esp32_radio_bb_state *s)
{
    if(!s||s->active)return -2;
    for(unsigned n=0;n<ESP32_RADIO_BB_REG_COUNT;++n)s->saved[n]=ESP32_RADIO_READ(esp32_radio_bb_registers[n]);
    s->active=1;
    /* bb_reg_init: detector, decoder and restart defaults. */
    ESP32_RADIO_WRITE(0x3ff5cc48u,0x170433afu);
    esp32_radio_update(0x3ff5cce4u,0x00400000u,0);
    esp32_radio_update(0x3ff5c400u,0x60ffu,0x60a5u);
    ESP32_RADIO_WRITE(0x3ff5cd04u,0x51510556u);ESP32_RADIO_WRITE(0x3ff5cd08u,0x51510556u);
    ESP32_RADIO_WRITE(0x3ff5cc0cu,0x001241fcu);ESP32_RADIO_WRITE(0x3ff5cc08u,0x090b4d20u);
    ESP32_RADIO_WRITE(0x3ff5ccdcu,0x0195c83cu);
    esp32_radio_update(0x3ff5c044u,0x01ff0000u,0x01fb0000u);
    esp32_radio_update(0x3ff5c024u,0x0003fe00u,0x00036800u);
    ESP32_RADIO_WRITE(0x3ff5c094u,0x01b8dd03u);
    esp32_radio_update(0x3ff5cc04u,0x1fcu,0x2cu);ESP32_RADIO_WRITE(0x3ff5ccd8u,0x186u);
    /* agc_reg_init: preserve unrelated fields and the native strobe edges. */
    esp32_radio_update(0x3ff5c004u,0x10000u,0);
    esp32_radio_update(0x3ff5c0a4u,0x3f80u,0x1e00u);esp32_radio_update(0x3ff5c0a4u,0x7fu,0x3cu);
    ESP32_RADIO_WRITE(0x3ff5c0c4u,0x6450403fu);ESP32_RADIO_WRITE(0x3ff5c030u,0x03c1a4d5u);
    ESP32_RADIO_WRITE(0x3ff5c094u,0x01b8dd03u);ESP32_RADIO_WRITE(0x3ff5c02cu,0x324048feu);
    esp32_radio_update(0x3ff5c02cu,0x800000u,0x800000u);esp32_radio_update(0x3ff5c02cu,0x800000u,0);
    esp32_radio_update(0x3ff5c018u,7u,4u);esp32_radio_update(0x3ff5c018u,0x40000000u,0x40000000u);
    esp32_radio_update(0x3ff5c01cu,255u,0xbfu);esp32_radio_update(0x3ff5c028u,511u,0x1bau);
    esp32_radio_update(0x3ff5c0f8u,0x3fe00u,0x37400u);esp32_radio_update(0x3ff5c038u,0x08000000u,0);
    esp32_radio_update(0x3ff5c088u,255u,5u);esp32_radio_update(0x3ff5c104u,0x8000u,0);
    esp32_radio_update(0x3ff5c07cu,0x00ff0000u,0x009c0000u);
    return ESP32_RADIO_READ(0x3ff5cc48u)==0x170433afu&&ESP32_RADIO_READ(0x3ff5c02cu)==0x324048feu?0:-4;
}
static inline int esp32_radio_bb_restore(esp32_radio_bb_state *s)
{
    if(!s||!s->active)return -2;
    for(unsigned n=ESP32_RADIO_BB_REG_COUNT;n;--n)ESP32_RADIO_WRITE(esp32_radio_bb_registers[n-1],s->saved[n-1]);
    s->active=0;return 0;
}
#endif

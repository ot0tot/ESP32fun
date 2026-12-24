/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of reset_rf_dig, force_txrxoff, rc_cal and
 * bb_bss_cbw40_ana in the pinned classic libphy.a. Assembly counted loops and
 * arguments checked independently of decompiler output. Changes: finite bus
 * waits, explicit caller-owned calibration state and bandwidth inputs; no
 * vendor archive/ROM controller calls. Full license:
 * ../../../licenses/Apache-2.0.txt. See docs/radio-sources.json. */
#ifndef ESP32_RADIO_CALIBRATION_H
#define ESP32_RADIO_CALIBRATION_H
#include "analog.h"
#include "state.h"
static inline int esp32_analog_update(uint8_t block,uint8_t host,uint8_t reg,
                                      uint8_t mask,uint8_t value,unsigned polls)
{
    uint8_t old=0;
    int result=esp32_analog_read(block,host,reg,&old,polls);
    if(result) return result;
    return esp32_analog_write(block,host,reg,(uint8_t)((old & ~mask)|(value & mask)),polls);
}
static inline void esp32_radio_force_off(int enabled)
{
    if(enabled) {
        esp32_radio_update(0x3ff460a0u,0x3000u,0x2000u); ESP32_RADIO_DELAY(1);
        esp32_radio_update(0x3ff460a0u,0x0c00u,0x0800u); ESP32_RADIO_DELAY(1);
        esp32_radio_update(0x3ff460a0u,0x0300u,0x0200u); ESP32_RADIO_DELAY(1);
    } else {
        esp32_radio_update(0x3ff460a0u,0x0c00u,0);
        esp32_radio_update(0x3ff460a0u,0x0300u,0);
        esp32_radio_update(0x3ff460a0u,0x3000u,0);
    }
}
static inline void esp32_radio_reset_digital(void)
{
    esp32_radio_update(0x3ff5c01cu,0x00ff0000u,0x007f0000u);
    esp32_radio_update(0x3ff5c038u,0x04000000u,0x04000000u);
    esp32_radio_update(0x3ff5c030u,0x30u,0);
    esp32_radio_update(0x3ff5c080u,1u,1u);
    esp32_radio_update(0x3ff00024u,2u,0);
    esp32_radio_update(0x3ff000d0u,3u,3u); ESP32_RADIO_DELAY(1);
    esp32_radio_update(0x3ff000d0u,3u,0);
    esp32_radio_update(0x3ff48030u,0xd8000000u,0); ESP32_RADIO_DELAY(1);
    esp32_radio_force_off(1);
}
static inline uint8_t esp32_radio_filter_cap(unsigned numerator,unsigned divisor,unsigned minimum)
{
    /* Legal RC observations are 0..63, hence all numerators exceed 57*divisor.
     * Replaces the reference's compiler magic multiplies with exact division. */
    unsigned code=(numerator/divisor-57u)/10u;
    return (uint8_t)(code<minimum?minimum:(code>127u?127u:code));
}
static inline int esp32_radio_rc_calibrate(esp32_phy_sleep_state *state,
    unsigned crystal_select,unsigned txband,unsigned txband40,unsigned polls)
{
    if(!state || crystal_select>2u || !txband || txband>255u || !txband40 || txband40>255u) return -2;
    /* Avoid unsigned underflow outside the pinned PHY bandwidth domain. */
    if(txband>255u || 56u*750u/txband<57u || 56u*620u/txband40<57u) return -2;
    int result;
#define RC_UPDATE(b,h,r,m,v) do { result=esp32_analog_update(b,h,r,m,v,polls); if(result) return result; } while(0)
#define RC_WRITE(b,h,r,v) do { result=esp32_analog_write(b,h,r,(uint8_t)(v),polls); if(result) return result; } while(0)
    RC_UPDATE(106,2,6,0x1f,2);
    RC_UPDATE(106,2,0,0x30,0x20);
    RC_UPDATE(106,2,4,0xf0,crystal_select==0u?0xb0:(crystal_select==1u?0x70:0x60));
    RC_UPDATE(104,3,1,0x20,0x20);
    RC_UPDATE(106,2,4,1,1);
    RC_UPDATE(106,2,4,8,0); RC_UPDATE(106,2,4,8,8);
    ESP32_RADIO_DELAY(100);
    uint8_t raw=0;
    result=esp32_analog_read(106,2,5,&raw,polls); if(result) return result;
    raw &= 63u;
    RC_UPDATE(104,3,1,0x20,0);
    RC_UPDATE(106,2,4,1,0);
    unsigned rc=raw+56u;
    state->rc_dout=raw;
    state->filter_dcap_wifi[0]=esp32_radio_filter_cap(rc*750u,txband,2);
    state->filter_dcap_wifi[1]=esp32_radio_filter_cap(rc*750u,95u,14);
    state->filter_dcap_wifi[2]=esp32_radio_filter_cap(rc*620u,txband40,2);
    state->filter_dcap_wifi[3]=esp32_radio_filter_cap(rc*620u,195u,14);
    state->filter_dcap_bt[0]=state->filter_dcap_bt[1]=esp32_radio_filter_cap(rc*400u,30u,2);
    const uint8_t *w=state->filter_dcap_wifi,*b=state->filter_dcap_bt;
    RC_WRITE(103,1,3,w[0]-2); RC_WRITE(103,1,4,w[0]); RC_WRITE(103,1,10,0x10);
    RC_WRITE(103,1,1,(w[1]+10u)|0x80u); RC_WRITE(103,1,2,(w[1]+10u)|0x80u); RC_WRITE(103,1,9,0x71);
    RC_WRITE(103,1,7,b[0]-2); RC_WRITE(103,1,8,b[0]);
    RC_WRITE(103,1,5,b[1]-2); RC_WRITE(103,1,6,b[1]);
    state->param_flag |= 0x00800000u;
#undef RC_UPDATE
#undef RC_WRITE
    return 0;
}
#endif

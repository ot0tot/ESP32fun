/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic RX digital controls from phy_reg_init,
 * phy_set_bbfreq_init, opt_11b_resart, rx_11b_opt, enable_wifi_agc,
 * ram_enable_agc, ram_set_rxclk_en, force_txrxoff, ram_pbus_force_mode and
 * ram_spur_coef_cfg's channel-dependent BB reference (not its spur notches).
 * ROM noise_floor_auto_set is independently reduced to four explicit RMWs;
 * pinned input hashes and dispatch evidence are in docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No radio archives, ROM controller calls, captures or calibration replay. */
#ifndef ESP32_RADIO_RX_CONTROLS_H
#define ESP32_RADIO_RX_CONTROLS_H
#include "io.h"
typedef struct {uint32_t address,mask;} esp32_radio_rx_control_field;
static const esp32_radio_rx_control_field esp32_radio_rx_control_fields[]={
    {0x3ff5d040u,0x80000000u},{0x3ff5d03cu,0xffffffffu},
    {0x3ff5ccb8u,0xe0000000u},{0x3ff5c85cu,15u},{0x3ff5cc48u,0x00ffffffu},
    {0x3ff5c018u,0x10807ff0u},{0x3ff5d044u,1u},{0x3ff5d050u,1u},
    {0x3ff5c030u,0x0003f930u},{0x3ff5c11cu,0xffffffffu},{0x3ff5c120u,0xffffffffu},
    {0x3ff5c0a0u,0x00ff0000u},{0x3ff5c01cu,0x00ff0000u},
    {0x3ff5c094u,0x0000fe00u},{0x3ff5c0f0u,255u},{0x3ff5c0b8u,0x800u},
    {0x3ff5c044u,0x01ff3f00u},{0x3ff5c124u,0x0000fc0fu},
    {0x3ff5c804u,0xf000u},{0x3ff5c104u,0x1ffu},
    {0x3ff5c080u,1u},{0x3ff5c038u,0x04000000u},
    {0x3ff460a0u,0xff00u},{0x3ff46094u,1u},{0x3ff4609cu,0x08000000u},
    {0x3ff5c02cu,0xff800000u}
};
#define ESP32_RADIO_RX_CONTROL_COUNT (sizeof(esp32_radio_rx_control_fields)/sizeof(esp32_radio_rx_control_fields[0]))
typedef struct {
    uint32_t saved[ESP32_RADIO_RX_CONTROL_COUNT],failed_address;
    unsigned active;
} esp32_radio_rx_controls_state;
/* ram_spur_coef_cfg's final operation scales the BB reference to the live
 * channel. bb_reg_init supplies exponent23, but its coefficient is channel6.
 * Own only the low24 bits; the outer RX owner saves/restores this field.
 * Reject a different exponent rather than generalize native signed shifts. */
static inline int esp32_radio_rx_channel_reference(unsigned channel)
{
    if(channel<1u||channel>14u)return -2;
    uint32_t before=ESP32_RADIO_READ(0x3ff5cc48u);
    if(((before>>24)&31u)!=23u)return -3;
    unsigned mhz=channel==14u?2484u:2407u+5u*channel;
    uint32_t coefficient=(80u<<23)/mhz;
    esp32_radio_update(0x3ff5cc48u,0x00ffffffu,coefficient);
    return (ESP32_RADIO_READ(0x3ff5cc48u)&0x00ffffffu)==coefficient?0:-4;
}
/* Native ram_set_noise_floor, with sense compensation0. BB startup uses
 * -384quarter-dB units; measured calibration is separate. Own bits4..14,
 * preserve every other control, and retain the native two-write order. */
static inline void esp32_radio_rx_noise_floor(int quarter_db)
{
    if(quarter_db < -392)quarter_db=-392;
    if(quarter_db > -352)quarter_db=-352;
    esp32_radio_update(0x3ff5c018u,0x7fe0u,((uint32_t)quarter_db&1023u)<<5);
    esp32_radio_update(0x3ff5c018u,0x10u,0x10u);
}
/* Native noise_check_loop with scan compensation disabled. RF/BB and the
 * outer RX-control owner must be active; call between packet transactions.
 * Latch the automatic detector, reject values outside its native validity
 * window, then apply the native asymmetric smoothing and four-unit deadband.
 * No wait, saved board value or interrupt/controller callback is involved. */
static inline int esp32_radio_rx_noise_track(int *current,int *applied)
{
    if(!current||!applied||current==applied||*current < -392||*current > -352||
       *applied < -392||*applied > -352)return -2;
    esp32_radio_update(0x3ff5d044u,1u,0);
    esp32_radio_update(0x3ff5d050u,1u,1u);
    esp32_radio_update(0x3ff5c018u,0x08000000u,0x08000000u);
    esp32_radio_update(0x3ff5c018u,0x08000000u,0);
    unsigned raw=ESP32_RADIO_READ(0x3ff5c050u)&1023u;int result=-1;
    if(raw>=621u&&raw<=683u){
        int measured=(int)raw-1024;
        if(measured < -392)measured=-392;
        if(measured > -352)measured=-352;
        int next=*current,sum=0;
        if(next<measured)sum=next*3+measured;
        else if(measured<next){
            if(measured>=next-16)sum=measured*3+next;
            else next-=12;
        }
        /* Native signed adjustment implements floor((sum+1)/4); sum is
         * negative throughout these bounds. Avoid implementation-defined >>. */
        if(sum)next=-((-sum+2)/4);
        *current=next;result=0;
        if(next < *applied-4||next > *applied+4){
            esp32_radio_rx_noise_floor(next);*applied=next;result=1;
        }
    }
    esp32_radio_update(0x3ff5d044u,1u,1u);return result;
}
/* Native IQ-estimator primitives and ram_dc_iq_est mean scaling, reduced to
 * a finite, receive-only diagnostic. Caller owns forced RX clocks/PBUS and
 * stopped MAC DMA/TX. Leave outputs untouched on failure and restore every
 * changed estimator control; never enter over an already active estimator.
 * These ADC means are not a DC calibration or a sensitivity measurement. */
static inline int esp32_radio_rx_dc_mean(unsigned samples,unsigned polls,int32_t mean[3])
{
    if(!mean||!samples||samples>32767u||!polls)return -2;
    uint32_t saved=ESP32_RADIO_READ(0x3ff4607cu);
    if(saved&3u)return -3;
    uint32_t select=ESP32_RADIO_READ(0x3ff46060u);int result=-1;int32_t measured[3]={0};
    esp32_radio_update(0x3ff46060u,0x0c000000u,0x04000000u);
    esp32_radio_update(0x3ff4607cu,0x00180000u,0x00100000u);
    esp32_radio_update(0x3ff4607cu,0x1fffcu,samples<<2);
    esp32_radio_update(0x3ff4607cu,1u,1u);ESP32_RADIO_DELAY(1);
    esp32_radio_update(0x3ff4607cu,2u,2u);
    while(polls--){
        if(ESP32_RADIO_READ(0x3ff4607cu)&0x80000000u){
            for(unsigned i=0;i<2;++i){
                int64_t sum=(int32_t)ESP32_RADIO_READ(0x3ff460dcu+4u*i);
                /* Match the native arithmetic shift, then signed division. */
                int64_t scaled=sum<0?-((-sum+63)/64):sum/64;
                measured[i]=(int32_t)(scaled/(int64_t)(samples+1u));
            }
            int64_t power=(int32_t)ESP32_RADIO_READ(0x3ff460e4u);
            power=(power/(int64_t)(samples+1u))*8-(int64_t)measured[0]*measured[0]-(int64_t)measured[1]*measured[1];
            measured[2]=power<=0?0:power>0x7fffffffLL?0x7fffffff:(int32_t)power;
            result=0;break;
        }
        ESP32_RADIO_DELAY(1);
    }
    esp32_radio_update(0x3ff4607cu,2u,0);ESP32_RADIO_DELAY(1);
    esp32_radio_update(0x3ff4607cu,1u,0);
    esp32_radio_update(0x3ff4607cu,0x0019fffcu,saved);
    esp32_radio_update(0x3ff46060u,0x0c000000u,select);
    if((ESP32_RADIO_READ(0x3ff4607cu)&0x0019ffffu)!=(saved&0x0019ffffu)||
       (ESP32_RADIO_READ(0x3ff46060u)&0x0c000000u)!=(select&0x0c000000u))return -4;
    if(!result){for(unsigned i=0;i<3u;++i)mean[i]=measured[i];}
    return result;
}
/* The SDK enables a BB-watchdog ISR after coex disables hardware recovery.
 * The polling Wi-Fi adapter instead uses the native hardware-reset option.
 * Clear stale timeout state first. Caller owns bit31 through RX/coex state;
 * bit29 is a native clear command, not persistent configuration to replay. */
static inline void esp32_radio_rx_watchdog_auto(void)
{
    esp32_radio_update(0x3ff5d040u,0x20000000u,0x20000000u);
    esp32_radio_update(0x3ff5d040u,0x80000000u,0x80000000u);
}
/* Prerequisites: source FE/pre-calibration, CPU/APB80, stable channel/PLL,
 * source PBUS program, BB/AGC defaults and explicit RX gain entries/max.
 * RX and TX DMA must be stopped before start/restore. The outer PBUS force
 * owner remains alive: restore THIS stage before restoring PBUS/BB/power.
 * The TX background-power dispatch+1a4 is deliberately absent. The+78
 * dispatch is RX noise-floor automation, not a measured noise calibration. */
static inline int esp32_radio_rx_controls_start(esp32_radio_rx_controls_state *s,unsigned polls)
{
    if(!s||s->active||!polls)return -2;
    if((ESP32_RADIO_READ(0x3ff00024u)&0x10000002u)!=0x10000002u)return -3;
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return -1;
    for(unsigned i=0;i<ESP32_RADIO_RX_CONTROL_COUNT;++i)
        s->saved[i]=ESP32_RADIO_READ(esp32_radio_rx_control_fields[i].address);
    s->active=1;s->failed_address=0;
    esp32_radio_update(0x3ff5d040u,0x80000000u,0x80000000u);
    ESP32_RADIO_WRITE(0x3ff5d03cu,0x401800aau);
    /* phy_set_bbfreq_init(true): CCK 11b reference and RX frequency defaults. */
    esp32_radio_update(0x3ff5ccb8u,0xe0000000u,0x20000000u);
    esp32_radio_update(0x3ff5c85cu,15u,0);
    /* ROM noise_floor_auto_set: original APB aliases6001c018/6001d044/50. */
    esp32_radio_update(0x3ff5c018u,0x00800000u,0x00800000u);
    esp32_radio_update(0x3ff5c018u,0x10000000u,0x10000000u);
    esp32_radio_update(0x3ff5d044u,1u,1u);esp32_radio_update(0x3ff5d050u,1u,1u);
    esp32_radio_rx_noise_floor(-384);
    esp32_radio_update(0x3ff5c030u,0x3f800u,0x1a000u);
    ESP32_RADIO_WRITE(0x3ff5c11cu,0xe000u);ESP32_RADIO_WRITE(0x3ff5c120u,0x1e101e1cu);
    /* Native opt_11b_resart and rx_11b_opt(true), preserving unrelated bits. */
    esp32_radio_update(0x3ff5c0a0u,0x00ff0000u,0x00800000u);
    esp32_radio_update(0x3ff5c01cu,0x00ff0000u,0x000c0000u);
    esp32_radio_update(0x3ff5c094u,0xfe00u,0xdc00u);
    esp32_radio_update(0x3ff5c0f0u,255u,128u);esp32_radio_update(0x3ff5c0b8u,0x800u,0x800u);
    esp32_radio_update(0x3ff5c044u,0x01ff0000u,0x01ff0000u);
    esp32_radio_update(0x3ff5c044u,0x3f00u,0x2100u);
    esp32_radio_update(0x3ff5c124u,0xfc00u,0x8400u);esp32_radio_update(0x3ff5c124u,15u,3u);
    esp32_radio_update(0x3ff5c804u,0xf000u,0x9000u);esp32_radio_update(0x3ff5c104u,0x1ffu,0x1e2u);
    /* Normal RX uses automatic clocks. Native set_rx_gain_cal_dc alone
     * forces these clocks on, then calls dispatch+0x40(false) on exit. */
    esp32_radio_update(0x3ff460a0u,0xc000u,0); /* ram_set_rxclk_en(false) */
    /* force_txrxoff(false), in native three-write order. */
    esp32_radio_update(0x3ff460a0u,0x0c00u,0);esp32_radio_update(0x3ff460a0u,0x0300u,0);
    esp32_radio_update(0x3ff460a0u,0x3000u,0);
    /* ram_pbus_force_mode(false): release software force; pulse BB update. */
    esp32_radio_update(0x3ff46094u,1u,0);esp32_radio_update(0x3ff4609cu,0x08000000u,0);
    ESP32_RADIO_DELAY(1);
    esp32_radio_update(0x3ff5c02cu,0xff000000u,0x32000000u);
    esp32_radio_update(0x3ff5c02cu,0x00800000u,0x00800000u);ESP32_RADIO_DELAY(2);
    esp32_radio_update(0x3ff5c02cu,0x00800000u,0);
    /* Whole-Wi-Fi enable and independent RAM AGC stop bit. */
    esp32_radio_update(0x3ff5c080u,1u,0);esp32_radio_update(0x3ff5c030u,0x30u,0x10u);
    esp32_radio_update(0x3ff5c01cu,0x00ff0000u,0x000c0000u);
    esp32_radio_update(0x3ff5c038u,0x04000000u,0x04000000u);
    esp32_radio_update(0x3ff5c030u,0x100u,0);
    static const esp32_radio_rx_control_field signatures[]={
        {0x3ff5ccb8u,0xe0000000u},{0x3ff5c85cu,15u},
        {0x3ff460a0u,0xff00u},{0x3ff46094u,1u},{0x3ff4609cu,0x08000000u},
        {0x3ff5c030u,0x130u},{0x3ff5c080u,1u},{0x3ff5c124u,0xfc0fu},
        {0x3ff5c018u,0x7ff0u}
    };
    static const uint32_t expected[]={0x20000000u,0,0,0,0,0x10u,0,0x8403u,0x5010u};
    for(unsigned i=0;i<sizeof(expected)/sizeof(expected[0]);++i)
        if((ESP32_RADIO_READ(signatures[i].address)&signatures[i].mask)!=expected[i]){
            s->failed_address=signatures[i].address;return -4;
        }
    return 0;
}
/* Restore only owned fields; keep active on timeout/mismatch for retry.
 * Caller must have stopped MAC DMA and forced RF off before restoration. */
static inline int esp32_radio_rx_controls_restore(esp32_radio_rx_controls_state *s,unsigned polls)
{
    if(!s||!s->active||!polls)return -2;
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return -1;
    for(unsigned n=ESP32_RADIO_RX_CONTROL_COUNT;n;--n){
        const esp32_radio_rx_control_field *f=esp32_radio_rx_control_fields+n-1u;
        esp32_radio_update(f->address,f->mask,s->saved[n-1u]);
    }
    for(unsigned i=0;i<ESP32_RADIO_RX_CONTROL_COUNT;++i){
        const esp32_radio_rx_control_field *f=esp32_radio_rx_control_fields+i;
        if((ESP32_RADIO_READ(f->address)&f->mask)!=(s->saved[i]&f->mask)){
            s->failed_address=f->address;return -4;
        }
    }
    s->active=0;s->failed_address=0;return 0;
}
#endif

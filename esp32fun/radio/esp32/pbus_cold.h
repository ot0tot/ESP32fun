/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic ram_pbus_force_mode/test plus immutable
 * ROM rd_addr/rd_shift, TXoff, RXoff, RXon and set_dco primitives. Exact inputs in
 * docs/radio-sources.json. No ROM function table, archive or controller called.
 * Changes: valid-coordinate bounds, finite waits, strict mirrors and caller
 * state with recovery ownership. Neutral DCO is a diagnostic, not calibration.
 * Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef ESP32_RADIO_PBUS_COLD_H
#define ESP32_RADIO_PBUS_COLD_H
#include "analog.h"
#define ESP32_PBUS_MISMATCH (-4)
typedef struct {
    uint32_t request,mode,last_request,last_status;
    uint16_t saved[9],expected,actual;
    uint8_t active,dirty,failed_unit,failed_path;
} esp32_radio_pbus_state;
static const uint8_t esp32_radio_pbus_coordinates[9][2]={
    {0,1},{1,1},{1,2},{2,1},{2,2},{3,1},{3,2},{4,1},{5,1}};
static inline int esp32_radio_pbus_mirror(unsigned unit,unsigned path,uintptr_t *address,unsigned *shift)
{
    if(!address||!shift||unit>5||path<1||path>2||((unit==0||unit>=4)&&path!=1))return ESP32_ANALOG_INVALID;
    static const uint8_t words[6][2]={{0,0},{0,1},{1,1},{2,2},{2,2},{3,3}};
    static const uint8_t shifts[6][2]={{9,9},{0,18},{9,0},{18,9},{0,0},{0,0}};
    *address=0x3ff460a8u+4u*words[unit][path-1];*shift=shifts[unit][path-1];return 0;
}
static inline int esp32_radio_pbus_read(unsigned unit,unsigned path,uint16_t *value)
{
    uintptr_t address;unsigned shift;
    if(!value||esp32_radio_pbus_mirror(unit,path,&address,&shift))return ESP32_ANALOG_INVALID;
    *value=(uint16_t)((ESP32_RADIO_READ(address)>>shift)&511u);return 0;
}
static inline int esp32_radio_pbus_force(esp32_radio_pbus_state *s,unsigned unit,unsigned path,unsigned value,unsigned polls)
{
    uintptr_t address;unsigned shift;
    if(!s||!s->active||value>511||!polls||esp32_radio_pbus_mirror(unit,path,&address,&shift))return ESP32_ANALOG_INVALID;
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return ESP32_ANALOG_TIMEOUT;
    s->dirty=1;s->expected=(uint16_t)value;s->failed_unit=(uint8_t)unit;s->failed_path=(uint8_t)path;
    uint32_t command=(ESP32_RADIO_READ(0x3ff46094u)&0xfffe0001u)|2u|(value<<6)|(unit<<2)|(path<<15);
    ESP32_RADIO_WRITE(0x3ff46094u,command);
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return ESP32_ANALOG_TIMEOUT;
    s->last_request=ESP32_RADIO_READ(0x3ff46094u);s->last_status=ESP32_RADIO_READ(0x3ff460a0u);
    esp32_radio_update(0x3ff46094u,2u,0);
    s->actual=(uint16_t)((ESP32_RADIO_READ(address)>>shift)&511u);
    return s->actual==value?0:ESP32_PBUS_MISMATCH;
}
static inline int esp32_radio_pbus_start(esp32_radio_pbus_state *s,unsigned polls)
{
    if(!s||s->active||!polls)return ESP32_ANALOG_INVALID;
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return ESP32_ANALOG_TIMEOUT;
    for(unsigned n=0;n<9;++n)esp32_radio_pbus_read(esp32_radio_pbus_coordinates[n][0],esp32_radio_pbus_coordinates[n][1],&s->saved[n]);
    s->request=ESP32_RADIO_READ(0x3ff46094u);s->mode=ESP32_RADIO_READ(0x3ff4609cu);s->active=1;s->dirty=0;
    esp32_radio_update(0x3ff4609cu,1u<<27,0);esp32_radio_update(0x3ff46094u,1u,1u);
    return (ESP32_RADIO_READ(0x3ff46094u)&1u)&&!(ESP32_RADIO_READ(0x3ff4609cu)&(1u<<27))?0:ESP32_PBUS_MISMATCH;
}
static inline int esp32_radio_pbus_neutral_off(esp32_radio_pbus_state *s,unsigned polls)
{
    /* rf_init: neutral I/Q DCO then native TXoff and RXoff. No TX-on stage. */
    static const uint16_t sequence[][3]={{2,1,256},{3,1,256},{2,2,256},{3,2,256},
        {4,1,0},{5,1,0},{1,1,0},{1,2,0},{0,1,0},{0,1,0},{1,1,0},{1,2,0}};
    if(!s||!s->active||!polls)return ESP32_ANALOG_INVALID;
    for(unsigned n=0;n<sizeof(sequence)/sizeof(sequence[0]);++n){
        int r=esp32_radio_pbus_force(s,sequence[n][0],sequence[n][1],sequence[n][2],polls);if(r)return r;
    }
    return 0;
}
/* ROM4000453c receiver-only diagnostic sequence. The native calibration
 * callers use path2=0; this is not the normal automatic packet RX schedule.
 * Caller owns enabled RX clocks/force mode and must force RF off before
 * restoring the outer PBUS state. No transmitter power-on command occurs. */
static inline int esp32_radio_pbus_rx_on(esp32_radio_pbus_state *s,unsigned path2,unsigned polls)
{
    if(!s||!s->active||path2>511u||!polls||
       !(ESP32_RADIO_READ(0x3ff46094u)&1u)||
       (ESP32_RADIO_READ(0x3ff4609cu)&(1u<<27)))return ESP32_ANALOG_INVALID;
    static const uint16_t sequence[][3]={{4,1,0},{5,1,0},{0,1,0x184},{1,1,0x189}};
    for(unsigned n=0;n<sizeof(sequence)/sizeof(sequence[0]);++n){
        int r=esp32_radio_pbus_force(s,sequence[n][0],sequence[n][1],sequence[n][2],polls);if(r)return r;
    }
    return esp32_radio_pbus_force(s,1,2,path2,polls);
}
/* ROM40004480 bit permutation from a native 15-bit gain-table entry.
 * Preserve the receiver's power bits read from unit0, not captured state. */
static inline int esp32_radio_pbus_gain_codes(unsigned gain,unsigned current,
    uint16_t *rf,uint16_t *bb)
{
    if(gain>32767u||current>511u||!rf||!bb)return ESP32_ANALOG_INVALID;
    *bb=(uint16_t)(((gain&7u)<<6)|((gain>>8)&1u)|(gain&16u)|
        ((gain&8u)<<2)|((gain&32u)>>2)|((gain&64u)>>4)|((gain&128u)>>6));
    *rf=(uint16_t)((current&0x185u)|(((gain>>10)&1u)<<1)|(((gain>>11)&15u)<<3));
    return 0;
}
static inline int esp32_radio_pbus_set_rxgain(esp32_radio_pbus_state *s,unsigned gain,unsigned polls)
{
    uint16_t current=0,rf=0,bb=0;
    if(!s||!s->active||gain>32767u||!polls||!(ESP32_RADIO_READ(0x3ff46094u)&1u)||
       (ESP32_RADIO_READ(0x3ff4609cu)&(1u<<27)))return ESP32_ANALOG_INVALID;
    int r=esp32_radio_pbus_read(0,1,&current);
    if(!r)r=esp32_radio_pbus_gain_codes(gain,current,&rf,&bb);
    if(!r)r=esp32_radio_pbus_force(s,1,2,bb,polls);
    if(!r)r=esp32_radio_pbus_force(s,0,1,rf,polls);
    return r;
}
/* Native ram_pbus_force_mode(false) handoff. Caller owns BB gain-control
 * fields0xff800000 in3ff5c02c as well as PBUS, and stops DMA/RF before restore. */
static inline int esp32_radio_pbus_work_mode(esp32_radio_pbus_state *s,unsigned polls)
{
    if(!s||!s->active||!polls)return ESP32_ANALOG_INVALID;
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return ESP32_ANALOG_TIMEOUT;
    esp32_radio_update(0x3ff46094u,1u,0);
    esp32_radio_update(0x3ff4609cu,1u<<27,0);
    if(ESP32_RADIO_READ(0x3ff00024u)&2u){
        ESP32_RADIO_DELAY(1);
        esp32_radio_update(0x3ff5c02cu,0xff000000u,0x32000000u);
        esp32_radio_update(0x3ff5c02cu,0x800000u,0x800000u);ESP32_RADIO_DELAY(2);
        esp32_radio_update(0x3ff5c02cu,0x800000u,0);
        if((ESP32_RADIO_READ(0x3ff5c02cu)&0xff800000u)!=0x32000000u)return ESP32_PBUS_MISMATCH;
    }
    return !(ESP32_RADIO_READ(0x3ff46094u)&1u)&&
        !(ESP32_RADIO_READ(0x3ff4609cu)&(1u<<27))?0:ESP32_PBUS_MISMATCH;
}
static inline int esp32_radio_pbus_restore(esp32_radio_pbus_state *s,unsigned polls)
{
    if(!s||!s->active||!polls)return ESP32_ANALOG_INVALID;
    if(esp32_radio_wait_clear(0x3ff460a0u,0x80000000u,&polls))return ESP32_ANALOG_TIMEOUT;
    /* Work-mode callers may have released the force bit. RF/DMA must be
     * stopped before entering restore; reacquire only within this owner. */
    esp32_radio_update(0x3ff4609cu,1u<<27,0);
    esp32_radio_update(0x3ff46094u,1u,1u);
    if(s->dirty)for(unsigned n=9;n;--n){
        unsigned i=n-1;int r=esp32_radio_pbus_force(s,esp32_radio_pbus_coordinates[i][0],esp32_radio_pbus_coordinates[i][1],s->saved[i],polls);if(r)return r;
    }
    ESP32_RADIO_WRITE(0x3ff46094u,s->request&~2u);ESP32_RADIO_WRITE(0x3ff4609cu,s->mode);
    s->active=0;s->dirty=0;return 0;
}
#endif

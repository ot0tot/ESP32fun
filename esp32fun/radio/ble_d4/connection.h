/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Classic ESP32 RW BLE 8.0.9 descriptor reconstruction from r_lld_con_start,
 * lld_evt_slave_time_compute and r_lld_evt_schedule in the named ROM image
 * (docs/radio-sources.json). Original bounded scheduling and portable LL bridge.
 * Host models establish layout/arithmetic only; require independent GATT.
 */
#ifndef FUN_BLE_D4_CONNECTION_H
#define FUN_BLE_D4_CONNECTION_H
#include <stdint.h>
#include <string.h>
#include "../fun_ble_ll.h"
#define FUN_BLE_D4_CON_TX 0x05c0u
#define FUN_BLE_D4_CON_DATA 0x0b96u
/* Classic BLE uses 625-us slots, unlike the C3's 312.5-us half-slots. */
typedef struct { uint32_t slot; unsigned us; } fun_ble_d4_time;
/* The classic ISR dispatches RX bit1 separately from normal end bit3 and
 * aborted end bit8. ET status alone releases no packet/CS ownership. */
static inline int fun_ble_d4_connection_event_status(unsigned entry,uint32_t raw)
{
    if(raw&0x100u)return -1;
    return (entry&0x30u) && (raw&8u)?1:0;
}
/* Native r_lld_pdu_rx_handler rejects status &0x13f and checks the link
 * label in bits15:11. bit7 is not a CRC verdict. Descriptor next bit15
 * independently transfers the RX buffer to software. Single context0. */
static inline int fun_ble_d4_connection_rx_status(unsigned next,unsigned status)
{
    if(!(next&0x8000u))return 0;
    return (status&0x13fu) || (status>>11)?-1:1;
}
static inline int fun_ble_d4_connection_sync(const uint16_t cs[45],fun_ble_d4_time *out)
{
    if(!cs || !out || !(cs[0x52u/2u]&0x8000u) ||
       (cs[0x52u/2u]&1023u)>624u || (cs[0x50u/2u]&0xf800u))return -1;
    fun_ble_d4_time t={(uint32_t)cs[0x4eu/2u]|(uint32_t)cs[0x50u/2u]<<16,
        624u-(cs[0x52u/2u]&1023u)};
    *out=t;return 0;
}
typedef struct {
    fun_ble_ll_parameters p;
    fun_ble_ll ll;
    fun_ble_d4_time anchor;
    unsigned events,received,misses,synced,rx_sn,duplicates,rx_pdus,tx_pdus;
    unsigned width,unmapped,map_updates,parameter_updates;
} fun_ble_d4_connection;
static inline void fun_ble_d4_time_add(fun_ble_d4_time *t,int64_t us)
{
    int64_t n=(int64_t)t->us+us,q=n/625;
    if(n%625<0)--q;
    t->slot=(uint32_t)((int64_t)t->slot+q)&0x07ffffffu;
    t->us=(unsigned)(n-q*625);
}
static inline int64_t fun_ble_d4_time_elapsed(fun_ble_d4_time a,fun_ble_d4_time b)
{
    uint32_t d=(a.slot-b.slot)&0x07ffffffu;
    int32_t s=(int32_t)d;
    if(d&0x04000000u)s-=0x08000000;
    return (int64_t)s*625+(int)a.us-(int)b.us;
}
/* Header +34 bytes, including both addresses. Reject foreign AdvA before
 * mutating output, and validate all parameters through the portable LL. */
static inline int fun_ble_d4_connect_parse(const uint8_t *ind,unsigned bytes,
    const uint8_t address[6],fun_ble_ll_parameters *out)
{
    if(!ind || !address || !out || bytes!=36u || (ind[0]&0x3fu)!=5u || ind[1]!=34u ||
       memcmp(ind+8,address,6))return -1;
    fun_ble_ll_parameters p={0};
    p.access_address=(uint32_t)ind[14]|(uint32_t)ind[15]<<8|(uint32_t)ind[16]<<16|(uint32_t)ind[17]<<24;
    p.crc_init=(uint32_t)ind[18]|(uint32_t)ind[19]<<8|(uint32_t)ind[20]<<16;
    p.window_size=ind[21];p.window_offset=(uint16_t)(ind[22]|ind[23]<<8);
    p.interval=(uint16_t)(ind[24]|ind[25]<<8);p.latency=(uint16_t)(ind[26]|ind[27]<<8);
    p.timeout=(uint16_t)(ind[28]|ind[29]<<8);memcpy(p.map,ind+30,5);
    p.hop=ind[35]&31u;p.sca=ind[35]>>5;p.used=(uint8_t)fun_ble_ll_map_count(p.map);
    if(!fun_ble_ll_parameters_valid(&p) || !fun_ble_ll_access_address_valid(p.access_address) ||
       p.hop<5u || p.hop>16u || p.used<2u)return -2;
    *out=p;return 0;
}
/* Own one CS, no engine pointers to a ROM heap. CS +2 is the fine start
 * offset; ET supplies the coarse slot. +0x14 is the FULL receive window.
 * SN/NESN and retransmission belong to hardware, not fun_ble_ll_tx_complete.
 */
static inline int fun_ble_d4_connection_start_ex(fun_ble_d4_connection *c,
    const fun_ble_ll_parameters *p,fun_ble_d4_time ind_sync,const uint8_t addr[6],
    unsigned random_address,uint16_t cs[45])
{
    if(!c || !p || !addr || !cs || random_address>1u || !fun_ble_ll_parameters_valid(p) ||
       !fun_ble_ll_access_address_valid(p->access_address) || p->hop<5u || p->hop>16u ||
       p->sca>7u || p->crc_init>0xffffffu || fun_ble_ll_map_count(p->map)<2u ||
       p->used!=fun_ble_ll_map_count(p->map) ||
       ind_sync.slot>0x07ffffffu || ind_sync.us>624u)return -1;
    memset(c,0,sizeof(*c));c->p=*p;c->width=p->window_size*1250u+64u;
    if(fun_ble_ll_init(&c->ll,addr,random_address,50u,0xffffu))return -1;
    c->ll.state=FUN_BLE_LL_CONNECTED;c->ll.parameters=*p;
    c->anchor=ind_sync;
    /* Detection to CONNECT_IND end is 312 us. Track the DATA packet's sync
     * (40 us after its start), as the native slave scheduler does. */
    fun_ble_d4_time_add(&c->anchor,352+1250+(int64_t)p->window_offset*1250+(int64_t)p->window_size*625);
    memset(cs,0,90u);cs[0]=0xf603u;cs[2]=0x2000u;
    cs[3]=(uint16_t)p->access_address;cs[4]=(uint16_t)(p->access_address>>16);
    cs[5]=(uint16_t)p->crc_init;cs[6]=(uint16_t)(p->crc_init>>16);
    cs[8]=(uint16_t)(0x8000u|p->hop<<8);cs[9]=7u;cs[10]=(uint16_t)c->width;
    cs[12]=cs[13]=0x2cu;
    cs[14]=(uint16_t)(p->map[0]|p->map[1]<<8);cs[15]=(uint16_t)(p->map[2]|p->map[3]<<8);
    cs[16]=(uint16_t)(p->map[4]|p->used<<8);cs[17]=27u;cs[18]=0x148u;cs[44]=0x2f0fu;
    return 0;
}
static inline int fun_ble_d4_connection_start(fun_ble_d4_connection *c,
    const fun_ble_ll_parameters *p,fun_ble_d4_time ind_sync,const uint8_t addr[6],uint16_t cs[45])
{return fun_ble_d4_connection_start_ex(c,p,ind_sync,addr,1u,cs);}
/* Apply accepted LL instants before scheduling that event. The anchor has
 * already advanced by the OLD interval; WinOffset is relative to it. Host
 * tested; an RF witness is required before qualifying dynamic updates. */
static inline int fun_ble_d4_connection_updates(fun_ble_d4_connection *c)
{
    if(c->ll.have_map){
        unsigned distance=(uint16_t)(c->ll.map_instant-(uint16_t)c->events);
        if(distance>=0x8000u)return -3;
        if(!distance){
            memcpy(c->p.map,c->ll.pending_map,5);c->p.used=(uint8_t)fun_ble_ll_map_count(c->p.map);
            memcpy(c->ll.parameters.map,c->p.map,5);c->ll.parameters.used=c->p.used;
            c->ll.have_map=0;++c->map_updates;
        }
    }
    if(c->ll.have_update){
        unsigned distance=(uint16_t)(c->ll.update_instant-(uint16_t)c->events);
        if(distance>=0x8000u)return -3;
        if(!distance){
            const fun_ble_ll_parameters *p=&c->ll.update;
            c->p.interval=p->interval;c->p.latency=p->latency;c->p.timeout=p->timeout;
            c->p.window_offset=p->window_offset;c->p.window_size=p->window_size;
            c->ll.parameters=c->p;c->ll.have_update=0;++c->parameter_updates;
            fun_ble_d4_time_add(&c->anchor,(int64_t)p->window_offset*1250+(int64_t)p->window_size*625);
            c->width=p->window_size*1250u+64u;c->synced=0;
        }
    }
    return 0;
}
/* Only arm within the next 15 slots: the classic ET repeats every 10 ms.
 * Return 1 while too early, 2 when missed (advance hopping/event), 0 ready.
 * Changes to hardware CS are made by the caller only after it is idle. */
static inline int fun_ble_d4_connection_schedule(fun_ble_d4_connection *c,
    fun_ble_d4_time now,fun_ble_d4_time *when)
{
    if(!c || !when)return -1;
    int update=fun_ble_d4_connection_updates(c);
    if(update)return update;
    *when=c->anchor;fun_ble_d4_time_add(when,-(int64_t)c->width/2-33);
    int64_t lead=fun_ble_d4_time_elapsed(*when,now);
    if(lead>8500)return 1;
    if(lead<150){
        c->unmapped=(c->unmapped+c->p.hop)%37u;
        fun_ble_d4_time_add(&c->anchor,(int64_t)c->p.interval*1250);++c->events;++c->misses;
        c->ll.event=(uint16_t)c->events;
        return 2;
    }
    return 0;
}
static inline int fun_ble_d4_connection_receive(fun_ble_d4_connection *c,const uint8_t *pdu,unsigned bytes)
{
    if(!c || !pdu || bytes<2u || bytes>29u || pdu[1]!=bytes-2u ||
       (pdu[0]&0xe0u) || !(pdu[0]&3u) || ((pdu[0]&3u)==3u && !pdu[1]))return -1;
    if(((pdu[0]>>3)&1u)!=c->rx_sn){++c->duplicates;return 1;}
    c->rx_sn^=1u;
    if(!pdu[1])return 0;
    ++c->rx_pdus;
    if((pdu[0]&3u)==3u)return fun_ble_ll_control(&c->ll,pdu+2,pdu[1]);
    uint8_t response[FUN_BLE_L2CAP_RESPONSE_MAX];
    int r=fun_ble_l2cap_push(&c->ll.l2cap,&c->ll.att,pdu[0]&3u,pdu+2,pdu[1],response,sizeof(response));
    return r>0?fun_ble_ll_enqueue(&c->ll,2,response,(unsigned)r,0):r;
}
static inline int fun_ble_d4_connection_complete(fun_ble_d4_connection *c,unsigned got,
    fun_ble_d4_time sync)
{
    static const unsigned ppm[8]={500,250,150,100,75,50,30,20};
    if(!c)return -1;
    c->unmapped=(c->unmapped+c->p.hop)%37u;
    if(got){
        ++c->received;c->misses=0;c->synced=1;
        c->anchor=sync;
    }else ++c->misses;
    ++c->events;c->ll.event=(uint16_t)c->events;
    if(c->ll.state==FUN_BLE_LL_TERMINATING)return 2;
    if((uint64_t)c->misses*c->p.interval*125u>=(uint64_t)c->p.timeout*1000u)return 1;
    fun_ble_d4_time_add(&c->anchor,(int64_t)c->p.interval*1250);
    uint64_t wide=64u+(((uint64_t)(c->misses+1u)*c->p.interval*1250u*(ppm[c->p.sca]+50u)+499999u)/500000u);
    if(!c->synced)wide+=c->p.window_size*1250u;
    c->width=(unsigned)(wide>0xffffu?0xffffu:wide);
    return 0;
}
#endif

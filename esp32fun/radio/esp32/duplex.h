/* SPDX-License-Identifier: MIT AND Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Single-owner source D4 PHY/MAC adapter. Adapted primitives retain their
 * notices; classic append/queue evidence and limits are in docs/radio-sources.json.
 * No vendor radio archive or ROM radio controller call. */
#ifndef ESP32_RADIO_DUPLEX_H
#define ESP32_RADIO_DUPLEX_H
#define ESP32_RADIO_SOFTWARE_CCMP 1
#include "start.h"
static esp32_mac_descriptor tx_descriptor __attribute__((aligned(4)));
#include "rx_queue.h"
#include "../fun_radio_packet.h"
typedef struct {
    uint8_t tx_bytes[1600];
    uint64_t cycles;
    uint32_t last_cycle,tx_started,tx_pmd,tx_fault_plcp,tx_fault_queue,tx_fault_pmd,tx_fault_descriptor,tx_fault_kind2;
    unsigned active,rx_head,rx_tail,rx_borrowed,rx_ready,rx_count,rx_bad,tx_count,tx_active,tx_aifsn,tx_backoff;
    unsigned last_rx_state,last_rx_bytes,last_rx_control;
    int fault;
    uint32_t noise_checked;
    int noise_current,noise_applied;
    unsigned noise_updates,noise_invalid;
    uint8_t address[6];
    unsigned data_rates[32],data_other_mode;
} fun_d4_radio;
typedef struct {const uint8_t *frame;unsigned bytes;int8_t rssi_raw;uint8_t rx_state;} fun_d4_radio_packet;
static inline uint64_t fun_d4_radio_now_us(fun_d4_radio *r)
{uint32_t now=fun_cycle_count();r->cycles+=(uint32_t)(now-r->last_cycle);r->last_cycle=now;return r->cycles/80u;}
static inline void fun_d4_radio_stop(fun_d4_radio *r)
{
#ifdef FUN_RADIO_CSI_BEFORE_STOP
    FUN_RADIO_CSI_BEFORE_STOP();
#endif
    if(!r)return;
    int result=esp32_radio_shutdown();r->active=r->tx_active=r->rx_borrowed=r->rx_ready=0;if(result)r->fault=result;}
static inline int fun_d4_radio_own_filter(const uint8_t *address,const uint8_t *bssid)
{
    int result=esp32_mac_address_filter(0,address,1);if(result)return result;
    esp32_radio_rx_station_policy(bssid!=0);
    esp32_radio_update(0x3ff73024u,0x10000u,0);
    if(bssid){
        ESP32_RADIO_WRITE(0x3ff73000u,fun_radio_le32(bssid));
        esp32_radio_update(0x3ff73004u,65535u,fun_radio_le16(bssid+4));
        ESP32_RADIO_WRITE(0x3ff73020u,0xffffffffu);ESP32_RADIO_WRITE(0x3ff73024u,0x1ffffu);
    }
    return 0;
}
/* Caller must zero-initialize *r before the first call so r->active is defined. */
static inline int fun_d4_radio_init(fun_d4_radio *r,unsigned channel,const uint8_t address[6])
{
    if(!r||!address||(address[0]&1u)||channel<1||channel>13)return -2;
    if(r->active)return -3;
    *r=(fun_d4_radio){0};radio_channel=channel;
    fun_radio_move(r->address,address,6);
    int result=esp32_radio_start_duplex(address);

    if(!result)result=fun_d4_radio_own_filter(address,0);
    if(result){r->fault=result;fun_d4_radio_stop(r);return result;}
    r->active=1;
#ifdef FUN_RADIO_CSI_AFTER_START
    FUN_RADIO_CSI_AFTER_START(channel);
#endif
r->rx_tail=ESP32_RADIO_RX_BUFFERS-1u;r->tx_aifsn=3;r->last_cycle=fun_cycle_count();
    r->noise_current=r->noise_applied=-384;r->noise_checked=r->last_cycle;return 0;
}
static inline int fun_d4_radio_recycle_span(fun_d4_radio *r,unsigned count)
{
    for(unsigned i=0;i<count;++i){
        unsigned index=r->rx_head;
        if(index==r->rx_tail)return -2;
        esp32_mac_descriptor *d=rx+index,*tail=rx+r->rx_tail;
        if(tail->next||rx_data[index].before!=0xc3d4a55au||rx_data[index].after!=0x5aa5d4c3u){r->fault=-4;fun_d4_radio_stop(r);return -4;}
        int result=esp32_radio_rx_append(tail,d,10000);
        if(result){r->fault=result;fun_d4_radio_stop(r);return result;}
        r->rx_tail=index;r->rx_head=(index+1u)%ESP32_RADIO_RX_BUFFERS;
        if(r->rx_ready)--r->rx_ready;
    }
    return 0;
}
static inline int fun_d4_radio_receive(fun_d4_radio *r,fun_d4_radio_packet *packet)
{
    if(!r||!packet||!r->active)return -2;
    if(r->rx_borrowed)return -3;
    uint32_t now=fun_cycle_count();
    if(!r->tx_active&&(uint32_t)(now-r->noise_checked)>=8000000u){
        int result=esp32_radio_rx_noise_track(&r->noise_current,&r->noise_applied);
        r->noise_checked=now;if(result>0)++r->noise_updates;else if(result<0)++r->noise_invalid;
    }
    if(!r->rx_ready)r->rx_ready=esp32_radio_rx_completed(rx,ESP32_RADIO_RX_BUFFERS,r->rx_head);
    if(!r->rx_ready)return 0;
    ESP32_RADIO_FENCE();esp32_mac_descriptor *d=rx+r->rx_head;
    if(d->flags&ESP32_MAC_DMA_OWNER)return 0;
    if(!(d->flags&ESP32_MAC_DMA_EOF)){
        unsigned span=1u,found_eof=0u;
        while(span<ESP32_RADIO_RX_BUFFERS-1u){
            unsigned idx=(r->rx_head+span)%ESP32_RADIO_RX_BUFFERS;
            if(idx==r->rx_tail)break;
            ESP32_RADIO_FENCE();uint32_t f=rx[idx].flags;
            if(f&ESP32_MAC_DMA_OWNER)return 0;
            ++span;
            if(f&ESP32_MAC_DMA_EOF){found_eof=1u;break;}
        }
        if(!found_eof){
            ESP32_RADIO_FENCE();
            if(rx[r->rx_tail].flags&ESP32_MAC_DMA_OWNER)return 0;
            ++r->rx_bad;r->fault=-4;fun_d4_radio_stop(r);return -4;
        }
        ++r->rx_bad;
        int rc=fun_d4_radio_recycle_span(r,span);
        return rc?rc:-4;
    }
    ++r->rx_count;
    unsigned bytes=(d->flags>>12)&4095u;const uint8_t *raw=rx_data[r->rx_head].bytes;
    r->last_rx_state=bytes>=28?raw[27]:255;r->last_rx_bytes=bytes;
    r->last_rx_control=bytes>=30?fun_radio_le16(raw+28):0;
    esp32_mac_rx_view view;
    if(bytes>sizeof(rx_data[0].bytes)||esp32_mac_rx_frame(raw,bytes,d->flags,&view)){
        ++r->rx_bad;int rc=fun_d4_radio_recycle_span(r,1u);return rc?rc:-4;
    }
    *packet=(fun_d4_radio_packet){view.frame,view.bytes,(int8_t)raw[0],view.rx_state_raw};
    if(view.rx_state_raw){
        ++r->rx_bad;
        if((view.frame[0]&12u)==8u&&(view.frame[1]&64u)){r->rx_borrowed=1;return 2;}
        int rc=fun_d4_radio_recycle_span(r,1u);return rc?rc:-4;
    }
    /* Raw legacy rate bits8..12, checked against controlled SDK downlinks.
     * Keep them separate from unqualified RSSI calibration and HT modes. */
    if((view.frame[0]&12u)==8u&&fun_radio_equal(view.frame+4,r->address,6)){
        if(!(raw[1]&0xc0u))++r->data_rates[raw[1]&31u];else ++r->data_other_mode;
    }
    r->rx_borrowed=1;
    return 1;
}
static inline int fun_d4_radio_release(fun_d4_radio *r)
{
    if(!r||!r->active||!r->rx_borrowed||!r->rx_ready||r->rx_head==r->rx_tail)return -2;
    unsigned index=r->rx_head;esp32_mac_descriptor *d=rx+index,*tail=rx+r->rx_tail;
    if(tail->next||rx_data[index].before!=0xc3d4a55au||rx_data[index].after!=0x5aa5d4c3u)return -4;
    int result=esp32_radio_rx_append(tail,d,10000);if(result)return result;
    r->rx_tail=index;r->rx_head=(index+1u)%ESP32_RADIO_RX_BUFFERS;r->rx_borrowed=0;--r->rx_ready;return 0;
}
static inline int fun_d4_radio_send(fun_d4_radio *r,const uint8_t *frame,unsigned bytes)
{
    if(!r||!r->active||!frame||bytes<24||bytes>1596)return -2;
    if(r->tx_active)return -3;
#ifdef FUN_RADIO_CSI_TX_BEGIN
    FUN_RADIO_CSI_TX_BEGIN(frame,bytes);
#endif
    fun_radio_move(r->tx_bytes,frame,bytes);
    unsigned duration=fun_radio_le16(frame+2);
#ifndef FUN_D4_RADIO_RATE
#define FUN_D4_RADIO_RATE 0u
#endif
    /* OFDM ACK: 16 us SIFS plus signal extension, then the ACK at the response rate. */
    static const uint8_t ofdm_ack_us[8]={44,44,48,60,44,44,48,60};
    if(!duration&&!(frame[4]&1u)&&(frame[0]&12u)!=4u)duration=FUN_D4_RADIO_RATE>=8u?ofdm_ack_us[FUN_D4_RADIO_RATE-8u]:314u;
    fun_radio_put16(r->tx_bytes+2,(uint16_t)duration);
    for(unsigned i=0;i<4;++i)r->tx_bytes[bytes+i]=0;
    int result=esp32_mac_tx_descriptor(&tx_descriptor,(uint32_t)(uintptr_t)r->tx_bytes,sizeof(r->tx_bytes),bytes);
    if(!result)result=esp32_radio_tx_queue_policy(0,(uint32_t)(uintptr_t)&tx_descriptor,bytes,r->tx_aifsn,r->tx_backoff&1023u,duration,!!(frame[4]&1u));
    if(!result){r->tx_active=1;r->tx_started=fun_cycle_count();}return result;
}
static inline int fun_d4_radio_tx_poll(fun_d4_radio *r)
{
    if(!r||!r->active)return -2;
    if(!r->tx_active)return 0;
    int result=esp32_radio_tx_poll(0,&r->tx_pmd);
    if(result==1){r->tx_active=0;++r->tx_count;return 1;}
    if(!result&&(uint32_t)(fun_cycle_count()-r->tx_started)>=80000000u)result=-1;
    if(result<0){
        r->tx_fault_plcp=ESP32_RADIO_READ(0x3ff73d20u);r->tx_fault_queue=ESP32_RADIO_READ(0x3ff73cc0u);
        r->tx_fault_kind2=ESP32_RADIO_READ(0x3ff73cc8u);r->tx_fault_pmd=ESP32_RADIO_READ(0x3ff74270u);
        r->tx_fault_descriptor=tx_descriptor.flags;r->fault=result;fun_d4_radio_stop(r);
    }
    return result;
}
/* SDK hw_random.c's RF-active RNG/read-spacing contract, classic WDEV_RND
 * APB60035144/DPORT3ff75144. RF must remain active; no entropy proof claimed.
 * SPDX-FileCopyrightText: 2016-2024 Espressif Systems (Shanghai) CO LTD */
static inline int fun_d4_radio_random(void *user,uint8_t *out,size_t bytes)
{
    fun_d4_radio *r=user;if(!r||!r->active||!out||bytes>256)return -2;
    uint32_t previous=ESP32_RADIO_READ(0x3ff75144u);
    for(size_t i=0;i<bytes;){
        Delay_Us(1);uint32_t word=ESP32_RADIO_READ(0x3ff75144u);
        if(!word||word==0xffffffffu||word==previous)return -4;
        previous=word;for(unsigned j=0;j<4&&i<bytes;++j)out[i++]=(uint8_t)(word>>(8*j));
    }
    return 0;
}
#endif

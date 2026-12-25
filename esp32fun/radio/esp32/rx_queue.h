/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source classic wDev_AppendRxBlocks descriptor rearm and reload handshake.
 * Caller owns its linear queue instead of the SDK global queue/callbacks.
 * Exact input: docs/radio-sources.json. Full license: ../../../licenses/Apache-2.0.txt.
 * Bounded wait; a timeout retains published ownership until MAC stop/reset. */
#ifndef ESP32_RADIO_RX_QUEUE_H
#define ESP32_RADIO_RX_QUEUE_H
#include "mac.h"
/* Native wifi_set_rx_policy RUN path pairs hal_mac_rx_set_policy mode1
 * (clear110) with ic_set_rx_policy_ubssid_check(true) (set2). Applying only
 * the first half is not the native station filter. Scan releases both. */
static inline void esp32_radio_rx_station_policy(unsigned joined)
{esp32_radio_update(0x3ff730d8u,0x112u,joined?2u:0x110u);}
/* wdevProcessRxSucDataAll stops at hal_mac_rx_get_last_dscr, not at any
 * descriptor whose EOF bit happens to be visible. Snapshot a complete prefix
 * before returning buffers to DMA. Checking every node also distinguishes an
 * old last-pointer from a complete wrap. Retry a moving snapshot. */
static inline unsigned esp32_radio_rx_completed(const esp32_mac_descriptor *ring,unsigned count,unsigned head)
{
    if(!ring||count<2u||count>32u||head>=count)return 0;
    /* wDev_ProcessFiq acknowledges the native receive-dispatch events before
     * wdevProcessRxSucDataAll reads its boundary. Leave unrelated IRQs alone. */
    uint32_t events=ESP32_RADIO_READ(0x3ff73c48u)&0x01000024u;
    if(events)ESP32_RADIO_WRITE(0x3ff73c4cu,events);
    uint32_t last=ESP32_RADIO_READ(0x3ff73090u);unsigned completed=0;
    for(unsigned i=0;i<count;++i){
        unsigned index=(head+i)%count;
        if(ring[index].flags&ESP32_MAC_DMA_OWNER)return 0;
        if(last==(uint32_t)(uintptr_t)(ring+index)){completed=i+1u;break;}
    }
    ESP32_RADIO_FENCE();
    return completed&&ESP32_RADIO_READ(0x3ff73090u)==last?completed:0;
}
static inline int esp32_radio_rx_append(esp32_mac_descriptor *tail,esp32_mac_descriptor *item,unsigned polls)
{
    if(!tail||!item||tail==item||!polls||tail->next||((uintptr_t)tail&3u)||((uintptr_t)item&3u))return -2;
    unsigned capacity=item->flags&4095u;
    if(!capacity||(item->flags&ESP32_MAC_DMA_OWNER)||!esp32_mac_dma_address(item->buffer,capacity))return -2;
    item->next=0;item->flags=capacity|(capacity<<12)|ESP32_MAC_DMA_OWNER;ESP32_RADIO_FENCE();
    tail->next=(uint32_t)(uintptr_t)item;ESP32_RADIO_FENCE();
    esp32_radio_update(0x3ff73084u,1u,1u);
    return esp32_radio_wait_clear(0x3ff73084u,1u,&polls);
}
#endif

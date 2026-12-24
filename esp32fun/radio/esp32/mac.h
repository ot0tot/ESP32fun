/*
MIT License

Copyright (c) 2023 "The esp32-open-mac project"

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
/* Adapted from main/hardware.c at pinned openMAC 20ce43d. Changes: bounded,
 * polled operations, fixed caller-owned descriptors, no heap/RTOS or borrowed
 * proprietary functions. Correct the source's malformed error-register
 * addresses against the pinned libpp MMIO evidence. See docs/radio-sources.json. */
#ifndef ESP32_RADIO_MAC_H
#define ESP32_RADIO_MAC_H
#include "io.h"
#include <stddef.h>
#define ESP32_MAC_DMA_OWNER (1u << 31)
#define ESP32_MAC_DMA_EOF (1u << 30)
typedef struct {
    volatile uint32_t flags;
    uint32_t buffer;
    uint32_t next;
} esp32_mac_descriptor;
_Static_assert(sizeof(esp32_mac_descriptor) == 12, "ESP32 MAC descriptor ABI");

static inline int esp32_mac_dma_address(uint32_t address, unsigned bytes)
{
    return !(address & 3u) && address >= 0x3ffae000u && address < 0x40000000u && bytes <= 0x40000000u-address;
}
static inline int esp32_mac_descriptor_setup(esp32_mac_descriptor *descriptor,
    uint32_t buffer, unsigned capacity, unsigned length, uint32_t next, int tx)
{
    if (!descriptor || ((uintptr_t)descriptor & 3u) || !capacity || capacity > 4095u ||
        length > capacity || (tx != 0 && tx != 1) ||
        !esp32_mac_dma_address(buffer, capacity) || (next && !esp32_mac_dma_address(next, 12))) return -2;
    descriptor->flags = 0;
    descriptor->buffer = buffer; descriptor->next = next;
    ESP32_RADIO_FENCE();
    descriptor->flags = capacity | (length << 12) | ESP32_MAC_DMA_OWNER | (tx ? ESP32_MAC_DMA_EOF : 0);
    ESP32_RADIO_FENCE();
    return 0;
}
/* The hardware's PLCP length includes the generated FCS. Reserve four
 * writable trailer bytes in DMA too, or the FCS overwrites application data.
 * Callers pass MPDU bytes excluding FCS, matching fun_espnow_v1_build. */
static inline int esp32_mac_tx_descriptor(esp32_mac_descriptor *descriptor,
    uint32_t buffer,unsigned capacity,unsigned mpdu_bytes)
{
    if(mpdu_bytes<24u||mpdu_bytes>1596u||capacity<mpdu_bytes+4u)return -2;
    return esp32_mac_descriptor_setup(descriptor,buffer,capacity,mpdu_bytes+4u,0,1);
}
static inline int esp32_mac_tx_queue(unsigned slot, uint32_t descriptor, unsigned bytes, unsigned rate)
{
    if (slot >= 5u || !esp32_mac_dma_address(descriptor, 12) || bytes < 24u || bytes > 1596u || rate > 3u) return -2;
    uint32_t plcp0 = 0x3ff73d20u-8u*slot;
    if (ESP32_RADIO_READ(plcp0) & 0xc0000000u) return -3;
    ESP32_RADIO_WRITE(0x3ff73cc4u, 1u << slot); /* completion W1C; never RMW */
    uint32_t config = plcp0-4u;
    esp32_radio_update(config, 0xau, 0xau);
    ESP32_RADIO_WRITE(plcp0, (descriptor & 0xfffffu) | 0x00600000u);
    ESP32_RADIO_WRITE(0x3ff74258u-60u*slot, 0x10000000u | (bytes+4u) | (rate << 12));
    ESP32_RADIO_WRITE(0x3ff7425cu-60u*slot, 0x20u);
    ESP32_RADIO_WRITE(0x3ff74268u-60u*slot, 0);
    esp32_radio_update(config, 0x02000000u, 0x02000000u);
    esp32_radio_update(config, 0x3000u, 0x3000u);
    esp32_radio_update(plcp0, 0xc0000000u, 0xc0000000u);
    return 0;
}
static inline uint32_t esp32_mac_tx_complete(void)
{
    uint32_t complete = ESP32_RADIO_READ(0x3ff73cc8u) & 31u;
    if (complete) ESP32_RADIO_WRITE(0x3ff73cc4u, complete);
    return complete;
}
static inline uint32_t esp32_mac_tx_error_raw(void)
{
    return ESP32_RADIO_READ(0x3ff73cc0u);
}
static inline int esp32_mac_rx_start(uint32_t descriptor, unsigned polls)
{
    if (!esp32_mac_dma_address(descriptor, 12)) return -2;
    esp32_radio_update(0x3ff73084u, 0x80000000u, 0);
    ESP32_RADIO_WRITE(0x3ff73088u, descriptor);
    esp32_radio_update(0x3ff73084u, 0x80000000u, 0x80000000u);
    esp32_radio_update(0x3ff73084u, 1u, 1u);
    return esp32_radio_wait_clear(0x3ff73084u, 1u, &polls);
}
static inline void esp32_mac_rx_stop(void)
{
    esp32_radio_update(0x3ff73084u, 0x80000000u, 0);
}
static inline int esp32_mac_stop(unsigned polls)
{
    esp32_mac_rx_stop();
    esp32_radio_update(0x3ff73cb8u, 0x17ffu, 0x17ffu);
    return esp32_radio_wait_clear(0x3ff73cb8u, 0x2000u, &polls);
}
static inline int esp32_mac_address_filter(unsigned slot, const uint8_t address[6], int enabled)
{
    if (slot > 1u || !address || (enabled != 0 && enabled != 1)) return -2;
    uint32_t base = 0x3ff73040u+8u*slot;
    uint32_t low = (uint32_t)address[0] | (uint32_t)address[1]<<8 |
                   (uint32_t)address[2]<<16 | (uint32_t)address[3]<<24;
    uint32_t high = (uint32_t)address[4] | (uint32_t)address[5]<<8;
    esp32_radio_update(base+0x24u, 0x10000u, 0);
    ESP32_RADIO_WRITE(base, low); ESP32_RADIO_WRITE(base+4u, high);
    ESP32_RADIO_WRITE(base+0x20u, 0xffffffffu);
    esp32_radio_update(base+0x24u, 0x1ffffu, 0xffffu | (enabled ? 0x10000u : 0));
    return 0;
}
/* Classic raw MAC DMA metadata, qualified against four channel6 beacon
 * records. The low12 bits at byte24 report the on-air length including FCS;
 * DMA removes FCS and rounds frame bytes up to4. Keep raw metadata separate
 * from the SDK callback ABI: raw byte0 is not qualified as RSSI in dBm. */
typedef struct {
    const uint8_t *frame;
    unsigned bytes;
    unsigned reported_sig_len;
    uint8_t rx_state_raw;
} esp32_mac_rx_view;
#ifdef FUN_RADIO_CSI_OBSERVE
#include "../csi/native.h"
#endif
static inline int esp32_mac_rx_frame(const uint8_t *raw,unsigned length,
                                     uint32_t flags,esp32_mac_rx_view *view)
{
    if(!raw || !view || !(flags&ESP32_MAC_DMA_EOF) || length<52u)return -2;
    unsigned status=24u,prefix=28u;
#ifdef FUN_RADIO_CSI_OBSERVE
    FUN_RADIO_CSI_OBSERVE(FUN_CSI_ESP32,raw,length,0);
    fun_csi_native_view csi_view;int csi_result=fun_csi_native_view_parse(FUN_CSI_ESP32,raw,length,&csi_view);
    if(csi_result!=0 && csi_result!=FUN_CSI_EMPTY)return -2;
    status=csi_view.status_offset;prefix=csi_view.frame_offset;
#endif
    unsigned sig=raw[status]|((unsigned)(raw[status+1u]&15u)<<8);
    if(sig<28u)return -2;
    unsigned frame_bytes=sig-4u;
    if(length!=prefix+((frame_bytes+3u)&~3u))return -2;
    esp32_mac_rx_view next={raw+prefix,frame_bytes,sig,raw[status+3u]};
    *view=next;
    return 0;
}
/* Pinned openMAC scanning policy. Bit16 enables reception for this own-MAC
 * filter and automatic ACK for matching directed frames; these are not two
 * independent hardware switches. Broadcast frames are never ACKed. */
static inline int esp32_mac_scanning_filter(unsigned slot,const uint8_t address[6])
{
    if(slot>1u || !address)return -2;
    int result=esp32_mac_address_filter(slot,address,1);
    if(result)return result;
    uint32_t base=0x3ff73000u+8u*slot;
    esp32_radio_update(base+0x24u,0x10000u,0);
    ESP32_RADIO_WRITE(base,(uint32_t)address[0]|(uint32_t)address[1]<<8|(uint32_t)address[2]<<16|(uint32_t)address[3]<<24);
    ESP32_RADIO_WRITE(base+4u,(uint32_t)address[4]|(uint32_t)address[5]<<8);
    ESP32_RADIO_WRITE(base+0x20u,0xffffffffu);
    ESP32_RADIO_WRITE(base+0x24u,0x1ffffu);
    esp32_radio_update(0x3ff730d8u+4u*slot,0x110u,0x110u);
    return 0;
}
#endif

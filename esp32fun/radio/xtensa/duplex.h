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
/* SPDX-License-Identifier: MIT AND Apache-2.0 */
/* Single-owner S3 source PHY/MAC adapter.
 * RX attachment adapted from mac_rx.h; original notices retained above.
 * S3 TX register provenance remains in mac_tx.h. No vendor radio archive.
 * Underlying adapted headers retain their own notices. No sensitivity or
 * TX power calibration claim; raw MAC completion does not assert peer ACK. */
#ifndef FUN_S3_RADIO_DUPLEX_H
#define FUN_S3_RADIO_DUPLEX_H
#include "rf_analog_start.h"
#include "clock80.h"
#include "pbus_init.h"
#include "rx_gain.h"
#include "mac_rx.h"
#include "normal_rx.h"
#include "mac_tx.h"
#include "../fun_radio_packet.h"
#ifdef FUN_RADIO_CSI_OBSERVE
#include "../csi/native.h"
#endif
/* Duplex form of the independently mapped S3 mac_rx_start sequence. MAC
 * reset belongs to mac_tx_init once, before both queues are active. Keeping
 * this helper local avoids changing the established receive-only API. */
static inline int fun_s3_radio_rx_attach(uint32_t descriptor,unsigned polls)
{
    if(!fun_s3_rx_dma_address(descriptor,12)||!polls)return -2;
    if(FX_READ(FX_RESET_REG)&4u)return -3;
    fun_s3_mac_rx_stop();fun_xtensa_update(FX_CLOCK_REG,64u,64u);
    fun_xtensa_update(0x60033c5cu,0xfffffu,0xf8000u);
    fun_xtensa_update(0x60033c60u,0xfffffu,0x84000u);
    fun_xtensa_update(0x60033c64u,0xfff00000u,0x3fc00000u);
    fun_xtensa_update(0x60033080u,255u,0);
    fun_xtensa_update(0x60033ca0u,0x00ff1000u,0);
    fun_xtensa_update(0x600330e4u,0x800fu,0x8000u);
    fun_xtensa_update(0x600330e4u,0xe0u,0xe0u);
    FX_WRITE(0x60033c34u,4u);FX_WRITE(0x60033c38u,0);FX_WRITE(0x60033c24u,0);
    fun_xtensa_update(0x600330a0u,7u,0);
    fun_xtensa_update(0x60033064u,1u<<16,0);
    fun_xtensa_update(0x6003306cu,1u<<16,0);
    fun_xtensa_update(0x60033c00u,0xf0u,0);
    FX_WRITE(0x60033088u,descriptor);FXMAC_FENCE();
    fun_xtensa_update(0x60033084u,0x80000000u,0x80000000u);
    fun_xtensa_update(0x60033084u,1u,1u);
    while(polls--)if(!(FX_READ(0x60033084u)&1u))return 0;
    fun_s3_mac_rx_stop();return -1;
}

/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems. */
/* Pinned S3 hal_coex.o: hal_coex_pti_init uses only this OR2. It is
 * independent of C3 reconstruction and does not program a coexistence policy. */
static inline int fun_s3_radio_coex_init(void)
{
    fun_xtensa_update(0x60035084u,2u,2u);
    return (FX_READ(0x60035084u)&2u)?0:-6;
}

#ifndef FUN_S3_RX_BUFFER_BYTES
#define FUN_S3_RX_BUFFER_BYTES 1600u
#endif
#ifdef FUN_WIFI_CSI_ENDPOINT
#define FUN_S3_RX_SLOT_BYTES (FUN_S3_RX_BUFFER_BYTES+4u)
#else
#define FUN_S3_RX_SLOT_BYTES FUN_S3_RX_BUFFER_BYTES
#endif
typedef struct {
    uint32_t saved_clock,saved_period,saved_ldo,saved_mhz;
    unsigned clock_changed;
    fun_s3_rx_descriptor rx[4],tx;
    uint8_t rx_bytes[4][FUN_S3_RX_SLOT_BYTES],tx_bytes[1600];
    uint64_t cycles;
    uint32_t last_cycle,tx_started;
    unsigned active,rx_head,rx_tail,rx_borrowed,tx_active,rx_count,rx_bad,tx_count;
    uint32_t tx_fault_plcp,tx_fault_queue,tx_fault_pmd,tx_fault_descriptor,tx_fault_kind2;
    /* Slot0 PMD latched before the completion W1C (docs/radio-sources.json status
     * dispatch); AIFSN/backoff for the next send, init leaves 2 and 3. */
    uint32_t tx_pmd;unsigned tx_aifsn,tx_backoff;
    int fault;
} fun_s3_radio;
typedef struct {const uint8_t *frame;unsigned bytes;int rssi_raw;unsigned rx_state;} fun_s3_radio_packet;
static inline uint64_t fun_s3_radio_now_us(fun_s3_radio *r)
{
    uint32_t now=fun_cycle_count();r->cycles+=(uint32_t)(now-r->last_cycle);r->last_cycle=now;
    return r->cycles/80u;
}
static inline void fun_s3_radio_stop(fun_s3_radio *r)
{
#ifdef FUN_RADIO_CSI_BEFORE_STOP
    FUN_RADIO_CSI_BEFORE_STOP();
#endif
    fun_s3_mac_tx_stop();fun_s3_mac_rx_stop();
    fun_xtensa_update(FX_RESET_REG,4u,4u);Delay_Us(2);
    fun_xtensa_update(FX_RESET_REG,4u,0);Delay_Us(2);
    fun_xtensa_power_off();fun_xtensa_update(FX_CLOCK_REG,64u,0);
    if(r->clock_changed){
        fun_xtensa_update(0x600c0060u,0xfffu,r->saved_clock);
        fun_xtensa_update(0x600c0010u,3u,r->saved_period);
        fun_xtensa_update(0x600081fcu,0x3fu<<13,r->saved_ldo);
        fun_rom_set_cpu_mhz(r->saved_mhz);r->clock_changed=0;
    }
    r->active=r->tx_active=r->rx_borrowed=0;
}
static inline int fun_s3_radio_own_filter(const uint8_t *address,const uint8_t *bssid)
{
    if(!address || (address[0]&1u))return -2;
    fun_xtensa_update(0x60033064u,0x10000u,0);
    FX_WRITE(0x60033040u,fun_radio_le32(address));
    FX_WRITE(0x60033044u,fun_radio_le16(address+4));
    FX_WRITE(0x60033060u,0xffffffffu);FX_WRITE(0x60033064u,0x1ffffu);
    fun_xtensa_update(0x60033024u,0x10000u,0);
    if(bssid){
        FX_WRITE(0x60033000u,fun_radio_le32(bssid));
        fun_xtensa_update(0x60033004u,0xffffu,fun_radio_le16(bssid+4));
        FX_WRITE(0x60033020u,0xffffffffu);FX_WRITE(0x60033024u,0x1ffffu);
    }
    /* Use the scan address until association, then match the BSSID. */
    {
        uint8_t second[6];for(unsigned i=0;i<6u;++i)second[i]=address[i];second[5]=(uint8_t)(second[5]+1u);
        FX_WRITE(0x600330e4u,0x7045u);
        FX_WRITE(0x60033048u,fun_radio_le32(second));FX_WRITE(0x6003304cu,fun_radio_le16(second+4));
        FX_WRITE(0x60033068u,0xffffffffu);fun_xtensa_update(0x6003306cu,0x1ffffu,0xffffu);
        if(bssid){
            fun_xtensa_update(0x60033004u,1u<<17,1u<<17);
            fun_xtensa_update(0x600330d8u,0x112u,0x2u);
            /* 0xa0[2:0] stays at the scan value 6: the native 7 passes no AP
             * beacons to this endpoint. */
        }else{
            FX_WRITE(0x60033000u,fun_radio_le32(address));
            fun_xtensa_update(0x60033004u,0x3ffffu,fun_radio_le16(address+4));
            FX_WRITE(0x60033020u,0xffffffffu);FX_WRITE(0x60033024u,0x1ffffu);
            fun_xtensa_update(0x600330d8u,0x112u,0x110u);
            fun_xtensa_update(0x600330a0u,7u,6u);
        }
    }
    return 0;
}
/* Standalone ESP-NOW under the station candidate: native ESP-NOW has slot-0
 * policy 0x7045 (November 3 snapshot), not the scan value. */
static inline int fun_s3_radio_espnow_station_filter(const uint8_t *address)
{
    (void)address;fun_xtensa_update(0x600330d8u,0x112u,0);return 0;
}
/* Caller must zero-initialize *r before the first call so r->active is defined. */
static inline int fun_s3_radio_init(fun_s3_radio *r,unsigned channel,const uint8_t *address)
{
    if(!r || r->active || !address || (address[0]&1u) || channel<1u || channel>13u)return -2;
    for(unsigned i=0;i<sizeof(*r);++i)((uint8_t*)r)[i]=0;
    r->saved_clock=FX_READ(0x600c0060u);r->saved_period=FX_READ(0x600c0010u);
    r->saved_ldo=FX_READ(0x600081fcu);r->saved_mhz=fun_cpu_mhz();
    fun_s3_rf_analog_result rf={0};fun_s3_pbus_result pbus;unsigned entries=0;
    int result=fun_s3_rf_analog_start(2407u+5u*channel,&rf);
    if(!result){r->clock_changed=1;result=fun_s3_clock80();}
    if(!result)result=fun_s3_pbus_init(&pbus);
    if(!result)result=fun_s3_rx_uncalibrated_start_channel(channel,&entries);
    if(!result)result=fun_s3_mac_tx_init(10000);
    if(!result)result=fun_s3_radio_coex_init();
    if(!result)result=fun_s3_tx_uncalibrated_gain(63);
    for(unsigned i=0;!result && i<4;++i){
#ifdef FUN_WIFI_CSI_ENDPOINT
        fun_radio_put32(r->rx_bytes[i]+FUN_S3_RX_BUFFER_BYTES,0xdecafc51u);
#endif
        result=fun_s3_rx_descriptor_init(r->rx+i,(uint32_t)(uintptr_t)r->rx_bytes[i],FUN_S3_RX_BUFFER_BYTES,
            i<3?(uint32_t)(uintptr_t)(r->rx+i+1):0);
    }
    if(!result)result=fun_s3_radio_rx_attach((uint32_t)(uintptr_t)r->rx,10000);
    if(!result)result=fun_s3_radio_own_filter(address,0);
    if(!result)fun_s3_normal_rx_policy();
    if(result){r->fault=result;fun_s3_radio_stop(r);return result;}
    r->rx_tail=3;r->tx_aifsn=2;r->tx_backoff=3;r->active=1;
#ifdef FUN_RADIO_CSI_AFTER_START
    FUN_RADIO_CSI_AFTER_START(channel);
#endif
r->last_cycle=fun_cycle_count();return 0;
}
/* A returned frame borrows one completed DMA buffer until release. Never call
 * RX again or reset this context while that view is in use. FCS is stripped
 * by this MAC mode. Return1 is native-integrity-qualified. Return2 is a
 * length-bounded protected data frame with nonzero native status: UNTRUSTED,
 * only for a bound software CCMP authenticator. Never plaintext/ESP-NOW. */
static inline int fun_s3_radio_recycle_span(fun_s3_radio *r,unsigned count)
{
    for(unsigned i=0;i<count;++i){
        int result=fun_s3_mac_rx_append(r->rx+r->rx_tail,r->rx+r->rx_head,10000);
        if(result){r->fault=result;fun_s3_radio_stop(r);return result;}
        r->rx_tail=r->rx_head;r->rx_head=(r->rx_head+1u)&3u;
    }
    return 0;
}
static inline int fun_s3_radio_receive(fun_s3_radio *r,fun_s3_radio_packet *packet)
{
    if(!r || !packet || !r->active)return -2;
    if(r->rx_borrowed)return -3;
    FXMAC_FENCE();fun_s3_rx_descriptor *d=r->rx+r->rx_head;
    if(d->flags&0x80000000u)return 0;
    if(!(d->flags&0x40000000u)){
        unsigned span=1u,found_eof=0u;
        while(span<3u){
            unsigned idx=(r->rx_head+span)&3u;
            if(idx==r->rx_tail)break;
            FXMAC_FENCE();uint32_t f=r->rx[idx].flags;
            if(f&0x80000000u)return 0;
            ++span;
            if(f&0x40000000u){found_eof=1u;break;}
        }
        if(!found_eof){
            FXMAC_FENCE();
            if(r->rx[r->rx_tail].flags&0x80000000u)return 0;
            ++r->rx_bad;r->fault=-4;fun_s3_radio_stop(r);return -4;
        }
        ++r->rx_bad;
        int rc=fun_s3_radio_recycle_span(r,span);
        return rc?rc:-4;
    }
    unsigned bytes=(d->flags>>12)&4095u;const uint8_t *p=r->rx_bytes[r->rx_head];
    ++r->rx_count;
#ifdef FUN_RADIO_CSI_OBSERVE
    unsigned prefix=48u,status=44u;
    if(bytes>FUN_S3_RX_BUFFER_BYTES){++r->rx_bad;int rc=fun_s3_radio_recycle_span(r,1u);return rc?rc:-4;}
#ifdef FUN_WIFI_CSI_ENDPOINT
    if(fun_radio_le32(p+FUN_S3_RX_BUFFER_BYTES)!=0xdecafc51u){r->fault=-6;fun_s3_radio_stop(r);return -6;}
#endif
    FUN_RADIO_CSI_OBSERVE(FUN_CSI_S3,p,bytes,0);
    fun_csi_native_view csi_view;
    int csi_result=fun_csi_native_view_parse(FUN_CSI_S3,p,bytes,&csi_view);
    if(csi_result!=0 && csi_result!=FUN_CSI_EMPTY){++r->rx_bad;int rc=fun_s3_radio_recycle_span(r,1u);return rc?rc:-4;}
    prefix=csi_view.frame_offset;status=csi_view.status_offset;
    unsigned length=fun_radio_le32(p+status)&4095u;
    if(length<28u || bytes!=prefix+((length-4u+3u)&~3u)){++r->rx_bad;int rc=fun_s3_radio_recycle_span(r,1u);return rc?rc:-4;}
    *packet=(fun_s3_radio_packet){p+prefix,length-4u,(int8_t)p[0],p[status+3u]};
    if(p[status+3u]){
        ++r->rx_bad;
        if((p[prefix]&12u)==8u&&(p[prefix+1u]&0x40u)){r->rx_borrowed=1;return 2;}
        int rc=fun_s3_radio_recycle_span(r,1u);return rc?rc:-4;
    }
#else
    unsigned length=bytes>=48u?fun_radio_le32(p+44)&4095u:0;
    if(bytes>1600u || length<28u || bytes!=48u+((length-4u+3u)&~3u)){
        ++r->rx_bad;int rc=fun_s3_radio_recycle_span(r,1u);return rc?rc:-4;
    }
    *packet=(fun_s3_radio_packet){p+48,length-4u,(int8_t)p[0],p[47]};
    if(p[47]){
        ++r->rx_bad;
        if((p[48]&12u)==8u&&(p[49]&0x40u)){r->rx_borrowed=1;return 2;}
        int rc=fun_s3_radio_recycle_span(r,1u);return rc?rc:-4;
    }
#endif
    r->rx_borrowed=1;
    return 1;
}
/* software_ccmp grants only dispatch to authentication, never trust. */
static inline int fun_s3_radio_can_dispatch(int status,unsigned software_ccmp)
{return status==1||(status==2&&software_ccmp);}
static inline int fun_s3_radio_release(fun_s3_radio *r)
{
    if(!r || !r->active || !r->rx_borrowed)return -2;
    int result=fun_s3_mac_rx_append(r->rx+r->rx_tail,r->rx+r->rx_head,10000);
    if(result){r->fault=result;fun_s3_radio_stop(r);return result;}
    r->rx_tail=r->rx_head;r->rx_head=(r->rx_head+1u)&3u;r->rx_borrowed=0;return 0;
}
static inline int fun_s3_radio_send(fun_s3_radio *r,const uint8_t *frame,unsigned bytes)
{
    if(!r || !r->active || !frame || bytes<24u || bytes>1596u)return -2;
    if(r->tx_active)return -3;
#ifdef FUN_RADIO_CSI_TX_BEGIN
    FUN_RADIO_CSI_TX_BEGIN(frame,bytes);
#endif
    fun_radio_move(r->tx_bytes,frame,bytes);for(unsigned i=0;i<4;++i)r->tx_bytes[bytes+i]=0;
    int result=fun_s3_tx_descriptor(&r->tx,(uint32_t)(uintptr_t)r->tx_bytes,1600,bytes);
    /* Fixed1Mbps long-preamble unicast reserves SIFS10 + ACK(192+14*8)
     * =314us. Duration is excluded from CCMP AAD; ciphertext/PN stay intact.
     * Explicit caller durations and no-ACK group/control frames are retained. */
    unsigned duration=fun_s3_tx_duration(r->tx_bytes,bytes);
    fun_radio_put16(r->tx_bytes+2,(uint16_t)duration);
    if(!result)result=fun_s3_mac_tx_queue_backoff_duration_rts(0,(uint32_t)(uintptr_t)&r->tx,bytes,FUN_S3_RADIO_RATE,r->tx_aifsn,r->tx_backoff&1023u,duration,!(r->tx_bytes[4]&1u));
    if(result)return result;
    r->tx_active=1;r->tx_started=fun_cycle_count();return 0;
}
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems. */
/* 1 means kind2 DMA/MAC completion, never a unicast ACK. Native kind1 is
 * lmacProcessTxTimeout, NOT success: return-4 and use the existing FULL MAC
 * reset/power shutdown before returning ownership. Software deadline is-1.
 * Both targets independently verified; Source references in docs/radio-sources.json.
 * No partial FES cancellation or speculative extra W1C is introduced. */
static inline int fun_s3_radio_tx_poll(fun_s3_radio *r)
{
    if(!r || !r->active)return -2;
    if(!r->tx_active)return 0;
    int fault=(FX_READ(0x60033ca8u)&0x00010000u)?-4:0;
    uint32_t pmd=0;
    if(!fault && (fun_s3_mac_tx_complete_latched(&pmd)&1u)){r->tx_pmd=pmd;r->tx_active=0;++r->tx_count;return 1;}
    if(!fault && (uint32_t)(fun_cycle_count()-r->tx_started)>=80000000u)fault=-1;
    if(fault){
        r->tx_fault_plcp=FX_READ(0x60033d08u);
        r->tx_fault_queue=FX_READ(0x60033ca8u);
        r->tx_fault_kind2=FX_READ(0x60033cb0u);
        r->tx_fault_pmd=FX_READ(0x60034320u);
        FXMAC_FENCE();r->tx_fault_descriptor=r->tx.flags;
        r->fault=fault;fun_s3_radio_stop(r);return fault;
    }
    return 0;
}
#endif

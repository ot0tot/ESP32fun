/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems. */
/* SPDX-License-Identifier: MIT AND Apache-2.0 */
/* Single-owner C3 source PHY/MAC adapter. No vendor radio archive.
 * Underlying adapted headers retain their own notices. No sensitivity or
 * TX power calibration claim; raw MAC completion does not assert peer ACK. */
#ifndef FUN_C3_RADIO_DUPLEX_H
#define FUN_C3_RADIO_DUPLEX_H
#include "rf_analog_start.h"
#include "clock80.h"
#include "pbus_init.h"
#include "rx_gain.h"
#include "mac_rx.h"
#include "mac_tx.h"
#include "rx_policy.h"
#include "../fun_radio_packet.h"
#ifdef FUN_RADIO_CSI_OBSERVE
#include "../csi/native.h"
#endif
#ifndef FUN_C3_RX_BUFFER_BYTES
#define FUN_C3_RX_BUFFER_BYTES 1600u
#endif
#ifdef FUN_WIFI_CSI_ENDPOINT
#define FUN_C3_RX_SLOT_BYTES (FUN_C3_RX_BUFFER_BYTES+4u)
#else
#define FUN_C3_RX_SLOT_BYTES FUN_C3_RX_BUFFER_BYTES
#endif
typedef struct {
    legacy_c3_clock_state clock;
    legacy_c3_rx_descriptor rx[4],tx;
    uint8_t rx_bytes[4][FUN_C3_RX_SLOT_BYTES],tx_bytes[1600];
    uint64_t cycles;
    uint32_t last_cycle,tx_started;
    unsigned active,rx_head,rx_tail,rx_borrowed,tx_active,rx_count,rx_bad,tx_count;
    unsigned last_rx_state,last_rx_bytes,last_rx_control;
    /* Slot0 PMD latched before the completion W1C. status=(pmd>>12)&15:
     * 0 peer ACK received, 5 ACK timeout (native lmacProcessAckTimeout). */
    uint32_t tx_pmd;
    /* AIFSN and backoff slots (0..1023) for the next send; init leaves the
     * initial values 2 and 3. Slots are the MAC's 9 us short slots, as native. */
    unsigned tx_aifsn,tx_backoff;
    /* Latched before shutdown on timeout; raw observables, not ACK status. */
    uint32_t tx_fault_plcp,tx_fault_queue,tx_fault_pmd,tx_fault_descriptor,tx_fault_kind2;
    int fault;
} fun_c3_radio;
typedef struct {const uint8_t *frame;unsigned bytes;int rssi_raw;unsigned rx_state;} fun_c3_radio_packet;
static inline uint64_t fun_c3_radio_now_us(fun_c3_radio *r)
{
    uint32_t now=fun_cycle_count();r->cycles+=(uint32_t)(now-r->last_cycle);r->last_cycle=now;
    return r->cycles/80u;
}
static inline void fun_c3_radio_stop(fun_c3_radio *r)
{
#ifdef FUN_RADIO_CSI_BEFORE_STOP
    FUN_RADIO_CSI_BEFORE_STOP();
#endif
    legacy_c3_mac_tx_stop();legacy_c3_mac_rx_stop();
    fun_c3_radio_update(C3_RADIO_RESET_REG,4u,4u);Delay_Us(2);
    fun_c3_radio_update(C3_RADIO_RESET_REG,4u,0);Delay_Us(2);
    fun_c3_radio_power_off();
    fun_c3_radio_update(C3_RADIO_CLOCK_REG,64u,0);
    if(r->clock.active)legacy_c3_clock_restore(&r->clock);
    r->active=r->tx_active=r->rx_borrowed=0;
}
static inline int fun_c3_radio_own_filter(const uint8_t *address,const uint8_t *bssid)
{
    if(!address || (address[0]&1u))return -2;
    fun_c3_radio_update(0x60033064u,0x10000u,0);
    LEGACY_WRITE(0x60033040u,fun_radio_le32(address));
    LEGACY_WRITE(0x60033044u,fun_radio_le16(address+4));
    LEGACY_WRITE(0x60033060u,0xffffffffu);LEGACY_WRITE(0x60033064u,0x1ffffu);
    fun_c3_radio_update(0x60033024u,0x10000u,0);
    if(bssid){
        LEGACY_WRITE(0x60033000u,fun_radio_le32(bssid));
        fun_c3_radio_update(0x60033004u,0xffffu,fun_radio_le16(bssid+4));
        LEGACY_WRITE(0x60033020u,0xffffffffu);LEGACY_WRITE(0x60033024u,0x1ffffu);
    }
    /* Use the scan address until association, then match the BSSID. */
    {
        uint8_t second[6];for(unsigned i=0;i<6u;++i)second[i]=address[i];second[5]=(uint8_t)(second[5]+1u);
        LEGACY_WRITE(0x600330e4u,0x7045u);
        LEGACY_WRITE(0x60033048u,fun_radio_le32(second));LEGACY_WRITE(0x6003304cu,fun_radio_le16(second+4));
        LEGACY_WRITE(0x60033068u,0xffffffffu);fun_c3_radio_update(0x6003306cu,0x1ffffu,0xffffu);
        if(bssid){
            /* The C3 BSSID match uses bit 16, the S3 bit 17. */
            fun_c3_radio_update(0x60033004u,3u<<16,1u<<16);
            fun_c3_radio_update(0x600330d8u,0x112u,0x2u);
        }else{
            LEGACY_WRITE(0x60033000u,fun_radio_le32(address));
            fun_c3_radio_update(0x60033004u,0x3ffffu,fun_radio_le16(address+4));
            LEGACY_WRITE(0x60033020u,0xffffffffu);LEGACY_WRITE(0x60033024u,0x1ffffu);
            fun_c3_radio_update(0x600330d8u,0x112u,0x110u);
            fun_c3_radio_update(0x600330a0u,7u,6u);
        }
    }
    return 0;
}
/* Standalone ESP-NOW: native ESP-NOW has 0xd8 = 0x7045, not the scan value. */
static inline int fun_c3_radio_espnow_station_filter(const uint8_t *address)
{
    (void)address;fun_c3_radio_update(0x600330d8u,0x112u,0);return 0;
}
/* Caller must zero-initialize *r before the first call so r->active is defined. */
static inline int fun_c3_radio_init(fun_c3_radio *r,unsigned channel,const uint8_t *address)
{
    if(!r || r->active || !address || (address[0]&1u) || channel<1u || channel>13u)return -2;
    for(unsigned i=0;i<sizeof(*r);++i)((uint8_t*)r)[i]=0;
    legacy_c3_rf_result rf={0};legacy_c3_pbus_result pbus;unsigned entries=0;
    int result=legacy_c3_rf_start(2407u+5u*channel,&rf);
    if(!result)result=legacy_c3_clock80(&r->clock);
    if(!result)result=legacy_c3_pbus_init(&pbus);
    if(!result)result=legacy_c3_rx_uncalibrated_start_channel(channel,&entries);
    if(!result)result=legacy_c3_mac_tx_init(10000);
    if(!result)result=legacy_c3_tx_uncalibrated_gain(63);
    for(unsigned i=0;!result && i<4;++i){
#ifdef FUN_WIFI_CSI_ENDPOINT
        fun_radio_put32(r->rx_bytes[i]+FUN_C3_RX_BUFFER_BYTES,0xdecafc51u);
#endif
        result=legacy_c3_rx_descriptor_init(r->rx+i,(uint32_t)(uintptr_t)r->rx_bytes[i],FUN_C3_RX_BUFFER_BYTES,
            i<3?(uint32_t)(uintptr_t)(r->rx+i+1):0);
    }
    if(!result)result=legacy_c3_mac_rx_attach((uint32_t)(uintptr_t)r->rx,10000);
    if(!result)result=fun_c3_radio_own_filter(address,0);
    if(!result)legacy_c3_normal_rx_policy();
    if(result){r->fault=result;fun_c3_radio_stop(r);return result;}
    r->rx_tail=3;r->tx_aifsn=2;r->tx_backoff=3;r->active=1;
#ifdef FUN_RADIO_CSI_AFTER_START
    FUN_RADIO_CSI_AFTER_START(channel);
#endif
r->last_cycle=fun_cycle_count();return 0;
}
/* A returned frame borrows one completed DMA buffer until release. Never call
 * RX again or reset this context while that view is in use. FCS is stripped
 * by this MAC mode. Return1 is native-integrity-qualified. Return2 is a
 * length-bounded protected data frame with a nonzero native status: it is
 * UNTRUSTED and may only enter a software authenticated-decryption path.
 * Never treat return2 as a valid plaintext frame or ESP-NOW packet. */
static inline int fun_c3_radio_recycle_span(fun_c3_radio *r,unsigned count)
{
    for(unsigned i=0;i<count;++i){
        int result=legacy_c3_mac_rx_append(r->rx+r->rx_tail,r->rx+r->rx_head,10000);
        if(result){r->fault=result;fun_c3_radio_stop(r);return result;}
        r->rx_tail=r->rx_head;r->rx_head=(r->rx_head+1u)&3u;
    }
    return 0;
}
static inline int fun_c3_radio_receive(fun_c3_radio *r,fun_c3_radio_packet *packet)
{
    if(!r || !packet || !r->active)return -2;
    if(r->rx_borrowed)return -3;
    LEGACY_MAC_FENCE();legacy_c3_rx_descriptor *d=r->rx+r->rx_head;
    if(d->flags&0x80000000u)return 0;
    if(!(d->flags&0x40000000u)){
        unsigned span=1u,found_eof=0u;
        while(span<3u){
            unsigned idx=(r->rx_head+span)&3u;
            if(idx==r->rx_tail)break;
            LEGACY_MAC_FENCE();uint32_t f=r->rx[idx].flags;
            if(f&0x80000000u)return 0;
            ++span;
            if(f&0x40000000u){found_eof=1u;break;}
        }
        if(!found_eof){
            LEGACY_MAC_FENCE();
            if(r->rx[r->rx_tail].flags&0x80000000u)return 0;
            ++r->rx_bad;r->fault=-4;fun_c3_radio_stop(r);return -4;
        }
        ++r->rx_bad;
        int rc=fun_c3_radio_recycle_span(r,span);
        return rc?rc:-4;
    }
    unsigned bytes=(d->flags>>12)&4095u;const uint8_t *p=r->rx_bytes[r->rx_head];
    ++r->rx_count;
#ifdef FUN_RADIO_CSI_OBSERVE
    unsigned prefix=48u,status=44u;
    if(bytes>FUN_C3_RX_BUFFER_BYTES){++r->rx_bad;int rc=fun_c3_radio_recycle_span(r,1u);return rc?rc:-4;}
#ifdef FUN_WIFI_CSI_ENDPOINT
    if(fun_radio_le32(p+FUN_C3_RX_BUFFER_BYTES)!=0xdecafc51u){r->fault=-6;fun_c3_radio_stop(r);return -6;}
#endif
    FUN_RADIO_CSI_OBSERVE(FUN_CSI_C3,p,bytes,0);
    fun_csi_native_view csi_view;
    int csi_result=fun_csi_native_view_parse(FUN_CSI_C3,p,bytes,&csi_view);
    if(csi_result!=0 && csi_result!=FUN_CSI_EMPTY){++r->rx_bad;int rc=fun_c3_radio_recycle_span(r,1u);return rc?rc:-4;}
    prefix=csi_view.frame_offset;status=csi_view.status_offset;
    unsigned length=fun_radio_le32(p+status)&4095u;
    if(length<28u || bytes!=prefix+((length-4u+3u)&~3u)){++r->rx_bad;int rc=fun_c3_radio_recycle_span(r,1u);return rc?rc:-4;}
    *packet=(fun_c3_radio_packet){p+prefix,length-4u,(int8_t)p[0],p[status+3u]};
    if(p[status+3u]){
        ++r->rx_bad;
        if((p[prefix]&12u)==8u&&(p[prefix+1u]&0x40u)){r->rx_borrowed=1;return 2;}
        int rc=fun_c3_radio_recycle_span(r,1u);return rc?rc:-4;
    }
    r->last_rx_state=p[status+3u];r->last_rx_bytes=bytes;r->last_rx_control=fun_radio_le16(p+prefix);
#else
    unsigned length=bytes>=48u?fun_radio_le32(p+44)&4095u:0;
    r->last_rx_state=bytes>=48u?p[47]:255u;r->last_rx_bytes=bytes;
    r->last_rx_control=bytes>=50u?fun_radio_le16(p+48):0;
#ifdef FUN_CONTROL_RX_NATIVE
    if(bytes>=48u&&bytes<=1600u&&length==14u)FUN_CONTROL_RX_NATIVE(p,bytes,length);
#endif
    if(bytes>1600u || length<28u || bytes!=48u+((length-4u+3u)&~3u)){
        ++r->rx_bad;int rc=fun_c3_radio_recycle_span(r,1u);return rc?rc:-4;
    }
    *packet=(fun_c3_radio_packet){p+48,length-4u,(int8_t)p[0],p[47]};
    if(p[47]){
        ++r->rx_bad;
        if((p[48]&12u)==8u && (p[49]&0x40u)){r->rx_borrowed=1;return 2;}
        int rc=fun_c3_radio_recycle_span(r,1u);return rc?rc:-4;
    }
#endif
    r->rx_borrowed=1;
    return 1;
}
static inline int fun_c3_radio_release(fun_c3_radio *r)
{
    if(!r || !r->active || !r->rx_borrowed)return -2;
    int result=legacy_c3_mac_rx_append(r->rx+r->rx_tail,r->rx+r->rx_head,10000);
    if(result){r->fault=result;fun_c3_radio_stop(r);return result;}
    r->rx_tail=r->rx_head;r->rx_head=(r->rx_head+1u)&3u;r->rx_borrowed=0;return 0;
}
static inline int fun_c3_radio_send(fun_c3_radio *r,const uint8_t *frame,unsigned bytes)
{
    if(!r || !r->active || !frame || bytes<24u || bytes>1596u)return -2;
    if(r->tx_active)return -3;
#ifdef FUN_RADIO_CSI_TX_BEGIN
    FUN_RADIO_CSI_TX_BEGIN(frame,bytes);
#endif
    fun_radio_move(r->tx_bytes,frame,bytes);for(unsigned i=0;i<4;++i)r->tx_bytes[bytes+i]=0;
    int result=legacy_c3_tx_descriptor(&r->tx,(uint32_t)(uintptr_t)r->tx_bytes,1600,bytes);
    /* Fixed1Mbps long-preamble unicast reserves SIFS10 + ACK(192+14*8)
     * =314us. Duration is excluded from CCMP AAD; ciphertext/PN stay intact.
     * Explicit caller durations and no-ACK group/control frames are retained. */
    unsigned duration=legacy_c3_tx_duration(r->tx_bytes,bytes);
    fun_radio_put16(r->tx_bytes+2,(uint16_t)duration);
    if(!result)result=legacy_c3_mac_tx_queue_backoff_duration_rts(0,(uint32_t)(uintptr_t)&r->tx,bytes,FUN_C3_RADIO_RATE,r->tx_aifsn,r->tx_backoff&1023u,duration,!(r->tx_bytes[4]&1u));
    if(result)return result;
    r->tx_active=1;r->tx_started=fun_cycle_count();
    return 0;
}
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems. */
/* 1 means kind2 DMA/MAC completion; tx_pmd then holds the ACK outcome for a
 * unicast frame (status 0 ACK, 5 ACK timeout). Native kind1 is
 * lmacProcessTxTimeout, NOT success: return-4 and use the existing FULL MAC
 * reset/power shutdown before returning ownership. Software deadline is-1.
 * Both targets independently verified; Source references in docs/radio-sources.json.
 * No partial FES cancellation or speculative extra W1C is introduced. */
static inline int fun_c3_radio_tx_poll(fun_c3_radio *r)
{
    if(!r || !r->active)return -2;
    if(!r->tx_active)return 0;
    uint32_t kind1=LEGACY_READ(0x60033ca8u);
    int fault=(kind1&0x00010000u)?-4:0;
    uint32_t pmd=0;
    if(!fault && (legacy_c3_mac_tx_complete_latched(&pmd)&1u)){r->tx_pmd=pmd;r->tx_active=0;++r->tx_count;return 1;}
    if(!fault && (uint32_t)(fun_cycle_count()-r->tx_started)>=80000000u)fault=-1;
    if(fault){
        r->tx_fault_plcp=LEGACY_READ(0x60033d08u);
        r->tx_fault_queue=LEGACY_READ(0x60033ca8u);
        r->tx_fault_kind2=LEGACY_READ(0x60033cb0u);
        r->tx_fault_pmd=LEGACY_READ(0x60034320u);
        LEGACY_MAC_FENCE();r->tx_fault_descriptor=r->tx.flags;
        r->fault=fault;fun_c3_radio_stop(r);return fault;
    }
    return 0;
}
#endif

/* SPDX-License-Identifier: MIT */
/* C5 radio for the station state machine, over
 * the source MAC adapter. The enclosing image owns PHY power, PLL and gain:
 * init/stop start and stop only the MAC adapter. init on another channel
 * calls the caller's tune hook (PLL + RX channel registers, MAC stopped);
 * without one, other channels are refused.
 * TX status: the MAC does not retransmit; an addressed frame without a
 * per-frame ACK (mac_tx.h fun_c5_mac_cck_poll) reports PMD status 5 so the station
 * resends it, an ACKed or group frame reports 0. Rate FUN_C5_RADIO_RATE
 * (CCK code 0..3 = 1/2/5.5/11 Mbps, default 1 Mbps), native power word
 * 0x05050005 (uncalibrated). */
#ifndef FUN_C5_RADIO_H
#define FUN_C5_RADIO_H
#include "../fun_radio_packet.h"
#include "mac_adapter.h"
#ifndef FUN_C5_RADIO_POWER
#define FUN_C5_RADIO_POWER 0x05050005u /* native CCK per-rate power word */
#endif
#ifndef FUN_C5_RADIO_RATE
#define FUN_C5_RADIO_RATE 0u
#endif
typedef struct {
    fun_c5_mac_adapter *mac; /* caller places it inside the MAC DMA segment */
    void (*delay_us)(unsigned);
    int (*tune)(unsigned channel); /* optional, called with the MAC stopped */
    unsigned channel;        /* channel the caller's PHY is tuned to */
    unsigned active,tx_active,tx_ack,rx_bad,rx_borrowed,rx_count,tx_count;
    unsigned tx_aifsn,tx_backoff; /* next send: native AIFSN and selected slots */
    uint32_t tx_pmd,tx_fault_end,tx_fault_completion;int fault;
    uint32_t tx_last_end,tx_last_completion; /* MAC report of the last completed frame */
    uint32_t tx_ackint_base,tx_last_ackint; /* WDEVRX_ACK_INT_CNT (0x600a437c) at send, and its delta at completion */
    /* At a TX fault: completion bits (4cb8), queue control (4ca8), descriptor
     * flags (owner bit31 still set: DMA never took the frame), PHY state (0890). */
    uint32_t tx_fault_done,tx_fault_queue,tx_fault_descriptor,tx_fault_phy;
    uint32_t last_cycle;uint64_t cycles;
    uint8_t tx_bytes[1600];
} fun_c5_radio;
typedef struct {const uint8_t *frame;unsigned bytes;int rssi_raw;unsigned rx_state;} fun_c5_radio_packet;
static inline uint32_t fun_c5_radio_now_us(fun_c5_radio *r)
{
    uint32_t now=fun_cycle_count();r->cycles+=(uint32_t)(now-r->last_cycle);r->last_cycle=now;
    return (uint32_t)(r->cycles/fun_cpu_mhz());
}
static inline void fun_c5_radio_stop(fun_c5_radio *r)
{
#ifdef FUN_RADIO_CSI_BEFORE_STOP
    FUN_RADIO_CSI_BEFORE_STOP();
#endif
    if(r->mac&&r->mac->active)(void)fun_c5_mac_adapter_stop(r->mac);
    r->active=r->tx_active=r->rx_borrowed=0;
}
static inline int fun_c5_radio_own_filter(const uint8_t *address,const uint8_t *bssid)
{
    return fun_c5_mac_station_filter(0,address,bssid);
}
static inline int fun_c5_radio_init(fun_c5_radio *r,unsigned channel,const uint8_t *address)
{
    if(!r||r->active||!r->mac||!r->delay_us||!address||(address[0]&1u))return -2;
    if(channel!=r->channel){
        if(!r->tune||channel<1u||channel>13u)return FUN_RADIO_UNSUPPORTED;
        int tuned=r->tune(channel);if(tuned)return tuned;
        r->channel=channel;
    }
    /* A failed quiesce leaves DMA live: never reuse those buffers. */
    if(r->mac->poison_reason==6u)return -4;
    for(unsigned k=0;k<sizeof(*r->mac);k++)((volatile uint8_t *)r->mac)[k]=0;
    fun_c5_mac_arena arena={FUN_C5_MAC_PHYSICAL(r->mac),FUN_C5_MAC_PHYSICAL(r->mac)+(uint32_t)sizeof(*r->mac)};
    int result=fun_c5_mac_adapter_start(r->mac,arena,FUN_C5_MAC_FCS_STRIPPED,20000,r->delay_us);
    if(!result)result=fun_c5_radio_own_filter(address,0);
    if(result){r->fault=result;fun_c5_radio_stop(r);return result;}
#if !defined(FUN_C5_CLOCK_FORCE_RELEASE) || FUN_C5_CLOCK_FORCE_RELEASE
    /* Release the modem clock force-on bits bb_start sets in 0x600a9c08
     * (WIFIBB, WIFI_APB, FE, FE_APB = 0x1d); native leaves the register 0 and
     * the ICG map (0x600a9c0c) keeps the clocks on in the active state. With
     * WIFIBB forced on, legacy OFDM TX plays a 2x-fast 4 us short-training
     * field and stops (HackRF decode, Nov 6); DSSS is unaffected. */
    fun_c5_mac_update(0x600a9c08u,0x1du,0);
#endif
    r->tx_active=r->rx_borrowed=0;r->tx_aifsn=2u;r->tx_backoff=1u;
    r->last_cycle=fun_cycle_count();r->active=1;
#ifdef FUN_RADIO_CSI_AFTER_START
    FUN_RADIO_CSI_AFTER_START(channel);
#endif
return 0;
}
/* 1: native-qualified frame, 2: UNTRUSTED protected candidate (software CCMP
 * only), negative: rejected. The view borrows a DMA buffer until release. A
 * poisoned adapter deactivates the radio so the next tx_poll reports a fault. */
static inline int fun_c5_radio_receive(fun_c5_radio *r,fun_c5_radio_packet *packet)
{
    if(!r||!packet||!r->active)return -2;
    if(r->rx_borrowed)return -3;
    fun_c5_mac_receive_packet p={0};int result=fun_c5_mac_adapter_receive(r->mac,&p);
    if(r->mac->poisoned){r->fault=result;fun_c5_radio_stop(r);return result<0?result:-4;}
    if(result<=0){if(result)++r->rx_bad;return result;}
    *packet=(fun_c5_radio_packet){p.mpdu.frame,p.mpdu.length,p.mpdu.rssi,p.native_status};
    r->rx_borrowed=1;++r->rx_count;if(result==2)++r->rx_bad;
    return result;
}
static inline int fun_c5_radio_release(fun_c5_radio *r)
{
    if(!r||!r->active||!r->rx_borrowed)return -2;
    int result=fun_c5_mac_adapter_release(r->mac);r->rx_borrowed=0;
    if(result){r->fault=result;fun_c5_radio_stop(r);}
    return result;
}
static inline int fun_c5_radio_send(fun_c5_radio *r,const uint8_t *frame,unsigned bytes)
{
    if(!r||!r->active||!frame||bytes<24u||bytes>1596u)return -2;
    if(r->tx_active)return -3;
#ifdef FUN_RADIO_CSI_TX_BEGIN
    FUN_RADIO_CSI_TX_BEGIN(frame,bytes);
#endif
    if(r->tx_aifsn>15u||r->tx_backoff>1023u)return -2;
    if(frame!=r->tx_bytes)fun_radio_move(r->tx_bytes,frame,bytes);
    unsigned group=r->tx_bytes[4]&1u,control=(r->tx_bytes[0]&12u)==4u;
    /* SIFS 10 + 1 Mbps long-preamble ACK 304 us for CCK; OFDM ACK (16 us SIFS
     * + signal extension + response-rate ACK) for OFDM codes 8..15, matching
     * C3/S3/D4. Outside the CCMP AAD. */
    static const uint8_t ofdm_ack_us[8]={44,44,48,60,44,44,48,60};
    unsigned default_duration=(FUN_C5_RADIO_RATE>=8u&&FUN_C5_RADIO_RATE<16u)?ofdm_ack_us[FUN_C5_RADIO_RATE-8u]:314u;
    if(!group&&!control&&!fun_radio_le16(r->tx_bytes+2))fun_radio_put16(r->tx_bytes+2,(uint16_t)default_duration);
    r->tx_ack=!group&&!control;
    const fun_c5_mac_cck_config config={FUN_C5_RADIO_POWER,0x3ffu,(uint16_t)r->tx_backoff,FUN_C5_RADIO_RATE,(uint8_t)r->tx_aifsn,0u,(uint8_t)r->tx_ack};
    r->tx_ackint_base=FUN_C5_MAC_READ(0x600a437cu);
    int result=fun_c5_mac_adapter_send(r->mac,r->tx_bytes,bytes,&config,fun_c5_radio_now_us(r),100000);
    if(r->mac->poisoned){r->fault=result;fun_c5_radio_stop(r);return result?result:-4;}
    if(result)return result;
    r->tx_active=1;return 0;
}
static inline int fun_c5_radio_tx_poll(fun_c5_radio *r)
{
    if(!r||!r->active)return -2;
    if(!r->tx_active)return 0;
    fun_c5_mac_tx_report report={0};
    int result=fun_c5_mac_adapter_tx_poll(r->mac,fun_c5_radio_now_us(r),&report);
    if(result==1){
        r->tx_pmd=r->tx_ack&&!report.ack?(5u<<12):0;r->tx_active=0;++r->tx_count;
        r->tx_last_end=report.end_flags;r->tx_last_completion=report.completion;
        r->tx_last_ackint=(FUN_C5_MAC_READ(0x600a437cu)-r->tx_ackint_base)&0xffffu;return 1;
    }
    if(result<0){
        r->tx_fault_end=report.end_flags;r->tx_fault_completion=report.completion;
        r->tx_fault_done=FUN_C5_MAC_READ(0x600a4cb8u);r->tx_fault_queue=FUN_C5_MAC_READ(0x600a4ca8u);
        FUN_C5_MAC_FENCE();r->tx_fault_descriptor=r->mac->tx.flags;r->tx_fault_phy=FUN_C5_MAC_READ(0x600a0890u);
        r->fault=result;fun_c5_radio_stop(r);return result;
    }
    return 0;
}
/* LPPERI_RNG_DATA (0x600b2808, clock LPPERI_CLK_EN bit24; pinned SDK
 * lpperi_reg.h), read while the RF/ADC entropy sources run. */
static inline int fun_c5_radio_random(void *user,uint8_t *out,size_t n)
{
    fun_c5_radio *r=(fun_c5_radio *)user;
    if(!r||!r->active||(!out&&n)||n>256u)return -2;
    if(!n)return 0;
    volatile uint32_t *clk=(volatile uint32_t *)(uintptr_t)0x600b2800u;
    *clk|=1u<<24;
    FUN_C5_MAC_FENCE();
    if(!(*clk&(1u<<24)))return -4;
    uint32_t previous=*(volatile uint32_t *)(uintptr_t)0x600b2808u;
    for(size_t i=0;i<n;i+=4){
        Delay_Us(2);
        uint32_t v=*(volatile uint32_t *)(uintptr_t)0x600b2808u;
        if(!v||v==0xffffffffu||v==previous)return -4;
        previous=v;
        for(size_t k=0;k<4u&&i+k<n;k++)out[i+k]=(uint8_t)(v>>(8u*k));
    }
    return 0;
}
#endif

/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems. */
/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of pinned C3 hal_mac.o / hal_mac_tx.o and the
 * immutable TX gain-RAM primitive at4003a63a. Input/license hashes in
 * docs/radio-sources.json. No radio archive or ROM TX controller is linked/called.
 * Diagnostic TX gain/DC/IQ controls below are explicitly uncalibrated.
 * Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef FUN_C3_MAC_TX_H
#define FUN_C3_MAC_TX_H
#include "mac_rx.h"
#ifdef ESP32FUN_ESP32C3
static inline int legacy_c3_tx_descriptor(legacy_c3_rx_descriptor *d,
    uint32_t buffer,unsigned capacity,unsigned bytes)
{
    if(bytes<24u || bytes>1596u || capacity<bytes+4u)return -2;
    int result=legacy_c3_rx_descriptor_init(d,buffer,capacity,0);
    if(result)return result;
    d->flags=capacity|((bytes+4u)<<12)|0xc0000000u;LEGACY_MAC_FENCE();return 0;
}
static inline int legacy_c3_mac_tx_init(unsigned budget)
{
    if(!budget)return -2;
    legacy_c3_mac_rx_stop();
    if(LEGACY_READ(C3_RADIO_RESET_REG)&4u)return -3;
    fun_c3_radio_update(C3_RADIO_RESET_REG,4u,4u);Delay_Us(2);
    fun_c3_radio_update(C3_RADIO_RESET_REG,4u,0);Delay_Us(2);
    fun_c3_radio_update(0x60026014u,64u,64u);
    fun_c3_radio_update(0x60033ca0u,0x00ff1000u,0);
    fun_c3_radio_update(0x60033d14u,2u,2u);
    while(budget && !(LEGACY_READ(0x60033d14u)&1u))--budget;
    if(!budget)return -1;
    LEGACY_WRITE(0x60033c34u,0);LEGACY_WRITE(0x60033c38u,0);LEGACY_WRITE(0x60033c24u,0);
    LEGACY_WRITE(0x60033c40u,0xffffffffu);
    fun_c3_radio_update(0x60033c6cu,0x8080a300u,0x8080a300u);
    for(unsigned i=0;i<4;++i){
        fun_c3_radio_update(0x600330d8u+4u*i,0x925u,0x45u);
        fun_c3_radio_update(0x60033100u+4u*i,0xffff0000u,0);
    }
    fun_c3_radio_update(0x60033c74u,8u,8u);
    fun_c3_radio_update(0x60033100u,0x05000000u,0x05000000u);
    fun_c3_radio_update(0x60033104u,0x05000000u,0x05000000u);
    fun_c3_radio_update(0x60033c6cu,0x200u,0x200u);
    fun_c3_radio_update(0x60033114u,0xf0u,0);
    fun_c3_radio_update(0x60033118u,0x8ff00000u,0x81b00000u);
    fun_c3_radio_update(0x60033c78u,3u,3u);
    fun_c3_radio_update(0x60033c10u,0xc0000fffu,0xc00000f0u);
    fun_c3_radio_update(0x60033c14u,0xfffu,0xf0u);
    fun_c3_radio_update(0x60033c18u,0xfffu,0xf0u);
    fun_c3_radio_update(0x60033c94u,0xf0u,0x40u);
    fun_c3_radio_update(0x60033c54u,0xffff0000u,0xffff0000u);
    fun_c3_radio_update(0x60033c88u,0x0f000000u,0);
    fun_c3_radio_update(0x600332b8u,2u,2u);
    fun_c3_radio_update(0x60033c5cu,0xfffffu,0xe0000u);
    fun_c3_radio_update(0x60033c60u,0xfffffu,0x80000u);
    fun_c3_radio_update(0x60033c64u,0xfff00000u,0x3fc00000u);
    fun_c3_radio_update(0x60033c00u,0xf0u,0);
    /* Remaining native hal_init prerequisites; CPU IRQs remain disabled. */
    fun_c3_radio_update(0x60033c6cu,0x10000000u,0x10000000u);
    fun_c3_radio_update(0x6003309cu,0x0010ffffu,0x00100201u);
    fun_c3_radio_update(0x60035084u,2u,2u);
    /* Software CCMP needs complete ciphertext. Native hal_crypto_init
     * truncates unknown-key protected RX to header-only records/state0xe4.
     * Retain MAC-reset crypto defaults. This explicit negative control is
     * for register experiments, never the default source connection. */
    LEGACY_WRITE(0x60033418u,0);
    LEGACY_WRITE(0x6003340cu,0x19191919u);
    LEGACY_WRITE(0x60033410u,0x00090a0bu);LEGACY_WRITE(0x60033414u,0x00050100u);
    LEGACY_WRITE(0x60033404u,0x00090a0bu);LEGACY_WRITE(0x60033408u,0x00050100u);
    LEGACY_WRITE(0x60033ca4u,0x00ff07ffu); /* independent W1C bits, no RMW */
    return 0;
}
/* plcp-4 = AIFSN<<24 | backoff<<12 | queue lifetime (hal_mac_tx_config_
 * edca/_timeout). The MAC waits for an idle medium, AIFS, then counts the
 * backoff slots down while idle. Native lmacTxFrame draws backoff =
 * hal_random() & (2^e-1) for every (re)transmission (docs/radio-sources.json). */
/* Fixed1Mbps long-preamble unicast: SIFS10 + ACK(192+14*8)us.
 * The source endpoint sends only this PHY rate; generic raw queues below
 * accept an explicit Duration instead. Preserve caller reservation values. */
static inline unsigned legacy_c3_tx_duration(const uint8_t *frame,unsigned bytes)
{
    if(!frame||bytes<24u)return 0;
    unsigned duration=(unsigned)frame[2]|((unsigned)frame[3]<<8);
#ifndef FUN_C3_RADIO_RATE
#define FUN_C3_RADIO_RATE 0u
#endif
    /* OFDM ACK: 16 us SIFS plus signal extension, then the ACK at the response rate. */
    static const uint8_t ofdm_ack_us[8]={44,44,48,60,44,44,48,60};
    if(!duration && !(frame[4]&1u) && (frame[0]&12u)!=4u)
        duration=FUN_C3_RADIO_RATE>=8u?ofdm_ack_us[FUN_C3_RADIO_RATE-8u]:314u;
    return duration;
}
/* Request RTS only for long unicast frames (Address 1 bit 0 clear). */
static inline unsigned legacy_c3_tx_plcp_policy(const uint8_t *frame,unsigned bytes)
{
    return (frame && bytes>=500u && !(frame[4]&1u))?9u:1u;
}
static inline int legacy_c3_mac_tx_queue_backoff_duration_rts(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate,unsigned aifsn,unsigned backoff,unsigned duration,unsigned allow_rts)
{
    if(slot>=4u || !legacy_c3_rx_dma_address(descriptor,12) || bytes<24u ||
       bytes>1596u || rate>15u || (rate>3u&&rate<8u) || !aifsn || aifsn>15u || backoff>1023u||duration>65535u)return -2;
    uintptr_t plcp=0x60033d08u-8u*slot;
    if(LEGACY_READ(plcp)&0xc0000000u)return -3;
    LEGACY_WRITE(0x60033cacu,1u<<slot); /* completion W1C */
    /* 1Mbps long preamble, own DMA descriptor, no aggregation. PLCP0 bits
     * 24..26=1 is ROM mac_tx_set_plcp0's ordinary-frame policy: unicast waits
     * for the peer ACK and reports PMD status 0/5 (docs/radio-sources.json). Group RA
     * frames complete without an ACK. No hardware retry: software resends. */
    /* Native lmacSetTxFrame derives low12 from remaining lifetime >>10,
     * not the ACK response interval. Use the same bounded0x3ff lifetime
     * observed on the S3 SDK control; C3 independently shares this setter
     * and lifetime arithmetic (docs/radio-sources.json). */
    LEGACY_WRITE(plcp-4u,(aifsn<<24)|(backoff<<12)|0x3ffu);
    /* Request RTS only when caller confirms unicast RA and bytes>=500. */
    LEGACY_WRITE(plcp,(descriptor&0xfffffu)|0x00600000u|((uint32_t)((allow_rts&&bytes>=500u)?9u:1u)<<24));
    LEGACY_WRITE(0x600342f8u-76u*slot,(bytes+4u)|(rate<<12));
    LEGACY_WRITE(0x600342fcu-76u*slot,0);
    /* Rate codes 0-3 long CCK, 8-15 legacy OFDM (0xb 6, 0xf 9, 0xa 12, 0xe 18,
     * 0x9 24, 0xd 36, 0x8 48, 0xc 54 Mbps). OFDM rates require separate validation; the
     * response-rate choice follows the C5 mac_tx.h table. */
    static const uint8_t ofdm_response[8]={9,9,10,11,9,9,10,11};
    unsigned response=rate<8u?rate:ofdm_response[rate-8u];
    LEGACY_WRITE(0x60034314u-76u*slot,0x00400020u|(response<<6));
    /* PHY payload vector is separate from MAC PLCP header length. */
    LEGACY_WRITE(0x60034310u-76u*slot,0x00400000u|(bytes+4u)|(rate<<28));
    LEGACY_WRITE(0x60034318u-76u*slot,duration|(duration<<16));
    LEGACY_WRITE(0x60034308u-76u*slot,0); /* HTSIG unused for legacy */
    LEGACY_MAC_FENCE();fun_c3_radio_update(plcp,0xc0000000u,0xc0000000u);return 0;
}
/* Raw callers without frame RA default to policy 1 (no RTS) so broadcast/multicast
 * frames are never stalled waiting for CTS. */
static inline int legacy_c3_mac_tx_queue_backoff_duration(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate,unsigned aifsn,unsigned backoff,unsigned duration)
{ return legacy_c3_mac_tx_queue_backoff_duration_rts(slot,descriptor,bytes,rate,aifsn,backoff,duration,0u); }
/* Native mac_tx_set_duration duplicates the header Duration into both halves
 * of the queue duration register. Legacy raw callers retain duration0. */
static inline int legacy_c3_mac_tx_queue_backoff(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate,unsigned aifsn,unsigned backoff)
{ return legacy_c3_mac_tx_queue_backoff_duration(slot,descriptor,bytes,rate,aifsn,backoff,0); }
/* AIFSN 2 and a fixed three-slot backoff: bring-up behaviour, for probes. */
static inline int legacy_c3_mac_tx_queue(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate)
{ return legacy_c3_mac_tx_queue_backoff(slot,descriptor,bytes,rate,2u,3u); }
static inline unsigned legacy_c3_mac_tx_complete_latched(uint32_t *queue0_pmd)
{
    uint32_t kind2=LEGACY_READ(0x60033cb0u);
    unsigned completed=kind2&15u;
    /* Read status only after kind2 is observed and before its W1C. Reading
     * it before the ready flag can report the preceding frame's ACK when
     * this frame completes between the two reads. */
    if((completed&1u)&&queue0_pmd){LEGACY_MAC_FENCE();*queue0_pmd=LEGACY_READ(0x60034320u);}
    if(completed)LEGACY_WRITE(0x60033cacu,completed);
    return completed;
}
static inline unsigned legacy_c3_mac_tx_complete(void)
{ return legacy_c3_mac_tx_complete_latched(NULL); }
static inline void legacy_c3_mac_tx_stop(void)
{
    for(unsigned slot=0;slot<4;++slot)fun_c3_radio_update(0x60033d08u-8u*slot,0xc0000000u,0);
    legacy_c3_mac_rx_stop();
}
/* Source port of the inspected ROM gain entry packer. Neutral DC/IQ, zero
 * channel-edge backoff, and an explicit attenuated PA control are a bring-up
 * baseline only, not measured or regulatory-qualified power. Assumes 40 MHz XTAL.
 * The library initializes the TX table at BBGEN bits18..25, distinct from RX. */
static inline int legacy_c3_tx_uncalibrated_gain(unsigned pa)
{
    if(pa>127u)return -2;
    unsigned base=(LEGACY_READ(0x60006000u)>>18)&255u;
    /* C3 RX occupies 0..159; reject an unknown TX partition (match ble_c3/tx_gain.h). */
    if(base<160u || base>224u)return -2;
    for(unsigned i=0;i<14;++i){
        LEGACY_WRITE(0x600060ccu,0x02000000u|((pa&127u)<<10));
        LEGACY_WRITE(0x600060c8u,0x100f0u+(((base+i)&255u)<<8));
        LEGACY_WRITE(0x600060ccu,0x00100804u);
        LEGACY_WRITE(0x600060c8u,0x1000fu+(((base+i)&255u)<<8));
    }
    /* Individually decoded rom_phy_set_bbfreq_init and TX background init. */
    fun_c3_radio_update(0x6001ccb8u,0xe0000000u,0x20000000u);
    fun_c3_radio_update(0x6001c85cu,15u,0);
    fun_c3_radio_update(0x6000e060u,2u,2u);
    fun_c3_radio_update(0x6000608cu,0x06000000u,0x06000000u);
    /* Independently decoded rom_bb_wdg_cfg default, not a disabled guard. */
    fun_c3_radio_update(0x6001d03cu,0x4000ffffu,0x400000aau);
    fun_c3_radio_update(0x6001d040u,0x80000000u,0x80000000u);
    fun_c3_radio_update(0x6001d000u,0x001ff800u,0xa000u);
    fun_c3_radio_update(0x600060f8u,0xff00u,0x9600u);
    LEGACY_WRITE(0x6001d06cu,0x0782a094u);
    fun_c3_radio_update(0x6001c400u,0x70000u,0);
    LEGACY_WRITE(0x60006024u,0xf0f0f0f0u);
    LEGACY_WRITE(0x60006028u,0xf0f0f0f0u);
    LEGACY_WRITE(0x6000602cu,0xf0f0f0f0u);
    LEGACY_WRITE(0x60006030u,0xf0f0f0f0u);
    return 0;
}
#endif
#endif

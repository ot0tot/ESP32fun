/*
Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
*/
/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of ESP32-S3 hal_mac.o/hal_mac_tx.o register fields
 * and individually inspected immutable ROM gain/clock/PA-on primitives.
 * Original ELF objects contain no source opening notices. Adaptations:
 * bounded polling, caller-owned descriptors, four explicit polling slots,
 * source gain packing and deliberately UNCALIBRATED gain/DC/IQ controls.
 * No radio archive, replayed instructions or ROM radio controller is used.
 * Full license: ../../../licenses/Apache-2.0.txt.
 *
 * ESP-IDF reference c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74:
 * components/esp_wifi/lib/esp32s3/libpp.a SHA256
 * 426e883afc557ace208b9543f59b6a6b7d1a57033c1779273fc207f9bc92851d
 * hal_mac.o: 1c574bef587883aee00a6bf4a469e3cba4d43dd57dab50b96fae21308635d863
 * hal_mac_tx.o: 54d5fe7525608e0e798eb1c110ae5b36b53e65afe3a8867b7ec21808ef75270f
 * components/esp_phy/lib/esp32s3/libphy.a SHA256
 * 95560823fa3e3cc08858327fabf7146a10914485ff2e5ff2046de852241f9581
 * esp32s3_rev0_rom.elf (esp-rom-elfs/20240305) SHA256
 * c0ce0f338d1de1bdc6efbef1591779a2a42c1ab7d759d3c6ae8ae63a7dd34cfd
 * ROM reference addresses: gain pack40036d94, BBfreq40036b98,
 * TX clock40038298, PA-on40038974, watchdog40038d4c. These are analysis
 * inputs only; the source below never calls those addresses.
 * Input license SHA256: 3ddf9be5c28fe27dad143a5dc76eea25222ad1dd68934a047064e56ed2fa40c5.
 */
#ifndef FUN_S3_MAC_TX_H
#define FUN_S3_MAC_TX_H
#ifndef FUN_S3_TX_DIGITAL_GAIN_1M
#define FUN_S3_TX_DIGITAL_GAIN_1M 0xf0u
#endif
#if FUN_S3_TX_DIGITAL_GAIN_1M < 0xf0u || FUN_S3_TX_DIGITAL_GAIN_1M > 0xfcu
#error "S3 1Mbps diagnostic gain must stay within observed bounded codes0xf0..0xfc"
#endif
#include <stdint.h>
/* Source equivalent of the four 9-bit DC / 11-bit IQ / 9-bit baseband /
 * 7-bit PA packer (matches classic esp32/tx_cold.h and C3 legacy/mac_tx.h).
 * All outputs are unchanged on invalid input. */
static inline int fun_s3_tx_gain_words(unsigned pa,unsigned baseband,unsigned iq,
    const uint16_t dc[4],uint32_t *low,uint32_t *high)
{
    if(!dc||!low||!high||low==high||pa>127u||baseband>511u||iq>2047u)return -2;
    for(unsigned i=0;i<4;++i)if(dc[i]>511u)return -2;
    uint32_t l=((uint32_t)dc[0]<<12)|((uint32_t)dc[1]<<3)|
               ((uint32_t)dc[2]>>6)|((uint32_t)iq<<21);
    uint32_t h=((uint32_t)dc[3]<<17)|((uint32_t)dc[2]<<26)|(pa<<10)|
               ((baseband>>6)&7u)|((baseband&63u)<<3);
    *low=l;*high=h;return 0;
}
#ifdef ESP32FUN_ESP32S3
#include "mac_rx.h"
#define FUN_S3_TX_SLOTS 4u
#define FUN_S3_TX_GAIN_BASE 160u
/* MPDU excludes hardware FCS. Reserve four additional bytes in DMA storage;
 * the hardware adds the FCS and the PHY air length includes it. */
static inline int fun_s3_tx_descriptor(fun_s3_rx_descriptor *d,uint32_t buffer,
                                      unsigned capacity,unsigned bytes)
{
    if(bytes<24u||bytes>1596u||capacity<bytes+4u)return -2;
    int result=fun_s3_rx_descriptor_init(d,buffer,capacity,0);
    if(result)return result;
    d->flags=capacity|((bytes+4u)<<12)|0xc0000000u;FXMAC_FENCE();return 0;
}
/* Prerequisites: source analog/PLL/channel setup, CPU80/APB80, no live DMA.
 * This resets MAC state and must precede starting the receive descriptor
 * queue. A TX completion is engine progress, never evidence of a MAC ACK. */
static inline int fun_s3_mac_tx_init(unsigned budget)
{
    if(!budget)return -2;
    if(FX_READ(FX_RESET_REG)&4u)return -3;
    fun_s3_mac_rx_stop();
    fun_xtensa_update(FX_RESET_REG,4u,4u);FX_DELAY_US(2);
    fun_xtensa_update(FX_RESET_REG,4u,0);FX_DELAY_US(2);
    fun_xtensa_update(FX_CLOCK_REG,64u,64u);
    fun_xtensa_update(0x60033ca0u,0x00ff1000u,0);
    fun_xtensa_update(0x60033d14u,2u,2u);
    while(budget && !(FX_READ(0x60033d14u)&1u))--budget;
    if(!budget)return -1;
    FX_WRITE(0x60033c34u,0);FX_WRITE(0x60033c38u,0);FX_WRITE(0x60033c24u,0);
    FX_WRITE(0x60033c40u,0xffffffffu);
    fun_xtensa_update(0x60033c6cu,0x8080a300u,0x8080a300u);
    for(unsigned i=0;i<4;++i){
        fun_xtensa_update(0x600330d8u+4u*i,0x925u,0x45u);
        fun_xtensa_update(0x60033100u+4u*i,0xffff0000u,0);
    }
    fun_xtensa_update(0x60033c74u,8u,8u);
    fun_xtensa_update(0x60033100u,0x05000000u,0x05000000u);
    fun_xtensa_update(0x60033104u,0x05000000u,0x05000000u);
    fun_xtensa_update(0x60033114u,0xf0u,0);
    fun_xtensa_update(0x60033118u,0x8ff00000u,0x81b00000u);
    fun_xtensa_update(0x60033c78u,3u,3u);
    fun_xtensa_update(0x60033c10u,0xc0000fffu,0xc00000f0u);
    fun_xtensa_update(0x60033c14u,0xfffu,0xf0u);
    fun_xtensa_update(0x60033c18u,0xfffu,0xf0u);
    fun_xtensa_update(0x60033c94u,0xf0u,0x40u);
    fun_xtensa_update(0x60033c54u,0xffff0000u,0xffff0000u);
    fun_xtensa_update(0x60033c88u,0x0f000000u,0);
    fun_xtensa_update(0x600332b8u,2u,2u);
    /* S3's SRAM segment values differ from C3 despite shared MAC addresses. */
    fun_xtensa_update(0x60033c5cu,0xfffffu,0xf8000u);
    fun_xtensa_update(0x60033c60u,0xfffffu,0x84000u);
    fun_xtensa_update(0x60033c64u,0xfff00000u,0x3fc00000u);
    fun_xtensa_update(0x60033c00u,0xf0u,0);
    fun_xtensa_update(0x60033c6cu,0x10000000u,0x10000000u);
    fun_xtensa_update(0x6003309cu,0x0010ffffu,0x00100201u);
    FX_WRITE(0x60033418u,0);FX_WRITE(0x6003340cu,0x19191919u);
    FX_WRITE(0x60033410u,0x00090a0bu);FX_WRITE(0x60033414u,0x00050100u);
    FX_WRITE(0x60033404u,0x00090a0bu);FX_WRITE(0x60033408u,0x00050100u);
    fun_xtensa_update(0x600332a8u,0x3fu,0x20u); /* fixed antenna0 */
    FX_WRITE(0x60033ca4u,0x00ff07ffu); /* independent W1C bits */
    return 0;
}
/* Legacy 11b rate code0..3, polling slots0..3. plcp-4 = AIFSN<<24 |
 * backoff<<12 | queue lifetime, the same layout as C3 (S3 hal_mac.o
 * hal_mac_tx_config_edca; ../docs/radio-sources.json). PLCP0 policy 1 waits for a
 * unicast ACK on C3; on S3 that is decoded, not yet hardware-qualified. */
/* Fixed1Mbps long-preamble unicast: SIFS10 + ACK(192+14*8)us.
 * The source endpoint sends only this PHY rate; generic raw queues below
 * accept an explicit Duration instead. Preserve caller reservation values. */
static inline unsigned fun_s3_tx_duration(const uint8_t *frame,unsigned bytes)
{
    if(!frame||bytes<24u)return 0;
    unsigned duration=(unsigned)frame[2]|((unsigned)frame[3]<<8);
#ifndef FUN_S3_RADIO_RATE
#define FUN_S3_RADIO_RATE 0u
#endif
    /* OFDM ACK: 16 us SIFS plus signal extension, then the ACK at the response rate. */
    static const uint8_t ofdm_ack_us[8]={44,44,48,60,44,44,48,60};
    if(!duration && !(frame[4]&1u) && (frame[0]&12u)!=4u)
        duration=FUN_S3_RADIO_RATE>=8u?ofdm_ack_us[FUN_S3_RADIO_RATE-8u]:314u;
    return duration;
}
/* Request RTS only for long unicast frames (Address 1 bit 0 clear). */
static inline unsigned fun_s3_tx_plcp_policy(const uint8_t *frame,unsigned bytes)
{
    return (frame && bytes>=500u && !(frame[4]&1u))?9u:1u;
}
static inline int fun_s3_mac_tx_queue_backoff_duration_rts(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate,unsigned aifsn,unsigned backoff,unsigned duration,unsigned allow_rts)
{
    if(slot>=FUN_S3_TX_SLOTS||!fun_s3_rx_dma_address(descriptor,12)||
       bytes<24u||bytes>1596u||rate>15u||(rate>3u&&rate<8u)||!aifsn||aifsn>15u||backoff>1023u||duration>65535u)return -2;
    uintptr_t plcp=0x60033d08u-8u*slot;
    if(FX_READ(plcp)&0xc0000000u)return -3;
    FX_WRITE(0x60033cacu,1u<<slot);
    /* Native lmacSetTxFrame derives low12 from remaining frame lifetime,
     * shifted right10; it is not the ACK response timer. The same-board
     * 11b SDK control uses0x3ff. Ten units caused kind1 queue expiry while
     * carrier sense/backoff deferred transmission (docs/radio-sources.json). */
    FX_WRITE(plcp-4u,(aifsn<<24)|(backoff<<12)|0x3ffu);
    /* Request RTS only when caller confirms unicast RA and bytes>=500. */
    FX_WRITE(plcp,(descriptor&0xfffffu)|0x00600000u|((uint32_t)((allow_rts&&bytes>=500u)?9u:1u)<<24));
    FX_WRITE(0x600342f8u-76u*slot,(bytes+4u)|(rate<<12));
    FX_WRITE(0x600342fcu-76u*slot,0);
    /* Rate codes 0-3 long CCK, 8-15 legacy OFDM; the
     * response-rate choice follows the C5 mac_tx.h table. */
    static const uint8_t ofdm_response[8]={9,9,10,11,9,9,10,11};
    unsigned response=rate<8u?rate:ofdm_response[rate-8u];
    FX_WRITE(0x60034314u-76u*slot,0x00400020u|(response<<6));
    /* The PHY payload vector is separate from the MAC PLCP header. Leaving
     * it zero can emit a valid preamble/header without the PSDU waveform. */
    FX_WRITE(0x60034310u-76u*slot,0x00400000u|(bytes+4u)|(rate<<28));
    FX_WRITE(0x60034318u-76u*slot,duration|(duration<<16));
    FX_WRITE(0x60034300u-76u*slot,0); /* HTSIG unused by legacy */
    FXMAC_FENCE();fun_xtensa_update(plcp,0xc0000000u,0xc0000000u);return 0;
}
/* Raw callers without frame RA default to policy 1 (no RTS) so broadcast/multicast
 * frames are never stalled waiting for CTS. */
static inline int fun_s3_mac_tx_queue_backoff_duration(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate,unsigned aifsn,unsigned backoff,unsigned duration)
{ return fun_s3_mac_tx_queue_backoff_duration_rts(slot,descriptor,bytes,rate,aifsn,backoff,duration,0u); }
/* Native mac_tx_set_duration duplicates the header Duration into both halves
 * of the queue duration register. Legacy raw callers retain duration0. */
static inline int fun_s3_mac_tx_queue_backoff(unsigned slot,uint32_t descriptor,
    unsigned bytes,unsigned rate,unsigned aifsn,unsigned backoff)
{ return fun_s3_mac_tx_queue_backoff_duration(slot,descriptor,bytes,rate,aifsn,backoff,0); }
/* AIFSN 2 and a fixed three-slot backoff: bring-up behaviour, for probes. */
static inline int fun_s3_mac_tx_queue(unsigned slot,uint32_t descriptor,
                                     unsigned bytes,unsigned rate)
{ return fun_s3_mac_tx_queue_backoff(slot,descriptor,bytes,rate,2u,3u); }
static inline unsigned fun_s3_mac_tx_complete_latched(uint32_t *queue0_pmd)
{
    unsigned completed=FX_READ(0x60033cb0u)&15u;
    /* Completion first, its PMD next, W1C last: do not latch stale status
     * when hardware finishes between a speculative PMD read and kind2. */
    if((completed&1u)&&queue0_pmd){FXMAC_FENCE();*queue0_pmd=FX_READ(0x60034320u);}
    if(completed)FX_WRITE(0x60033cacu,completed);
    return completed;
}
static inline unsigned fun_s3_mac_tx_complete(void)
{ return fun_s3_mac_tx_complete_latched(NULL); }
/* Stop issuing frames; this alone does not certify DMA is quiescent and
 * does not return ownership of a borrowed/in-flight descriptor to callers. */
static inline void fun_s3_mac_tx_stop(void)
{
    for(unsigned slot=0;slot<FUN_S3_TX_SLOTS;++slot)
        fun_xtensa_update(0x60033d08u-8u*slot,0xc0000000u,0);
}
/* Source, uncalibrated Wi-Fi diagnostic TX baseline. Neutral DC/IQ with zero
 * channel-edge backoff; assumes 40 MHz XTAL. Not regulatory-qualified power.
 * Native wr_rx_gain_mem starts Wi-Fi RX at0 (83 entries) and BT RX at83 (77 entries).
 * The SDK baseline read BBGEN TX base160; its 14 Wi-Fi TX entries occupy160..173.
 * The native TX packer adds16 for Bluetooth, but BT operation and physical
 * gain-memory depth are not qualified here. No closed-loop DC/IQ/power
 * calibration is implied by this partition or the arithmetic DC/IQ defaults. */
static inline int fun_s3_tx_uncalibrated_gain(unsigned pa)
{
    uint32_t low,high;const uint16_t dc[4]={256,256,256,256};
    if(fun_s3_tx_gain_words(pa,0,0,dc,&low,&high))return -2;
    fun_xtensa_update(0x60006000u,0x03fc0000u,FUN_S3_TX_GAIN_BASE<<18);
    for(unsigned i=0;i<14;++i){
        FX_WRITE(0x600060ccu,high);
        FX_WRITE(0x600060c8u,0x100f0u+((FUN_S3_TX_GAIN_BASE+i)<<8));
        FX_WRITE(0x600060ccu,low);
        FX_WRITE(0x600060c8u,0x1000fu+((FUN_S3_TX_GAIN_BASE+i)<<8));
    }
    fun_xtensa_update(0x6001ccb8u,0xe0000000u,0x20000000u);
    fun_xtensa_update(0x6001c85cu,15u,0);
    fun_xtensa_update(0x6000e060u,2u,2u);
    fun_xtensa_update(0x60006110u,0x00030000u,0x00030000u); /* S3 TX clocks */
    fun_xtensa_update(0x6001d03cu,0x4000ffffu,0x400000aau);
    fun_xtensa_update(0x6001d040u,0x80000000u,0x80000000u);
    fun_xtensa_update(0x6001d000u,0x001ff800u,0xa000u);
    fun_xtensa_update(0x600060f8u,0xff00u,0x9c00u); /* S3 PA timing */
    FX_WRITE(0x6001d06cu,0x06e2b49eu); /* S3 PA background timing */
    fun_xtensa_update(0x6001c400u,0x70000u,0);
    for(unsigned i=0;i<4;++i)FX_WRITE(0x60006024u+4u*i,
        i?0xf0f0f0f0u:(0xf0f0f000u|FUN_S3_TX_DIGITAL_GAIN_1M));
    return 0;
}
#endif
#endif

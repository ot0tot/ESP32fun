/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of C3 gen_rx_gain_table, gain-memory packing and
 * bounded register setup from set_rx_gain_table/rx_11b_opt and individually
 * inspected ROM AGC/BB helpers. Input hashes: docs/radio-sources.json.
 * Original ELF objects have no source opening notice. Changes: explicit
 * capacities, no shared PHY context, deliberately UNCALIBRATED unity-IQ and
 * midscale-DC defaults for an receive-only configuration. This is not calibrated
 * sensitivity, TX initialization or a complete wireless backend.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_C3_RX_GAIN_H
#define FUN_C3_RX_GAIN_H
#include <stdint.h>
/* Emit only usable gain indices: 0..79 for each C3 table. The native
 * generator produces extra scratch/sentinel entries which are not used. */
static inline int legacy_c3_rx_gain_generate(unsigned bluetooth, uint16_t *out,
                                         unsigned capacity, unsigned *entries)
{
    if(bluetooth>1 || !out || !entries || capacity<100u)return -2;
    static const uint8_t codes[2][9]={
        {0xa0,0x84,0x86,0xe2,0xee,0xf0,0xf4,0xf8,0xfe},
        {0xa0,0x84,0x86,0xe2,0xee,0xf0,0xf4,0xf8,0xfe}};
    static const uint8_t spans[2][9]={{10,10,9,9,6,4,14,5,0},{10,8,8,10,7,9,9,9,0}};
    static const uint8_t offsets[2][9]={{0,4,6,6,6,6,6,12,12},{0,3,2,0,0,0,4,4,8}};
    static const uint16_t attenuator[5]={0,1,5,13,29};
    unsigned stage=0,gain=offsets[bluetooth][0],count=80u;
    for(unsigned index=0;index<count;++index){
        if(gain==spans[bluetooth][stage]+offsets[bluetooth][stage] && stage<8u){
            do{++stage;}while(!spans[bluetooth][stage] && stage<8u);
            gain=offsets[bluetooth][stage];
        }
        unsigned coarse=gain/6u;
        if(coarse>=5u)return -3;
        out[index]=(uint16_t)((unsigned)codes[bluetooth][stage]*256u+
                              attenuator[coarse]*8u+gain%6u);
        ++gain;
    }
    *entries=count;return 0;
}
/* Baseband frequency reciprocal (80 << 23) / freq_mhz with 0x17000000 prefix.
 * Channel 6 (2437 MHz) produces 0x170433afu. */
static inline uint32_t legacy_c3_bb_reciprocal(unsigned channel)
{
    unsigned mhz = (channel == 14u) ? 2484u : (2407u + 5u * channel);
    return 0x17000000u | ((uint32_t)(((80ull << 23) + (mhz / 2u)) / mhz) & 0x00ffffffu);
}
#ifdef ESP32FUN_ESP32C3
#include "power.h"
static inline void legacy_c3_rx_gain_write(unsigned index,uint32_t low,uint32_t high)
{
    LEGACY_WRITE(0x600060ccu,high);
    LEGACY_WRITE(0x600060c8u,0x100f0u+((index&255u)<<8));
    LEGACY_WRITE(0x600060ccu,low);
    LEGACY_WRITE(0x600060c8u,0x1000fu+((index&255u)<<8));
}
/* No closed-loop DC/IQ calibration has run. Only use as an explicit
 * diagnostic control; successful packet reception does not qualify RF gain. */
static inline int legacy_c3_rx_uncalibrated_start_channel(unsigned channel,unsigned *written)
{
    if(!written || channel<1u || channel>14u)return -2;
    uint16_t table[100];unsigned entries;
    int result=legacy_c3_rx_gain_generate(0,table,100,&entries);
    if(result || entries<80u)return result?result:-3;
    /* Baseband MAC interface clock and reset pulse; no DMA or TX enabled. */
    fun_c3_radio_update(0x6002600cu,1u<<28,1u<<28);
    fun_c3_radio_update(0x6002600cu,2u,0);
    fun_c3_radio_update(0x6002600cu,2u,2u);
    fun_c3_radio_update(0x6001c030u,1u<<8,1u<<8); /* freeze AGC during RAM writes */
    for(unsigned i=0;i<80;++i){
        uint32_t low=(uint32_t)table[i]*0x20000u+0x10000u+0x80u;
        legacy_c3_rx_gain_write(i,low,0x40200000u); /* DCI/DCQ=256, IQ=unity */
    }
    /* AGC bounds/init (rom_agc_reg_init(79,79)), source register operations. */
    fun_c3_radio_update(0x6001c13cu,0x01fc0000u,0x01300000u);
    fun_c3_radio_update(0x6001c094u,0x1fcu,0x130u);
    LEGACY_WRITE(0x6001c0a4u,(79u<<15)|0x2346u);
    LEGACY_WRITE(0x6001c02cu,(LEGACY_READ(0x6001c02cu)&0x007f80ffu)|0x32800000u|(79u<<8));
    fun_c3_radio_update(0x6001c02cu,1u<<23,0);
    fun_c3_radio_update(0x6001c05cu,0x7ffffu,3000u);
    LEGACY_WRITE(0x6001cc48u,legacy_c3_bb_reciprocal(channel)); /* channel-specific BB reciprocal */
    /* Wi-Fi gain limits and correction enables from set_rx_gain_table. */
    fun_c3_radio_update(0x6001c02cu,0x7f00u,79u<<8);
    fun_c3_radio_update(0x6001c13cu,0x01fc0000u,76u<<18);
    fun_c3_radio_update(0x6001c0d0u,0x01fe0000u,0x00a00000u);
    fun_c3_radio_update(0x60011848u,0x00ff0000u,0x00500000u);
    fun_c3_radio_update(0x6001c0a4u,0x003f8000u,79u<<15);
    fun_c3_radio_update(0x6000607cu,0x18001800u,0x18001800u);
    /* Native rx_11b_opt(1) register fields, no AGC callbacks/context. */
    fun_c3_radio_update(0x6001c044u,0x003f0000u,0x003f0000u);
    fun_c3_radio_update(0x6001c044u,0x3f00u,0x2100u);
    fun_c3_radio_update(0x6001c124u,0xfc00u,0x8400u);
    fun_c3_radio_update(0x6001c124u,15u,3u);
    fun_c3_radio_update(0x6001c804u,0xf000u,0x9000u);
    fun_c3_radio_update(0x6001c104u,0x1ffu,0x1e2u);
    fun_c3_radio_update(0x60026010u,0x20000u,0x20000u);
    fun_c3_radio_update(0x60026010u,0x000f000bu,0x000f000bu); /* C3 btbb_wifi_bb_cfg2 */
    /* Native enable_agc field ordering. */
    fun_c3_radio_update(0x6001c030u,1u<<8,0);
    fun_c3_radio_update(0x6001c02cu,0xff800000u,0x3e800000u);
    fun_c3_radio_update(0x6001c02cu,0xff800000u,0x3e000000u);
    *written=80;
    return (LEGACY_READ(0x6001c02cu)&0xff807f00u)==0x3e004f00u ? 0 : -4;
}
static inline int legacy_c3_rx_uncalibrated_start(unsigned *written)
{
    return legacy_c3_rx_uncalibrated_start_channel(6u,written);
}
#endif
#endif

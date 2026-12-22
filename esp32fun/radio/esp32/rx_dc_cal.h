/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Fine-BB feedback reconstructed from ram_pbus_rx_dco_cal; quiet observation
 * selection follows rxdc_est_min. Exact licensed inputs: docs/radio-sources.json.
 * Changes: caller-owned results, finite waits/iterations, wide arithmetic,
 * explicit quality rejection and install only after every entry converges.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * RF DC remains neutral and IQ0; no saved calibration or ROM controller. */
#ifndef ESP32_RADIO_RX_DC_CAL_H
#define ESP32_RADIO_RX_DC_CAL_H
#include "rx_controls.h"
#include "pbus_cold.h"
#include "gain_cold.h"
#define ESP32_RADIO_DC_MAX_ENTRIES 110u
typedef struct {
    uint16_t codes[ESP32_RADIO_DC_MAX_ENTRIES][2];
    unsigned entries,adjustments,max_before,max_after,failed_gain,complete;
    unsigned last_coarse,last_codes[2],last_error;
    int32_t last_mean[3];
    unsigned window[3]; /* accepted, attempted, minimum raw AC power */
    unsigned observations;
} esp32_radio_rx_dc_result;

/* Native fine stage retains a half-DAC-code accumulator. Saturate before
 * narrowing instead of reproducing the native int16 wrap on extreme input. */
static inline int esp32_radio_rx_dc_adjust(unsigned doubled,int32_t mean,unsigned coarse)
{
    if(doubled>1022u||coarse>6u)return -1;
    unsigned shift=coarse>2u?coarse+4u:6u;
    int64_t product=(int64_t)mean*280,scale=(int64_t)1<<shift;
    int64_t step=product<0?-((-product+scale-1)/scale):product/scale;
    int64_t next=(int64_t)doubled-step;
    return next<0?0:next>1022?1022:(int)next;
}
/* Average32 qualified observations, spread across time. This lowers
 * variation between individual windows instead of relaxing the residual test.
 * 65536 is a conservative diagnostic quality limit in raw estimator units,
 * not a native RF sensitivity threshold. Reject an insufficient quiet window.
 * Each observation integrates8192 samples. Both a five-second native MAC
 * timer budget and16384-observation work bound cover the whole collection. */
static inline int esp32_radio_rx_dc_quiet(unsigned polls,int32_t mean[3],unsigned window[3],
    unsigned *observations,uint32_t started)
{
    int64_t sum[3]={0};unsigned accepted=0;
    window[0]=window[1]=0;window[2]=0xffffffffu;
    for(unsigned i=0;i<640u;++i){
        if(*observations>=16384u||(uint32_t)(ESP32_RADIO_READ(0x3ff73c00u)-started)>=5000000u)return -7;
        ++*observations;
        int32_t sample[3];int result=esp32_radio_rx_dc_mean(8191,polls,sample);if(result)return result;
        ++window[1];if((unsigned)sample[2]<window[2])window[2]=(unsigned)sample[2];
        if(sample[2]<=65536){
            for(unsigned n=0;n<3u;++n)sum[n]+=sample[n];
            ++window[0];
            if(++accepted==32u)break;
        }
        ESP32_RADIO_DELAY(100);
    }
    if(accepted!=32u)return -5;
    for(unsigned n=0;n<3u;++n)mean[n]=(int32_t)(sum[n]/32);
    return 0;
}
static inline int esp32_radio_rx_dc_inputs(const uint32_t *gains,unsigned words,unsigned entries)
{
    if(!gains||!entries||entries>ESP32_RADIO_DC_MAX_ENTRIES||words<(entries+1u)/2u)return -2;
    for(unsigned i=0;i<entries;++i)if(((gains[i/2u]>>(16u*(i&1u)))&65535u)>32767u)return -2;
    return 0;
}
/* Caller owns forced PBUS/RX clocks, disabled AGC and stopped MAC DMA/TX.
 * Results and gain codes must be disjoint. Collect only: no gain RAM writes.
 * Disable FE450dc bit27 as native set_rx_gain_testchip_70 does before DC
 * calibration. A failure leaves complete0 and requires outer PHY restoration. */
static inline int esp32_radio_rx_dc_collect(esp32_radio_pbus_state *pbus,
    const uint32_t *gains,unsigned words,unsigned entries,unsigned polls,esp32_radio_rx_dc_result *stats)
{
    if(stats)stats->complete=0; /* never leave a stale publishable result after failure */
    if(!pbus||!pbus->active||!polls||!stats||esp32_radio_rx_dc_inputs(gains,words,entries))return -2;
    if(!(ESP32_RADIO_READ(0x3ff46094u)&1u)||
       (ESP32_RADIO_READ(0x3ff460a0u)&0xc000u)!=0xc000u||
       (ESP32_RADIO_READ(0x3ff73084u)&0x80000000u)||
       !(ESP32_RADIO_READ(0x3ff5c030u)&0x100u)||
       (ESP32_RADIO_READ(0x3ff450dcu)&0x08000000u))return -3;
    *stats=(esp32_radio_rx_dc_result){0};
    uint32_t started=ESP32_RADIO_READ(0x3ff73c00u);
    /* Seed from a freshly verified entry at the same coarse BB gain. These
     * are only starting DAC values, never accepted corrections: every gain
     * still requires its own quiet observations and independent verification.
     * Keep all seeds local to this collection; do not reuse retained RF state. */
    uint16_t seeds[7][2]={{0}};
    for(unsigned index=0;index<entries;++index){
        stats->failed_gain=index;
        unsigned gain=(gains[index/2u]>>(16u*(index&1u)))&65535u;
        int result=esp32_radio_pbus_set_rxgain(pbus,gain,polls);uint16_t bb=0;
        if(!result)result=esp32_radio_pbus_read(1,2,&bb);
        if(result)return result;
        unsigned coarse=0;for(unsigned bits=bb&63u;bits;bits>>=1)coarse+=bits&1u;
        stats->last_coarse=coarse;
        unsigned doubled[2]={512,512},best[2]={256,256},best_error=0xffffffffu;
        if(seeds[coarse][0]&&seeds[coarse][1]){
            doubled[0]=2u*seeds[coarse][0];doubled[1]=2u*seeds[coarse][1];
        }
        unsigned threshold=coarse<4u?2u:5u,verified_entry=0;
        for(unsigned step=0;step<12u;++step){
            unsigned codes[2]={(doubled[0]+1u)/2u,(doubled[1]+1u)/2u};
            result=esp32_radio_pbus_force(pbus,2,2,codes[0],polls);
            if(!result)result=esp32_radio_pbus_force(pbus,3,2,codes[1],polls);
            if(result)return result;
            ESP32_RADIO_DELAY(10);int32_t mean[3];result=esp32_radio_rx_dc_quiet(polls,mean,stats->window,&stats->observations,started);
            if(result)return result;
            for(unsigned n=0;n<3u;++n)stats->last_mean[n]=mean[n];
            uint16_t actual_i=0,actual_q=0;
            if(esp32_radio_pbus_read(2,2,&actual_i)||esp32_radio_pbus_read(3,2,&actual_q)||
               actual_i!=codes[0]||actual_q!=codes[1])return -4;
            unsigned absolute[2]={(unsigned)(mean[0]<0?-(int64_t)mean[0]:mean[0]),
                                  (unsigned)(mean[1]<0?-(int64_t)mean[1]:mean[1])};
            unsigned error=absolute[0]>absolute[1]?absolute[0]:absolute[1];
            if(!step&&error>stats->max_before)stats->max_before=error;
            if(error<best_error){best_error=error;best[0]=codes[0];best[1]=codes[1];}
            if(error<=threshold){
                /* Verify without touching the already-settled DAC again.
                 * If fresh data disagrees, use it for the next bounded
                 * feedback iteration rather than accepting a lucky sample. */
                result=esp32_radio_rx_dc_quiet(polls,mean,stats->window,&stats->observations,started);if(result)return result;
                for(unsigned n=0;n<3u;++n)stats->last_mean[n]=mean[n];
                for(unsigned axis=0;axis<2u;++axis)
                    absolute[axis]=(unsigned)(mean[axis]<0?-(int64_t)mean[axis]:mean[axis]);
                unsigned fresh=absolute[0]>absolute[1]?absolute[0]:absolute[1];
                if(fresh<=threshold){
                    best[0]=codes[0];best[1]=codes[1];best_error=fresh;verified_entry=1;
                    if(fresh>stats->max_after)stats->max_after=fresh;
                    break;
                }
            }
            for(unsigned axis=0;axis<2u;++axis)if(absolute[axis]>threshold){
                int next=esp32_radio_rx_dc_adjust(doubled[axis],mean[axis],coarse);
                if(next<0)return -2;
                doubled[axis]=(unsigned)next;++stats->adjustments;
            }
        }
        stats->last_error=best_error;stats->last_codes[0]=best[0];stats->last_codes[1]=best[1];
        if(!verified_entry||!best[0]||!best[1]||best[0]>=511u||best[1]>=511u)return -6;
        stats->codes[index][0]=(uint16_t)best[0];stats->codes[index][1]=(uint16_t)best[1];++stats->entries;
        seeds[coarse][0]=(uint16_t)best[0];seeds[coarse][1]=(uint16_t)best[1];
    }
    stats->complete=1;stats->failed_gain=0xffffffffu;return 0;
}
/* Validate the whole result before publishing any correction. RX entries
 * stop at109, before the separately owned TX table at110. */
static inline int esp32_radio_rx_dc_install(const uint32_t *gains,unsigned words,unsigned entries,
    const esp32_radio_rx_dc_result *stats)
{
    if(!stats||!stats->complete||stats->entries!=entries||esp32_radio_rx_dc_inputs(gains,words,entries))return -2;
    for(unsigned i=0;i<entries;++i)for(unsigned axis=0;axis<2u;++axis)
        if(!stats->codes[i][axis]||stats->codes[i][axis]>=511u)return -2;
    for(unsigned i=0;i<entries;++i){
        unsigned gain=(gains[i/2u]>>(16u*(i&1u)))&65535u;uint32_t high,low;
        if(esp32_radio_rx_gain_pack(gain,256,256,stats->codes[i][0],stats->codes[i][1],0,&high,&low))return -2;
        if(esp32_radio_gain_write(i,high,low))return -2;
    }
    return 0;
}
#endif

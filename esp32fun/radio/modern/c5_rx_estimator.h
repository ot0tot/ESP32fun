/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Bounded source adaptation of phy_iq_est_enable_new/disable and the raw
 * mean/power portion of phy_dc_iq_est_new. Inputs: docs/radio-sources.json.
 * No native callback, temperature loop, dB conversion or calibration replay.
 * Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef FUN_C5_RX_ESTIMATOR_H
#define FUN_C5_RX_ESTIMATOR_H
#include <stdint.h>
#ifndef FUN_C5_EST_READ
#define FUN_C5_EST_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif
#ifndef FUN_C5_EST_WRITE
#define FUN_C5_EST_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(v))
#endif
typedef struct {int32_t i,q;uint32_t raw_i,raw_q,raw_power,status;uint64_t ac;} fun_c5_rx_estimation;
/* Caller owns quiet RX, stopped MAC DMA, the analog frontend and both control
 * registers in an enclosing rollback owner. Keep that owner on restore error.
 * Never
 * borrow a live estimator. Always restore controls, including timeout paths.
 * Results are raw ADC-estimator units, not RSSI, dBm or calibrated samples. */
static inline int fun_c5_rx_estimate(unsigned samples,unsigned budget,
    void (*delay_us)(unsigned),fun_c5_rx_estimation *out)
{
    if(!samples||samples>32768u||!budget||!delay_us||!out)return -2;
    uint32_t old_select=FUN_C5_EST_READ(0x600a044cu),old_control=FUN_C5_EST_READ(0x600a0450u);
    if(old_control&3u)return -3;
    FUN_C5_EST_WRITE(0x600a044cu,(old_select&~0x0c000000u)|0x04000000u);
    uint32_t control=(old_control&~0x0019fffcu)|0x00100000u|((samples-1u)<<2);
    FUN_C5_EST_WRITE(0x600a0450u,control|1u);delay_us(1);
    FUN_C5_EST_WRITE(0x600a0450u,control|3u);
    uint32_t status=0;int result=-1;
    while(budget--){
        status=FUN_C5_EST_READ(0x600a047cu);
        if(status&0x10000u){result=0;break;}
        delay_us(1);
    }
    if(!result){
        fun_c5_rx_estimation value={0};value.status=status;
        value.raw_i=FUN_C5_EST_READ(0x600a0464u);value.raw_q=FUN_C5_EST_READ(0x600a0468u);
        value.raw_power=FUN_C5_EST_READ(0x600a046cu);
        int64_t i=(int32_t)value.raw_i,q=(int32_t)value.raw_q;
        i=(i>=0?i/64:-((-i+63)/64))/(int64_t)samples;
        q=(q>=0?q/64:-((-q+63)/64))/(int64_t)samples;
        value.i=(int32_t)i;value.q=(int32_t)q;
        uint64_t power=(uint64_t)(value.raw_power/samples)*8u,dc=(uint64_t)(i*i+q*q);
        value.ac=power>dc?power-dc:0;*out=value;
    }
    FUN_C5_EST_WRITE(0x600a0450u,control|1u);delay_us(1);
    FUN_C5_EST_WRITE(0x600a0450u,old_control);
    FUN_C5_EST_WRITE(0x600a044cu,old_select);
    if(FUN_C5_EST_READ(0x600a0450u)!=old_control||FUN_C5_EST_READ(0x600a044cu)!=old_select)return -4;
    return result;
}
#endif

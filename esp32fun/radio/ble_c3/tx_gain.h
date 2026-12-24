/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source adaptation of C3 rom_set_tx_gain_mem, rom_bt_tx_dig_gain and
 * rom1_bt_set_tx_gain BT partition selection. Hashes/full license in
 * docs/radio-sources.json. No vendor archive linkage or calibration-context import.
 */
#ifndef FUN_BLE_C3_TX_GAIN_H
#define FUN_BLE_C3_TX_GAIN_H
#include "em.h"
/* Explicitly UNCALIBRATED diagnostic control. Unit-IQ and midscale DC are
 * not measured corrections. All16 hardware TX-power selectors receive the
 * same attenuated entry, so no requested dBm/power-setting accuracy is claimed.
 * PA code is the source packing primitive's seven-bit field, not dBm.
 * No Wi-Fi PA-force profile or Wi-Fi gain partition is enabled here. */
static inline int fun_ble_c3_bt_tx_gain(unsigned pa_code,int digital_quarter_db,
                                      unsigned *first,unsigned *entries)
{
    if(pa_code>127u || digital_quarter_db< -64 || digital_quarter_db>0 || !first || !entries)return -1;
    unsigned base=(FUN_BLE_C3_READ32(0x60006000u)>>18)&255u;
    /* C3 RX uses0..79/80..159. Reject an unknown TX partition before writing. */
    if(base<160u || base>224u)return -2;
    unsigned start=base+16u;
    for(unsigned n=0;n<16u;++n){
        unsigned index=start+n;
        /* Exact rom_set_tx_gain_mem formula at BT=1: TX base+16, neutral
         * DC/IQ vector{256,256,256,256}, zero additional IQ attenuation. */
        FUN_BLE_C3_WRITE32(0x600060ccu,0x02000000u|(pa_code<<10));
        FUN_BLE_C3_WRITE32(0x600060c8u,0x100f0u+(index<<8));
        FUN_BLE_C3_WRITE32(0x600060ccu,0x00100804u);
        FUN_BLE_C3_WRITE32(0x600060c8u,0x1000fu+(index<<8));
    }
    unsigned byte=(uint8_t)(int8_t)digital_quarter_db;
    uint32_t gain=byte*0x01010101u;
    for(unsigned n=0;n<4u;++n)FUN_BLE_C3_WRITE32(0x60006014u+4u*n,gain);
    FUN_BLE_C3_DMA_FENCE();*first=start;*entries=16u;return 0;
}
#endif

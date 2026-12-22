/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source interpretation of ESP32-C3 r_lld_con_rx_sync_time_update and
 * r_lld_con_rx_channel_assess. Input hashes/full license: docs/radio-sources.json.
 * Register meaning is source-evidenced; OTA accuracy is not yet qualified.
 */
#ifndef FUN_BLE_C3_METADATA_H
#define FUN_BLE_C3_METADATA_H
#include "em.h"
typedef struct {
    fun_ble_c3_clock start;
    int8_t rssi_raw; /* signed native value; absolute dBm needs RF calibration */
    uint8_t channel;
    uint16_t status;
} fun_ble_c3_rx_metadata;
/* Supply the BLE1M sync position ((RF_TIMING_1M>>8)&127)+40 microseconds,
 * exactly as initialized by the source controller. Hardware records the
 * sync detection time; subtracting this offset reconstructs packet start.
 * No timestamp is fabricated from when CPU polling happens to see a packet.
 */
static inline int fun_ble_c3_rx_metadata_get(const fun_ble_c3_em *memory,unsigned index,
    unsigned context,unsigned sync_position_us,fun_ble_c3_rx_metadata *out)
{
    if(!memory || !out || index>=10u || context>=12u || sync_position_us>312u)return -1;
    const uint8_t *rx=memory->bytes+FUN_BLE_C3_RX+20u*index;
    uint16_t next=fun_ble_c3_le16(rx),status=fun_ble_c3_le16(rx+2u);
    if(!(next&0x8000u) || (status&0x8000u))return 0;
    unsigned fine_context=fun_ble_c3_le16(rx+12u);
    if((fine_context>>11)!=context)return -2;
    unsigned high=fun_ble_c3_le16(rx+10u),info=fun_ble_c3_le16(rx+6u);
    if((high&0xf000u) || ((info>>8)&63u)>39u)return -3;
    uint32_t halfslot=(uint32_t)fun_ble_c3_le16(rx+8u)|(uint32_t)high<<16;
    int fine=624-(int)(fine_context&1023u)-(int)(2u*sync_position_us);
    /* Bounds from the identified controller; at most two half-slot carries. */
    if(fine< -1249 || fine>624)return -3;
    while(fine<0){halfslot=(halfslot-1u)&0x0fffffffu;fine+=625;}
    fun_ble_c3_rx_metadata result;
    result.start.halfslot=halfslot;result.start.half_us=(uint16_t)fine;
    result.rssi_raw=(int8_t)(uint8_t)info;result.channel=(uint8_t)((info>>8)&63u);
    result.status=status;*out=result;return 1;
}
/* Signed nearest modular elapsed half-us (28-bit BT clock wraps ~23.3h).
 * Use only if the two observations are less than half a wrap apart. */
static inline int64_t fun_ble_c3_clock_elapsed(fun_ble_c3_clock after,fun_ble_c3_clock before)
{
    uint32_t slots=(after.halfslot-before.halfslot)&0x0fffffffu;
    int32_t delta=(int32_t)(slots<<4)>>4;
    return (int64_t)delta*625+(int32_t)after.half_us-(int32_t)before.half_us;
}
#endif

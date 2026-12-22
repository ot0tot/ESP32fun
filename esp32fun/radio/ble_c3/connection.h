/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of C3 r_lld_con_start and
 * r_lld_con_tx_prog_new_packet exchange-memory fields. Full input hashes and
 * license: docs/radio-sources.json. This is a descriptor interface, not an assertion
 * that the RF engine has established a connection or delivered a packet.
 */
#ifndef FUN_BLE_C3_CONNECTION_H
#define FUN_BLE_C3_CONNECTION_H
#include "em.h"
#include "../fun_ble_ll.h"
/* The connected format3 hardware owns SN/NESN, acknowledgement and on-air
 * retransmission. Its TX descriptor bit15 is NOT a timestamped PHY-TX
 * completion. Do not naively pass that bit into fun_ble_ll_tx_complete.
 * Portable LL (software-ACK backend) and this hardware-ACK interface are
 * distinct until hardware state reconciliation has been implemented/tested.
 * Only context0/two native slots are exposed; no fake multi-connection claim.
 */
static inline int fun_ble_c3_connected_prepare(fun_ble_c3_em *memory,
    const fun_ble_ll_parameters *parameters,unsigned unmapped_channel,unsigned rx_half_window_us)
{
    if(!memory || !parameters || !fun_ble_ll_parameters_valid(parameters) ||
       !fun_ble_ll_access_address_valid(parameters->access_address) ||
       parameters->crc_init>0xffffffu || parameters->hop<5u || parameters->hop>16u ||
       fun_ble_ll_map_count(parameters->map)<2u ||
       unmapped_channel>36u || !rx_half_window_us || rx_half_window_us>=0x4000u)return -1;
    uint8_t *cs=memory->bytes+FUN_BLE_C3_CS;
    memset(cs,0,90u);
    fun_ble_c3_put16(cs,3u); /* peripheral connection, single antenna */
    fun_ble_c3_put16(cs+2u,0x800u);
    fun_ble_c3_put16(cs+4u,0x1100u); /* 1M TX/RX; normal connected format */
    fun_ble_c3_put16(cs+12u,(uint16_t)parameters->access_address);
    fun_ble_c3_put16(cs+14u,(uint16_t)(parameters->access_address>>16));
    fun_ble_c3_put16(cs+16u,(uint16_t)parameters->crc_init);
    fun_ble_c3_put16(cs+18u,(uint16_t)(parameters->crc_init>>16));
    fun_ble_c3_put16(cs+22u,(uint16_t)(0x8000u|((unsigned)parameters->hop<<8)|unmapped_channel));
    fun_ble_c3_put16(cs+26u,(uint16_t)rx_half_window_us);
    fun_ble_c3_put16(cs+28u,FUN_BLE_C3_TX);
    fun_ble_c3_put16(cs+34u,fun_ble_c3_le16(parameters->map));
    fun_ble_c3_put16(cs+36u,fun_ble_c3_le16(parameters->map+2u));
    fun_ble_c3_put16(cs+38u,parameters->map[4]);
    fun_ble_c3_put16(cs+40u,27u); /* no Data Length Extension/encryption */
    for(unsigned slot=0;slot<2u;++slot){
        uint8_t *tx=memory->bytes+FUN_BLE_C3_TX+14u*slot;
        memset(tx,0,14u);
        fun_ble_c3_put16(tx,(uint16_t)(0x8000u|FUN_BLE_C3_TX|((slot^1u)*14u)));
    }
    return 0;
}
/* The native controller programs the unmapped CSA1 index; the hardware
 * channel map remaps it. Do not supply an already-remapped index here. */
static inline int fun_ble_c3_connected_channel(fun_ble_c3_em *memory,unsigned unmapped)
{
    if(!memory || unmapped>36u)return -1;
    uint8_t *field=memory->bytes+FUN_BLE_C3_CS+22u;
    fun_ble_c3_put16(field,(uint16_t)((fun_ble_c3_le16(field)&0xffc0u)|unmapped));return 0;
}
/* Caller must keep the engine idle while replacing CS and may only publish
 * into a slot the native MAC has released. PDU input carries LLID/MD only;
 * SN/NESN and reserved bits are rejected, not silently rewritten. */
static inline int fun_ble_c3_connected_tx(fun_ble_c3_em *memory,unsigned slot,
                                        const uint8_t *pdu,unsigned bytes)
{
    if(!memory || !pdu || slot>=2u || bytes<2u || bytes>29u || pdu[1]!=bytes-2u ||
       (pdu[0]&0xecu) || !(pdu[0]&3u) || ((pdu[0]&3u)==3u && !pdu[1]))return -1;
    uint8_t *tx=memory->bytes+FUN_BLE_C3_TX+14u*slot;
    unsigned next=fun_ble_c3_le16(tx);
    if(!(next&0x8000u))return -2;
    if((next&0x7fffu)!=(FUN_BLE_C3_TX+((slot^1u)*14u)))return -3;
    unsigned logical=FUN_BLE_C3_PAYLOAD+slot*64u;
    if(bytes>2u)memcpy(memory->bytes+logical,pdu+2u,bytes-2u);
    fun_ble_c3_put16(tx+2u,fun_ble_c3_le16(pdu));
    fun_ble_c3_put16(tx+4u,bytes>2u?(uint16_t)logical:0u);
    FUN_BLE_C3_DMA_FENCE();
    fun_ble_c3_put16(tx,(uint16_t)(next&0x7fffu));
    FUN_BLE_C3_DMA_FENCE();return 0;
}
#endif

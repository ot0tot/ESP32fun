/* SPDX-License-Identifier: MIT */
/* RW BLE 8.0.9 exchange memory at 0x3ffb0000 (D4), reconstructed from the
 * ESP32 ROM (r_lld_init, r_lld_adv_start, r_lld_evt_schedule) and the
 * native layout the SDK peripheral shows:
 * - 0x0000: exchange table, 16 entries of {u16 control, u16 CS pointer};
 *   r_lld_evt_schedule programs entry (event time & 15) with mode 2 and
 *   the hardware runs it in that slot. Native done entries read 0x0012.
 * - 0x0040: frequency table (r_rf_rw_init): 0,2..78 then 1,3..79.
 * - 0x00b6: control structures, 0x5a bytes each; the link label in CS +4 is
 *   the index (connection 0 at 0xb6, advertising 9 at 0x3e0, ROM test 10).
 * - TX descriptors {next, header, data pointer, 0}; RX descriptors 12 bytes
 *   {next, status, header, channel/RSSI, data pointer, 0}; the current RX
 *   descriptor pointer is core +0x2c (r_lld_init: 0x948).
 * Advertising buffers hold AdvData only; the core adds AdvA from BDADDR. */
#ifndef FUN_BLE_D4_EM_H
#define FUN_BLE_D4_EM_H
#include <stdint.h>
#include "core.h"
#define FUN_BLE_D4_EM_BYTES 0x2000u
#define FUN_BLE_D4_FREQ 0x0040u
#define FUN_BLE_D4_CS0 0x00b6u
#define FUN_BLE_D4_CS_BYTES 0x5au
#define FUN_BLE_D4_ADV_LABEL 9u
#define FUN_BLE_D4_ADV_CS (FUN_BLE_D4_CS0+FUN_BLE_D4_ADV_LABEL*FUN_BLE_D4_CS_BYTES)
#define FUN_BLE_D4_TX_ADV 0x0620u
#define FUN_BLE_D4_TX_RSP 0x0618u
#define FUN_BLE_D4_RX_DESC 0x0948u
#define FUN_BLE_D4_RX_COUNT 8u
#define FUN_BLE_D4_RX_BUF 0x1000u
/* Native D4 buffers are 0x104 bytes apart: leave room beyond a
 * length-255 PDU for the engine's trailing storage, including noise syncs. */
#define FUN_BLE_D4_RX_BUF_BYTES 0x104u
#define FUN_BLE_D4_ADV_DATA 0x0b70u
#define FUN_BLE_D4_RSP_DATA 0x0b4au
#ifndef FUN_BLE_D4_DMA_FENCE
#if defined(__XTENSA__)
#define FUN_BLE_D4_DMA_FENCE() __asm__ volatile("memw":::"memory")
#else
#define FUN_BLE_D4_DMA_FENCE() __asm__ volatile("":::"memory")
#endif
#endif
#define FUN_BLE_D4_EM16(offset) (*(volatile uint16_t *)(uintptr_t)(FUN_BLE_D4_EM+(offset)))
static inline void fun_ble_d4_em_put(uint32_t offset,uint16_t value)
{FUN_BLE_D4_EM16(offset)=value;FUN_BLE_D4_DMA_FENCE();}
static inline uint16_t fun_ble_d4_em_get(uint32_t offset)
{uint16_t value=FUN_BLE_D4_EM16(offset);FUN_BLE_D4_DMA_FENCE();return value;}
static inline void fun_ble_d4_em_bytes(uint32_t offset,const uint8_t *data,unsigned n)
{
    volatile uint8_t *p=(volatile uint8_t *)(uintptr_t)(FUN_BLE_D4_EM+offset);
    for(unsigned i=0;i<n;++i)p[i]=data[i];
    FUN_BLE_D4_DMA_FENCE();
}
static inline void fun_ble_d4_em_clear(void)
{
    volatile uint32_t *p=(volatile uint32_t *)(uintptr_t)FUN_BLE_D4_EM;
    for(unsigned i=0;i<FUN_BLE_D4_EM_BYTES/4u;++i)p[i]=0;
    FUN_BLE_D4_DMA_FENCE();
}
static inline void fun_ble_d4_rx_ring(void)
{
    for(unsigned i=0;i<FUN_BLE_D4_RX_COUNT;++i){
        uint32_t d=FUN_BLE_D4_RX_DESC+12u*i;
        fun_ble_d4_em_put(d,(uint16_t)(FUN_BLE_D4_RX_DESC+12u*((i+1u)%FUN_BLE_D4_RX_COUNT)));
        fun_ble_d4_em_put(d+2u,0);fun_ble_d4_em_put(d+4u,0);fun_ble_d4_em_put(d+6u,0);
        fun_ble_d4_em_put(d+8u,(uint16_t)(FUN_BLE_D4_RX_BUF+FUN_BLE_D4_RX_BUF_BYTES*i));
        fun_ble_d4_em_put(d+10u,0);
    }
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x2cu,FUN_BLE_D4_RX_DESC);
}
/* r_lld_init core values. bdaddr is little-endian; random sets BDADDRU
 * bit 16 as the native peripheral's random address does. The radio
 * control word 0x2f0 and 0x390 low bits are the native configuration
 * (r_btdm_option_data via r_lld_init). */
static inline void fun_ble_d4_core_init(const uint8_t bdaddr[6],unsigned random)
{
    esp32_radio_update(FUN_BLE_D4_CNTL,0x100u,0);
    esp32_radio_update(FUN_BLE_D4_CNTL,0xf0u,0xe0u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0xf0u,0x81be00d2u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_INTCNTL,0x33au);
    esp32_radio_update(FUN_BLE_D4_CNTL,(1u<<21)|(1u<<20),0);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x24u,(uint32_t)bdaddr[0]|(uint32_t)bdaddr[1]<<8|(uint32_t)bdaddr[2]<<16|(uint32_t)bdaddr[3]<<24);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x28u,(uint32_t)bdaddr[4]|(uint32_t)bdaddr[5]<<8|(random?1u<<16:0));
    esp32_radio_update(FUN_BLE_D4_CNTL,0x200u,0x200u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x90u,7u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0xb0u,0x494u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0xb4u,0x4dcu);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0xb8u,0xc0cu);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x120u,0x524u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x124u,3u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x190u,0x801eu);
    fun_ble_d4_em_clear();
    static const uint8_t freq[80]={0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30,32,34,36,38,40,42,44,46,48,50,52,54,56,58,
        60,62,64,66,68,70,72,74,76,78,1,3,5,7,9,11,13,15,17,19,21,23,25,27,29,31,33,35,37,39,41,43,45,47,49,51,53,55,57,59,
        61,63,65,67,69,71,73,75,77,79};
    fun_ble_d4_em_bytes(FUN_BLE_D4_FREQ,freq,sizeof(freq));
    fun_ble_d4_rx_ring();
    esp32_radio_update(0x3ff712e0u,0x1000u,0);
    /* r_rf_rw_le_init: CNTL |= 0xf0 then sync error threshold 4 */
    esp32_radio_update(FUN_BLE_D4_CNTL,0xf0u,0xf0u);
    esp32_radio_update(FUN_BLE_D4_CNTL,7u,4u);
    esp32_radio_update(FUN_BLE_D4_CNTL,0x100u,0x100u);
}
/* ADV_IND (header type 0) with SCAN_RSP (type 4), as the native layout
 *: CS format 4, AA 8e89bed6, CRC 555555, hop field 0x8027 with
 * the channel map in core +0x90, TX power 7, priority word 0x2505. */
static inline int fun_ble_d4_adv_prepare(const uint8_t *data,unsigned n,const uint8_t *rsp,unsigned rn,unsigned chmap)
{
    if(n>31u||rn>31u||(n&&!data)||(rn&&!rsp))return -1;
    uint32_t cs=FUN_BLE_D4_ADV_CS;
    for(unsigned i=0;i<FUN_BLE_D4_CS_BYTES;i+=2u)fun_ble_d4_em_put(cs+i,0);
    fun_ble_d4_em_put(cs+0x00u,0xf604u);
    fun_ble_d4_em_put(cs+0x04u,0x2000u|FUN_BLE_D4_ADV_LABEL);
    fun_ble_d4_em_put(cs+0x06u,0xbed6u);fun_ble_d4_em_put(cs+0x08u,0x8e89u);
    fun_ble_d4_em_put(cs+0x0au,0x5555u);fun_ble_d4_em_put(cs+0x0cu,0x0055u);
    fun_ble_d4_em_put(cs+0x10u,0x8027u);
    fun_ble_d4_em_put(cs+0x12u,7u);
    fun_ble_d4_em_put(cs+0x16u,FUN_BLE_D4_TX_ADV);
    fun_ble_d4_em_put(cs+0x1au,8u);
    fun_ble_d4_em_put(cs+0x58u,0x2505u);
    if(n)fun_ble_d4_em_bytes(FUN_BLE_D4_ADV_DATA,data,n);
    if(rn)fun_ble_d4_em_bytes(FUN_BLE_D4_RSP_DATA,rsp,rn);
    fun_ble_d4_em_put(FUN_BLE_D4_TX_ADV,FUN_BLE_D4_TX_RSP);
    fun_ble_d4_em_put(FUN_BLE_D4_TX_ADV+2u,(uint16_t)((6u+n)<<8));
    fun_ble_d4_em_put(FUN_BLE_D4_TX_ADV+4u,FUN_BLE_D4_ADV_DATA);
    fun_ble_d4_em_put(FUN_BLE_D4_TX_ADV+6u,0);
    fun_ble_d4_em_put(FUN_BLE_D4_TX_RSP,FUN_BLE_D4_TX_ADV);
    fun_ble_d4_em_put(FUN_BLE_D4_TX_RSP+2u,(uint16_t)(((6u+rn)<<8)|4u));
    fun_ble_d4_em_put(FUN_BLE_D4_TX_RSP+4u,FUN_BLE_D4_RSP_DATA);
    fun_ble_d4_em_put(FUN_BLE_D4_TX_RSP+6u,0);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0x90u,chmap&7u);
    ESP32_RADIO_WRITE(FUN_BLE_D4_BASE+0xa0u,0x5dcu);
    return 0;
}
/* Program exchange-table entry for slot (BLE base time & 15). */
static inline void fun_ble_d4_et_program(unsigned slot,uint16_t cs)
{
    uint32_t e=4u*(slot&15u);
    fun_ble_d4_em_put(e,0);fun_ble_d4_em_put(e+2u,cs);
    fun_ble_d4_em_put(e,(uint16_t)((fun_ble_d4_em_get(e)&~0x3fu)|2u));
}
#endif

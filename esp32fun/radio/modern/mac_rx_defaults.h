/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Source adaptation of production C5 libpp MAC/DMA register semantics.
 * Full input hashes and adapted functions: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM MAC controller or captured machine code is linked/called.
 * Production-reference behavior; physical C5/ECO2 MAC acceptance is pending.
 */
#ifndef FUN_MODERN_C5_MAC_RX_DEFAULTS_H
#define FUN_MODERN_C5_MAC_RX_DEFAULTS_H
#include "mac_registers.h"
/* WiFi-only receive arbitration from hal_init's fixed initial fallback
 * priorities: active0, ACK0, default1. No BLE scheduler/coexistence claim.
 * Native hal_coex_pti_init and enable_default_pti must precede receive. */
static inline void fun_c5_mac_rx_priority_defaults(void)
{
    fun_c5_mac_update(0x600a4dd8u,0,0x20u);
    fun_c5_mac_update(0x600a4dd8u,0,0x10u);
    fun_c5_mac_update(0x600a42fcu,0xffu,0);
    fun_c5_mac_update(0x600a4dd8u,15u,1u);
}
/* Native mac_last_rxbuf_init and hardware-beacon reload setup. These are
 * explicit protocol-match defaults, never a captured MAC register image. */
static inline void fun_c5_mac_last_rx_defaults(void)
{
    static const uint32_t offsets[6]={6,6,6,28,28,17};
    static const uint32_t matches[6]={0x608,0x808,0x8e88,0x44004300,0x43004400,1};
    static const uint32_t masks[6]={0xffff,0xffff,0xffff,0xffffffff,0xffffffff,0xff};
    for(unsigned n=0;n<6;n++){
        FUN_C5_MAC_WRITE(0x600a4124u+4u*n,0x23000u|offsets[n]);
        FUN_C5_MAC_WRITE(0x600a4140u+4u*n,matches[n]);
        FUN_C5_MAC_WRITE(0x600a415cu+4u*n,masks[n]);
    }
    fun_c5_mac_update(0x600a4120u,0,0x3f00u);
    fun_c5_mac_update(0x600a4120u,0,0x7eu);
    fun_c5_mac_update(0x600a4098u,0,0x08000000u);
    fun_c5_mac_update(FUN_C5_MAC_RX_CONTROL,0,0x08000000u);
}
/* Native hal_he_set_mac_delay has distinct FPGA and chip branches. This
 * implements the actual-chip branch with caller-provided jitter0..10, avoiding
 * an OS/random callback and retaining the field widths/neighboring bits. */
static inline int fun_c5_mac_chip_timing(unsigned jitter)
{
    if(jitter>10u)return FUN_C5_MAC_INVALID;
    fun_c5_mac_update(0x600a4c58u,0x001ffc00u,0x000f0000u);
    fun_c5_mac_update(0x600a4c58u,0x000003ffu,0x100u+jitter);
    fun_c5_mac_update(0x600a4c58u,0x7fe00000u,0x0bc00000u);
    fun_c5_mac_update(0x600a4c54u,0x7fe00000u,(0x101u+jitter)<<21);
    fun_c5_mac_update(0x600a4c54u,0x001ffc00u,0x0009d800u);return 0;
}
/* Native mac_txrx_init, separated into source field operations. No TX queue
 * is enabled. ACK/CTS tables are explicit legacy defaults; this sets their
 * rates, it does not establish own-address ACK generation on real hardware. */
static inline int fun_c5_mac_rx_pipeline_defaults(unsigned jitter)
{
    if(jitter>10u)return FUN_C5_MAC_INVALID;
    fun_c5_mac_rx_stop();
    fun_c5_mac_update(0x600a4c8cu,0,0x8080a000u);
    fun_c5_mac_update(0x600a4c8cu,0,0x1000u);
    fun_c5_mac_update(0x600a4c8cu,0,0x10000000u);
    fun_c5_mac_update(0x600a4c98u,8u,0);
    for(unsigned i=0;i<4u;++i)fun_c5_mac_update(0x600a40fcu+i*4u,0xffff0000u,0);
    for(unsigned i=0;i<2u;++i){
        fun_c5_mac_update(0x600a40fcu+i*4u,0,0x01000000u);
        fun_c5_mac_update(0x600a40fcu+i*4u,0,0x04000000u);
    }
    fun_c5_mac_update(0x600a4c8cu,0,0x200u);
    fun_c5_mac_update(0x600a4114u,0,1u);fun_c5_mac_update(0x600a4114u,0,16u);
    fun_c5_mac_update(0x600a4118u,0,0x80000000u);
    fun_c5_mac_update(0x600a4118u,0x0ff00000u,0x01b00000u);
    fun_c5_mac_update(0x600a4c9cu,0,3u);
    fun_c5_mac_chip_timing(jitter);
    FUN_C5_MAC_WRITE(0x600a444cu,0x00090a0bu);FUN_C5_MAC_WRITE(0x600a4458u,0x00090a0bu);
    FUN_C5_MAC_WRITE(0x600a4450u,0x00050100u);FUN_C5_MAC_WRITE(0x600a445cu,0x00050100u);
    fun_c5_mac_update(0x600a4c1cu,0xfffu,15u);
    fun_c5_mac_update(0x600a4c1cu,0,0x80000000u);
    fun_c5_mac_update(0x600a4c1cu,0,0x40000000u);
    fun_c5_mac_update(0x600a4c20u,0xfffu,0xf0u);fun_c5_mac_update(0x600a4c24u,0xfffu,0xf0u);
    fun_c5_mac_update(0x600a4ca4u,0xf0u,0x40u);
    fun_c5_mac_update(0x600a4c60u,0,0x7fff0000u);
    fun_c5_mac_update(0x600a4c60u,0,0x80000000u);
    fun_c5_mac_update(0x600a4308u,0,2u);
    fun_c5_mac_rx_priority_defaults();
    fun_c5_mac_last_rx_defaults();
    return 0;
}
/* Receive-only sniffer policy derived from hal_init/hal_sniffer_enable.
 * All own-address comparators are disabled to avoid accidentally ACKing
 * traffic in the first DMA probe. Full station/ACK policy comes later. */
static inline void fun_c5_mac_sniffer_defaults(void)
{
    FUN_C5_MAC_WRITE(FUN_C5_MAC_IRQ_ENABLE,0);
    for(unsigned i=0;i<4u;++i){
        uint32_t filter=0x600a40d8u+i*4u;
        fun_c5_mac_update(filter,0,0x280u);fun_c5_mac_update(filter,0x400u,0);
        fun_c5_mac_update(filter,0,5u);fun_c5_mac_update(filter,0x2040u,0);
    }
    for(unsigned i=0;i<3u;++i){
        fun_c5_mac_update(0x600a4004u+i*8u,0x80000000u,0);
        fun_c5_mac_update(0x600a4060u+i*8u,0x10000u,0);
        fun_c5_mac_update(0x600a40d8u+i*4u,0x450u,0);
        fun_c5_mac_update(0x600a4004u+i*8u,0x40000000u,i==1u?0x40000000u:0);
    }
    fun_c5_mac_update(0x600a40e4u,0,0x20000u);
    fun_c5_mac_update(0x600a40e4u,0x38fu,0);
    fun_c5_mac_update(0x600a4098u,0x0080ffffu,0x00000101u);
    fun_c5_mac_update(0x600a410cu,1u,0); /* no complete HE-SIGB dump */
    fun_c5_mac_update(0x600a4c7cu,0x40000u,0);
    /* Do not copy hal_crypto_init here: its0x30000 keeps management crypto
     * bits16/17 enabled. Raw protected RX needs the explicit bypass below. */
    fun_c5_mac_update(0x600a4c00u,0xf0u,0); /* MAC enable, CPU IRQ remains masked */
}
/* Source raw-RX policy: native hal_crypto_enable identifies enable bits0/1/8
 * and management16/17; native disable returns to30000, not an all-path bypass.
 * Source software CCMP owns authentication, replay and decryption. Zero these
 * mapped control words and key-index mask explicitly; never install native
 * key tables or trust a protected native-error frame as plaintext. OTA
 * protected-frame byte preservation must still qualify this policy on C5. */
static inline void fun_c5_mac_crypto_raw_bypass(void)
{
    for(unsigned offset=0;offset<=0x14u;offset+=4u)FUN_C5_MAC_WRITE(0x600a4800u+offset,0);
}
#endif

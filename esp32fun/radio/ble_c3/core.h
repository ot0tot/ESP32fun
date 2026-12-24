/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source adaptation of ESP32-C3 r_lld_core_init and r_rf_rw_v9_le_init.
 * Source references in docs/radio-sources.json. No radio archive linkage.
 */
#ifndef FUN_BLE_C3_CORE_H
#define FUN_BLE_C3_CORE_H
#include "em.h"
/* RTC_CNTL DIG_PWC/DIG_ISO hold BT_FORCE_PD (bit 11) and BT_FORCE_ISO
 * (bit 22) on both chips, at +0x88/+0x8c on the C3 and +0x90/+0x94 on the
 * S3 (IDF soc/<chip>/include/soc/rtc_cntl_reg.h). */
#if defined(ESP32FUN_ESP32S3)
#define FUN_BLE_RTC_DIG_PWC 0x60008090u
#define FUN_BLE_RTC_DIG_ISO 0x60008094u
#else
#define FUN_BLE_RTC_DIG_PWC 0x60008088u
#define FUN_BLE_RTC_DIG_ISO 0x6000808cu
#endif
/* Actual C3 initialization scalars, not an imported controller context:
 * ROM initialized sdk_cfg_priv_opts +1a=30us,+2e=150us,+30=200us.
 * The object relocation/disassembly reads +1a,+2e,+30 (the decompiler's
 * unresolved external-variable labels alone give misleading offsets).
 * Validate timing for the selected connection interval. */
static inline int fun_ble_c3_core_start(fun_ble_c3_core *state,fun_ble_c3_em *memory,
                                      uintptr_t physical,unsigned rf_gain_ready,unsigned polls)
{
    if(!state || !memory || state->enabled || state->mapped || !rf_gain_ready || !polls)return -1;
    /* esp_bt_power_domain_on (bt/controller/esp32c3/bt.c): clear RTC_CNTL
     * BT_FORCE_PD (DIG_PWC bit11) and BT_FORCE_ISO (DIG_ISO bit22). These RTC
     * bits survive a chip reset; an SDK image that left Bluetooth unused sets
     * both, and the core then reads as zero. Prior values are restored. */
    state->bt_power=FUN_BLE_C3_READ32(FUN_BLE_RTC_DIG_PWC)&0x800u;
    state->bt_isolation=FUN_BLE_C3_READ32(FUN_BLE_RTC_DIG_ISO)&0x400000u;
    fun_ble_c3_update(FUN_BLE_RTC_DIG_PWC,~0x800u,0);
    fun_ble_c3_update(FUN_BLE_RTC_DIG_ISO,~0x400000u,0);
    state->clock=FUN_BLE_C3_READ32(0x60026014u);
    state->reset=FUN_BLE_C3_READ32(0x60026018u);
    fun_ble_c3_update(0x60026014u,0xffffffffu,0x30800u); /* BTBB and BTLC */
    fun_ble_c3_update(0x60026018u,0xffffc1f7u,0); /* BTBB/LC reset domains */
    if(FUN_BLE_C3_READ32(0x60031004u)!=0x09001b00u){
        FUN_BLE_C3_WRITE32(0x60026018u,state->reset);FUN_BLE_C3_WRITE32(0x60026014u,state->clock);
        fun_ble_c3_update(FUN_BLE_RTC_DIG_ISO,~0x400000u,state->bt_isolation);
        fun_ble_c3_update(FUN_BLE_RTC_DIG_PWC,~0x800u,state->bt_power);return -2;
    }
    /* The core reset/disable precedes remapping any bank. */
    FUN_BLE_C3_WRITE32(0x6003100cu,0);
    fun_ble_c3_update(0x60031000u,0xfffffeffu,0x80000000u);
    unsigned remaining=polls;
    while(remaining && (FUN_BLE_C3_READ32(0x60031000u)&0x80000000u))--remaining;
    if(!remaining)return -3;
    if(fun_ble_c3_em_map(state,memory,physical))return -4;
    fun_ble_c3_em_prepare(memory);
    /* RF interface delays from bt_rw_v9, BLE1M only, no proprietary CCA. */
    fun_ble_c3_update(0x60031074u,0xffffdfffu,0);
    for(unsigned i=0;i<4u;++i){
        fun_ble_c3_update(0x60031080u+4u*i,0xffffff00u,100u);
        fun_ble_c3_update(0x60031080u+4u*i,0xff00ffffu,0x640000u);
        fun_ble_c3_update(0x60031090u+4u*i,0xffffff80u,13u);
    }
    FUN_BLE_C3_WRITE32(0x60031070u,0);
    fun_ble_c3_update(0x60031074u,0xffffffffu,0x1020u);
    FUN_BLE_C3_WRITE32(0x60031078u,0x0cc10100u);
    FUN_BLE_C3_WRITE32(0x60031094u,0x00020202u);
    FUN_BLE_C3_WRITE32(0x60031098u,0x0f020202u);
    FUN_BLE_C3_WRITE32(0x6003109cu,0x0f020202u);
    /* r_lld_core_init follows RF interface initialization. Poll rather than
     * routing interrupts into an uninstalled controller ISR. */
    FUN_BLE_C3_WRITE32(0x60031000u,0x0010060fu);
    FUN_BLE_C3_WRITE32(0x600310e0u,(200u<<17)|(150u<<1));
    FUN_BLE_C3_WRITE32(0x6003100cu,0);
    FUN_BLE_C3_WRITE32(0x60031120u,0xffff02d9u);
    FUN_BLE_C3_WRITE32(0x60031130u,0x000c0c00u);
    FUN_BLE_C3_WRITE32(0x60031134u,0x00000c00u);
    FUN_BLE_C3_WRITE32(0x60031138u,0x000c0c00u);
    FUN_BLE_C3_WRITE32(0x6003113cu,0x00000c00u);
    FUN_BLE_C3_WRITE32(0x60031170u,0x000a0c60u);
    FUN_BLE_C3_WRITE32(0x60031174u,0x00000c60u);
    FUN_BLE_C3_WRITE32(0x60031148u,0x10u);
    fun_ble_c3_update(0x600312d4u,0xfffffe00u,FUN_BLE_C3_RX_LIMIT);
    FUN_BLE_C3_WRITE32(0x60031024u,FUN_BLE_C3_RX);
    /* Seed registers are packet-engine counters; no encryption/PRNG or
     * advertising random delay is claimed by this diagnostic. */
    FUN_BLE_C3_WRITE32(0x60031178u,0x80000001u);
    FUN_BLE_C3_WRITE32(0x6003117cu,0x80000002u);
    FUN_BLE_C3_DMA_FENCE();
    fun_ble_c3_update(0x60031000u,0xffffffffu,0x100u);
    state->enabled=1;return 0;
}
/* No SRAM or EM mapping is released until the engine is definitely stopped.
 * A timeout leaves state->mapped asserted and the buffers must remain live. */
static inline int fun_ble_c3_core_stop(fun_ble_c3_core *state,unsigned polls)
{
    if(!state || !polls)return -1;
    FUN_BLE_C3_WRITE32(0x6003100cu,0);
    fun_ble_c3_update(0x60031000u,0xfffffeffu,0x80000000u);
    unsigned remaining=polls;
    while(remaining && (FUN_BLE_C3_READ32(0x60031000u)&0x80000000u))--remaining;
    if(!remaining)return -2;
    FUN_BLE_C3_DMA_FENCE();
    if(state->mapped){
        for(unsigned bank=0;bank<8u;++bank)FUN_BLE_C3_WRITE32(0x60031204u+4u*bank,state->banks[bank]);
        for(unsigned n=0;n<=FUN_BLE_C3_RX_COUNT;++n)FUN_BLE_C3_WRITE32(0x60031204u+4u*(FUN_BLE_C3_RX_BANK0+n),state->rx_banks[n]);
        FUN_BLE_C3_WRITE32(0x600312c4u,state->enable0);
        FUN_BLE_C3_WRITE32(0x600312c8u,state->enable1);
        state->mapped=0;
    }
    state->enabled=0;
    fun_ble_c3_pti_restore(&state->pti);
    FUN_BLE_C3_WRITE32(0x60026018u,state->reset);
    FUN_BLE_C3_WRITE32(0x60026014u,state->clock);
    /* esp_bt_power_domain_off order: isolation before power-down. */
    fun_ble_c3_update(FUN_BLE_RTC_DIG_ISO,~0x400000u,state->bt_isolation);
    fun_ble_c3_update(FUN_BLE_RTC_DIG_PWC,~0x800u,state->bt_power);return 0;
}
#endif

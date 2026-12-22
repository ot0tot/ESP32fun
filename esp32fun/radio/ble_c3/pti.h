/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source adaptation of C3 bt_bb_v2.o:coex_pti_v2. Native Bluetooth request,
 * grant and arbitration setup; no opaque controller or forced Wi-Fi profile.
 * Source references in docs/radio-sources.json.
 */
#ifndef FUN_BLE_C3_PTI_H
#define FUN_BLE_C3_PTI_H
#include "bb.h"
typedef struct {uint32_t saved[7];unsigned active;} fun_ble_c3_pti_state;
static const uintptr_t fun_ble_c3_pti_registers[7]={
    0x6001c080u,0x60031530u,0x60031150u,0x60035084u,0x6003509cu,0x60035098u,0x60031048u};
static inline int fun_ble_c3_pti_start(fun_ble_c3_pti_state *state)
{
    if(!state || state->active)return -1;
    for(unsigned n=0;n<7u;++n)state->saved[n]=FUN_BLE_C3_READ32(fun_ble_c3_pti_registers[n]);
    state->active=1;
    fun_ble_c3_update(0x6001c080u,0xffffff3fu,0);
    fun_ble_c3_update(0x60031530u,0xffffffffu,0xf0u);
    fun_ble_c3_update(0x60031150u,0xffffffffu,0xf0u);
    fun_ble_c3_update(0x60035084u,0xfff000ffu,0x3c00u);
    fun_ble_c3_update(0x6003509cu,0xffffu,0x140000u);
    fun_ble_c3_update(0x60035098u,0xffffu,0x6400000u);
    fun_ble_c3_update(0x6003509cu,0xffff0000u,100u);
    fun_ble_c3_update(0x60035084u,0xffffffffu,1u);
    fun_ble_c3_update(0x60035084u,0xf0ffffffu,0xc000000u);
    fun_ble_c3_update(0x60031530u,0xffffffffu,1u);
    fun_ble_c3_update(0x60031150u,0xffffffffu,1u);
    fun_ble_c3_update(0x60031048u,0xffffffffu,0x100u);
    fun_ble_c3_update(0x60031048u,0xffffffffu,0xf0u);
    return 0;
}
/* Called after core reset has stopped the engine, before BT clocks are gated. */
static inline void fun_ble_c3_pti_restore(fun_ble_c3_pti_state *state)
{
    if(!state || !state->active)return;
    for(unsigned n=0;n<7u;++n)FUN_BLE_C3_WRITE32(fun_ble_c3_pti_registers[n],state->saved[n]);
    state->active=0;
}
#endif

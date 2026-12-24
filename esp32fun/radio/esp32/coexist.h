/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of coex_bt_high_prio in pinned classic librtc.a
 * bt_bb.o. Original ELF has no source opening notice. Full license:
 * ../../../licenses/Apache-2.0.txt. No controller/ROM call is made.
 * The SDK applies this after cold PHY init even when Bluetooth is unused.
 * Preserve exact APB aliases and each ordered field operation from the input.
 */
#ifndef FUN_ESP32_RADIO_COEX_H
#define FUN_ESP32_RADIO_COEX_H
#include "io.h"
typedef struct {uint32_t saved[8];unsigned active;} esp32_radio_coex_state;
static const uint32_t esp32_coex_registers[8]={0x3ff5c080u,0x600310d0u,0x60031300u,
 0x60033d30u,0x60033d38u,0x60033d40u,0x600041c4u,0x3ff5d040u};
static inline int esp32_radio_coex_priority(esp32_radio_coex_state *state)
{
 if(!state||state->active)return -2;
 for(unsigned i=0;i<8;++i)state->saved[i]=ESP32_RADIO_READ(esp32_coex_registers[i]);
 state->active=1;
 esp32_radio_update(0x3ff5c080u,0xc0u,0);
 esp32_radio_update(0x600310d0u,0xf0u,0);
 esp32_radio_update(0x60031300u,0xf0u,0);
 esp32_radio_update(0x60033d30u,1u,1u);
 esp32_radio_update(0x60033d30u,0x0f000000u,0x01000000u);
 esp32_radio_update(0x60033d30u,0x00f00000u,0x00400000u);
 esp32_radio_update(0x60033d38u,0xffff0000u,0x0c800000u);
 esp32_radio_update(0x60033d38u,0xffffu,10u);
 esp32_radio_update(0x60033d40u,0x38u,0x10u);
 esp32_radio_update(0x600041c4u,0x40u,0x40u);
 esp32_radio_update(0x600310d0u,1u,1u);
 esp32_radio_update(0x60031300u,1u,1u);
 esp32_radio_update(0x3ff5d040u,0x80000000u,0);
 return 0;
}
static inline void esp32_radio_coex_restore(esp32_radio_coex_state *state)
{
 if(!state||!state->active)return;
 for(unsigned i=8;i;--i)ESP32_RADIO_WRITE(esp32_coex_registers[i-1],state->saved[i-1]);
 state->active=0;
}
#endif

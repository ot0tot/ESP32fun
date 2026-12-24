/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems. */
/* SPDX-License-Identifier: Apache-2.0 */
/* Preserve broadcast reception while rejecting ACKs addressed to other stations. */
#ifndef FUN_C3_RX_POLICY_H
#define FUN_C3_RX_POLICY_H
static inline void legacy_c3_normal_rx_policy(void)
{
    fun_c3_radio_update(0x600330e4u,1u,1u);
}
#endif

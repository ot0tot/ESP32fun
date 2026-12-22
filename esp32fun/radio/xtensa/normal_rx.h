/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems. */
/* SPDX-License-Identifier: Apache-2.0 */
/* Set the independently mapped native hal_sniffer_disable bit0, preserving
 * all other policy fields. Full hal_sniffer_disable breaks broadcasts
 * in this source adapter. docs/radio-sources.json records references and controls.
 * Explicit receive-only sniffer probes retain their existing policy.
 * No vendor archive is linked. Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef FUN_S3_NORMAL_RX_H
#define FUN_S3_NORMAL_RX_H
#ifdef ESP32FUN_ESP32S3
static inline void fun_s3_normal_rx_policy(void)
{
    fun_xtensa_update(0x600330e4u,1u,1u);
}
#endif
#endif

/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* C5 Wi-Fi MAC clock prerequisite from modem_syscon_ll_enable_wifimac_clock
 * and MODEM_SYSCON_CLK_WIFIMAC_EN. Exact SDK inputs: docs/radio-sources.json.
 * This single named bit is enabled by the native reference before PHY init.
 * Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef FUN_MODERN_C5_WIFI_MAC_CLOCK_H
#define FUN_MODERN_C5_WIFI_MAC_CLOCK_H
#include "c5_baseband.h"
static inline void fun_modern_c5_wifi_mac_clock_enable(void)
{fun_modern_c5_update(0x600a9c14u,0,1u<<9);}
#endif

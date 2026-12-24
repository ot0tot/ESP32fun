/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32c6 IRQ facts; no SDK dependency. */
#ifndef FUN_RUNTIME_ESP32C6_H
#define FUN_RUNTIME_ESP32C6_H
#define FUN_IRQ_MATRIX 0x60010000u
#define FUN_IRQ_SOURCES 0x4du
#define FUN_IRQ_DISABLED_LINE 0x6u
#define FUN_IRQ_SOURCE_STATUS 0x60010134u
#define FUN_IRQ_CLOCK 0x60010140u
#define FUN_IRQ_RESERVED 0xf0000dbu
#define FUN_IRQ_GPIO_SOURCE 0x1eu
#define FUN_IRQ_TIMER_SOURCE 0x33u
#define FUN_IRQ_SOFTWARE0_SOURCE 0x16u
#define FUN_IRQ_SOFTWARE1_SOURCE 0x17u
#define FUN_IRQ_IDLE_THRESHOLD 0x1u
#define FUN_IRQ_ENABLE 0x20001000u
#define FUN_IRQ_TYPE 0x20001004u
#define FUN_IRQ_CLEAR 0x20001008u
#define FUN_IRQ_PENDING 0x2000100cu
#define FUN_IRQ_PRIORITY 0x20001010u
#define FUN_IRQ_THRESHOLD 0x20001090u
#define FUN_IRQ_SOFTWARE0 0x600c5090u
#define FUN_IRQ_SOFTWARE1 0x600c5094u
#include "runtime_time_esp32c6.h"
#endif

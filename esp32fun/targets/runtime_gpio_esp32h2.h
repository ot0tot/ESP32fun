/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned esp32h2 gpio facts; no SDK build dependency. */
#ifndef FUN_RUNTIME_GPIO_ESP32H2_H
#define FUN_RUNTIME_GPIO_ESP32H2_H
#include <stdint.h>
#define FUN_GPIO_IRQ_PINS 0x1cu
#define FUN_GPIO_IRQ_PIN_BASE 0x60091074u
#define FUN_GPIO_IRQ_STATUS 0x6009105cu
#define FUN_GPIO_IRQ_CLEAR 0x6009104cu
#define FUN_GPIO_IRQ_ENABLE_MASK 0x3e000u
#define FUN_GPIO_IRQ_NORMAL_ENABLE 0x2000u
#define FUN_GPIO_IRQ_TYPE_SHIFT 0x7u
#define FUN_GPIO_IRQ_FIELDS 0x3e380u
#endif

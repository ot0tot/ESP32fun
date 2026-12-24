/**
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32c5 GPIO interrupt facts (register/soc/gpio_reg.h at
 * ESP-IDF 880a203ae603d08a94d06aa01e0d6761958e5e9e); no SDK dependency. */
#ifndef FUN_RUNTIME_GPIO_ESP32C5_H
#define FUN_RUNTIME_GPIO_ESP32C5_H
#include <stdint.h>
#define FUN_GPIO_IRQ_PINS 0x1du
#define FUN_GPIO_IRQ_PIN_BASE 0x600910d4u
#define FUN_GPIO_IRQ_STATUS 0x600910a4u   /* GPIO_PROCPU_INT_REG (masked) */
#define FUN_GPIO_IRQ_CLEAR 0x6009107cu    /* GPIO_STATUS_W1TC_REG */
#define FUN_GPIO_IRQ_ENABLE_MASK 0x3e000u
#define FUN_GPIO_IRQ_NORMAL_ENABLE 0x2000u
#define FUN_GPIO_IRQ_TYPE_SHIFT 0x7u
#define FUN_GPIO_IRQ_FIELDS 0x3e380u
#endif

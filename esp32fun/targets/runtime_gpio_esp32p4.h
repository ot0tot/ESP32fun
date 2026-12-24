/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32p4 GPIO interrupt facts (soc/esp32p4 gpio_reg.h and
 * hal/esp32p4 gpio_ll.h at ESP-IDF c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74);
 * no SDK dependency. Pins 0-54 use the GPIO_INTR0 signal (int_ena bit 0, as
 * gpio_ll_intr_enable_on_core) and its two status banks INTR_0/INTR1_0. */
#ifndef FUN_RUNTIME_GPIO_ESP32P4_H
#define FUN_RUNTIME_GPIO_ESP32P4_H
#include <stdint.h>
#define FUN_GPIO_IRQ_PINS 55u
#define FUN_GPIO_IRQ_MASK_TYPE uint64_t
#define FUN_GPIO_IRQ_PIN_BASE 0x500e0074u
#define FUN_GPIO_IRQ_STATUS 0x500e005cu
#define FUN_GPIO_IRQ_STATUS_HIGH 0x500e0060u
#define FUN_GPIO_IRQ_CLEAR 0x500e004cu
#define FUN_GPIO_IRQ_CLEAR_HIGH 0x500e0058u
#define FUN_GPIO_IRQ_ENABLE_MASK (31u<<13)
#define FUN_GPIO_IRQ_NORMAL_ENABLE (1u<<13)
#define FUN_GPIO_IRQ_TYPE_SHIFT 7u
#define FUN_GPIO_IRQ_FIELDS (FUN_GPIO_IRQ_ENABLE_MASK|(7u<<FUN_GPIO_IRQ_TYPE_SHIFT))
#endif

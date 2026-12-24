/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32c5 IRQ facts; no SDK dependency.
 * From ESP-IDF 880a203ae603d08a94d06aa01e0d6761958e5e9e: soc/esp32c5
 * interrupts.h, include/soc/clic_reg.h, register/soc/interrupt_matrix_reg.h,
 * intpri_reg.h and riscv/include/esp_private/interrupt_clic.h. */
#ifndef FUN_RUNTIME_ESP32C5_H
#define FUN_RUNTIME_ESP32C5_H
#define FUN_IRQ_CLIC 1
#define FUN_IRQ_MATRIX 0x60010000u          /* DR_REG_INTERRUPT_CORE0_BASE */
#define FUN_IRQ_SOURCES 84u                 /* ETS_MAX_INTR_SOURCE */
#define FUN_IRQ_SOURCE_STATUS 0x60010150u   /* INT_STATUS_REG_0..2 */
#define FUN_IRQ_CLOCK 0x60010170u           /* CLOCK_GATE */
/* CLIC: CPU interrupt id = external line + 16; 8-bit control with NLBITS 3. */
#define FUN_IRQ_CLIC_BASE 0x20800000u       /* CLIC_INT_CONFIG; +8 INT_THRESH */
#define FUN_IRQ_CLIC_CTRL 0x20801000u       /* CLIC_INT_CTRL_REG(i) = +4*i */
#define FUN_IRQ_CLIC_OFFSET 16u
#define FUN_IRQ_CLIC_NLBITS 3u
#define FUN_IRQ_CLIC_NLBITS_SHIFT 0u          /* CLIC_INT_CONFIG_MNLBITS bits 3:0 */
#define FUN_IRQ_MINTTHRESH 0x347            /* standard CLIC threshold CSR (C5 MP) */
/* Line 6 is never enabled and absorbs disabled routes, as on C6; line 0 is
 * kept free like the INTC/PLIC backends. */
#define FUN_IRQ_DISABLED_LINE 6u
#define FUN_IRQ_RESERVED 0x41u
#define FUN_IRQ_GPIO_SOURCE 31u
#define FUN_IRQ_TIMER_SOURCE 57u            /* TG0_T0 level */
#define FUN_IRQ_SOFTWARE0_SOURCE 23u        /* FROM_CPU_INTR0 */
#define FUN_IRQ_SOFTWARE1_SOURCE 24u
#define FUN_IRQ_SOFTWARE0 0x600c5090u       /* INTPRI_CPU_INTR_FROM_CPU_0 */
#define FUN_IRQ_SOFTWARE1 0x600c5094u
#define FUN_IRQ_IDLE_THRESHOLD 0u
#include "runtime_time_esp32c5.h"
#endif

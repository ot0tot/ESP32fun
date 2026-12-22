/*
 * SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Source-pinned esp32p4 IRQ facts; no SDK dependency.
 * From ESP-IDF c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74 (v5.3.1): soc/esp32p4
 * interrupts.h, interrupt_core0_reg.h, clic_reg.h, hp_system_reg.h, reg_base.h
 * and riscv/include/esp_private/interrupt_clic.h. P4 implements the
 * non-standard CLIC of that release: the threshold is the memory-mapped
 * CLIC_INT_THRESH_REG (level byte in bits 31:24), not the mintthresh CSR. */
#ifndef FUN_RUNTIME_ESP32P4_H
#define FUN_RUNTIME_ESP32P4_H
#define FUN_IRQ_CLIC 1
#define FUN_IRQ_MATRIX 0x500d6000u          /* DR_REG_INTERRUPT_CORE0_BASE */
#define FUN_IRQ_SOURCES 128u                /* ETS_MAX_INTR_SOURCE */
#define FUN_IRQ_SOURCE_STATUS 0x500d6200u   /* INTR_STATUS_REG_0..3 */
#define FUN_IRQ_CLOCK 0x500d6210u           /* CLOCK_GATE */
#define FUN_IRQ_CLIC_BASE 0x20800000u       /* CLIC_INT_CONFIG_REG */
#define FUN_IRQ_CLIC_CTRL 0x20801000u       /* CLIC_INT_CTRL_REG(i) = +4*i */
#define FUN_IRQ_CLIC_OFFSET 16u
#define FUN_IRQ_CLIC_NLBITS 3u
#define FUN_IRQ_CLIC_NLBITS_SHIFT 1u          /* CLIC_INT_CONFIG_NLBITS bits 4:1 */
#define FUN_IRQ_CLIC_THRESHOLD_REG 0x20800008u /* CLIC_INT_THRESH_REG */
#define FUN_IRQ_CLIC_THRESHOLD_SHIFT 24u       /* CLIC_CPU_INT_THRESH_S */
#define FUN_IRQ_DISABLED_LINE 6u
#define FUN_IRQ_RESERVED 0x41u
#define FUN_IRQ_GPIO_SOURCE 74u             /* GPIO_INTR0 (core-0 signal) */
#define FUN_IRQ_TIMER_SOURCE 46u            /* TG0_T0 */
#define FUN_IRQ_SOFTWARE0_SOURCE 79u        /* FROM_CPU_INTR0 */
#define FUN_IRQ_SOFTWARE1_SOURCE 80u
#define FUN_IRQ_SOFTWARE0 0x500e5010u       /* HP_SYSTEM_CPU_INT_FROM_CPU_0_REG */
#define FUN_IRQ_SOFTWARE1 0x500e5014u
#define FUN_IRQ_IDLE_THRESHOLD 0u
#include "runtime_time_esp32p4.h"
#endif

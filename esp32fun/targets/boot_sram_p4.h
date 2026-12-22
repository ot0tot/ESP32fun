/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Pinned P4 internal-SRAM cache synchronization facts. */
#ifndef FUN_BOOT_SRAM_P4_H
#define FUN_BOOT_SRAM_P4_H
#define FUN_SRAM_CTRL 0x3ff10098u
#define FUN_SRAM_MAP 0x3ff1009cu
#define FUN_SRAM_ADDR 0x3ff100a0u
#define FUN_SRAM_SIZE 0x3ff100a4u
#define FUN_SRAM_LOCK 0x3ff10088u
#define FUN_SRAM_OPS 0xfu
#define FUN_SRAM_DONE 0x10u
#define FUN_SRAM_WRITEBACK 0x4u
#define FUN_SRAM_INVALIDATE 0x1u
#define FUN_SRAM_DATA_MAP 0x10u
#define FUN_SRAM_INST_MAP 0x1u
#define FUN_SRAM_BEGIN 0x4ff00000u
#define FUN_SRAM_END 0x4ffc0000u
#define FUN_SRAM_ALIGN 0x80u
#define FUN_SRAM_CORE1_CLK 0x500e6014u
#define FUN_SRAM_CORE1_MASK 0x10u
#define FUN_SRAM_UNCACHED 0x40000000u
#endif

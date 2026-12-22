/*
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2018-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
ESP32 ROM address table
Generated for ROM with MD5sum:
ab8282ae908fe9e7a63fb2a4ac2df013  ../../rom_image/prorom.elf
*/
/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * xtensa/config/core-isa.h -- HAL definitions that are dependent on Xtensa
 *				processor CORE configuration
 *
 *  See <xtensa/config/core.h>, which includes this file, for more details.
 */
/*
 * tie.h -- compile-time HAL definitions dependent on CORE & TIE configuration
 *
 *  NOTE:  This header file is not meant to be included directly.
 */
/* Standalone esp32 core-0 interrupt facts; provenance in irq-xtensa-legacy-registers.json. */
#ifndef FUN_RUNTIME_ESP32_H
#define FUN_RUNTIME_ESP32_H
#define FUN_IRQ_MATRIX 0x3ff00104u
#define FUN_IRQ_SOURCES 0x45u
#define FUN_IRQ_DISABLED_LINE 0x10u
#define FUN_IRQ_SOURCE_STATUS 0x3ff000ecu
#define FUN_IRQ_GPIO_SOURCE 0x16u
#define FUN_IRQ_TIMER_SOURCE 0xeu
#define FUN_IRQ_SOFTWARE0_SOURCE 0x18u
#define FUN_IRQ_SOFTWARE1_SOURCE 0x19u
#define FUN_IRQ_SOFTWARE0 0x3ff000dcu
#define FUN_IRQ_SOFTWARE1 0x3ff000e0u
#define FUN_IRQ_OTHER_CORE_CLOCK 0x3ff00030u
#define FUN_IRQ_ROM_VECTORS 0x40000000u
#define FUN_IRQ_ROM_TABLE 0x3ffe0658u
#define FUN_IRQ_ROM_ENABLED 0x3ffe0650u
#define FUN_IRQ_ROM_VPRI_ENABLED 0x3ffe0654u
#define FUN_IRQ_ROM_SET_HANDLER 0x4000bf34u
#define FUN_IRQ_ROM_OFF 0x4000bfacu
#define FUN_IRQ_ROM_ON 0x4000bf88u
#define FUN_IRQ_LEVEL1_MASK 0x6373fu
#define FUN_IRQ_LEVEL2_MASK 0x380000u
#define FUN_IRQ_LEVEL3_MASK 0x8c00000u
#define FUN_IRQ_EDGE_MASK 0x400400u
#define FUN_IRQ_ROM_ENTRY(line) (FUN_IRQ_ROM_TABLE+8u*(31u-(line)))
#define FUN_IRQ_USABLE (FUN_IRQ_LEVEL1_MASK|FUN_IRQ_LEVEL2_MASK|FUN_IRQ_LEVEL3_MASK)
#define FUN_IRQ_RESERVED (~FUN_IRQ_USABLE)
#include "runtime_time_esp32.h"
#endif

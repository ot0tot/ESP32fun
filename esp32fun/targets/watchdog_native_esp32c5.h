/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2023-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2024-2025 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2019-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Generated checked MWDT facts; no SDK build dependency. */
#if defined(ESP32FUN_ESP32C5)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x1u
#define FUN_WDT_BASES { 0x60008000u, 0x60009000u }
#define FUN_WDT_BUS_CLOCKS { 0x60096054u, 0x60096060u }
#define FUN_WDT_BUS_MASKS { 0x1u, 0x1u }
#define FUN_WDT_RESETS { 0x60096054u, 0x60096060u }
#define FUN_WDT_RESET_MASKS { 0x2u, 0x2u }
#define FUN_WDT_CLOCKS { 0x6009605cu, 0x60096068u }
#define FUN_WDT_CLOCK_MASKS { 0x700000u, 0x700000u }
#define FUN_WDT_CLOCK_VALUES { 0x400000u, 0x400000u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x700000u, 0x700000u }
#define FUN_WDT_CONFIG_MASK 0xffdff000u
#define FUN_WDT_CONFIG_VALUE 0x601fb000u
#define FUN_WDT_UPDATE 0x400000u
#define FUN_WDT_ENABLE 0x80000000u
#define FUN_WDT_FLASHBOOT 0x4000u
#define FUN_WDT_PRESCALE_MASK 0xffff0000u
#define FUN_WDT_PRESCALE_SHIFT 0x10u
#define FUN_WDT_UNLOCK 0x50d83aa1u
#define FUN_WDT_TIMER_BUSY 0x80000400u
#define FUN_WDT_XTAL 0x1u
#define FUN_WDT_T0CONFIG 0x0u
#define FUN_WDT_WDTCONFIG0 0x48u
#define FUN_WDT_WDTCONFIG1 0x4cu
#define FUN_WDT_WDTCONFIG2 0x50u
#define FUN_WDT_WDTCONFIG3 0x54u
#define FUN_WDT_WDTCONFIG4 0x58u
#define FUN_WDT_WDTCONFIG5 0x5cu
#define FUN_WDT_WDTFEED 0x60u
#define FUN_WDT_WDTWPROTECT 0x64u
#define FUN_WDT_INT_ENA_TIMERS 0x70u
#define FUN_WDT_INT_RAW_TIMERS 0x74u
#define FUN_WDT_INT_CLR_TIMERS 0x7cu
#else
#error "Missing MWDT target facts"
#endif

/*
 * SPDX-FileCopyrightText: 2010-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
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
 * SPDX-FileCopyrightText: 2019-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2017-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/** Copyright 2021 Espressif Systems (Shanghai) PTE LTD
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 */
/*
 * SPDX-FileCopyrightText: 2015-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
// Copyright 2017-2021 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
/*
 * SPDX-FileCopyrightText: 2021-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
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
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
/* Generated checked MWDT facts; no SDK build dependency. */
#if defined(ESP32FUN_ESP32)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x2u
#define FUN_WDT_BASES { 0x3ff5f000u, 0x3ff60000u }
#define FUN_WDT_BUS_CLOCKS { 0x3ff000c0u, 0x3ff000c0u }
#define FUN_WDT_BUS_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_RESETS { 0x3ff000c4u, 0x3ff000c4u }
#define FUN_WDT_RESET_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_CLOCKS { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_MASKS { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_VALUES { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x0u, 0x0u }
#define FUN_WDT_CONFIG_MASK 0xffffc000u
#define FUN_WDT_CONFIG_VALUE 0x601f8000u
#define FUN_WDT_UPDATE 0x0u
#define FUN_WDT_ENABLE 0x80000000u
#define FUN_WDT_FLASHBOOT 0x4000u
#define FUN_WDT_PRESCALE_MASK 0xffff0000u
#define FUN_WDT_PRESCALE_SHIFT 0x10u
#define FUN_WDT_UNLOCK 0x50d83aa1u
#define FUN_WDT_TIMER_BUSY 0x80000400u
#define FUN_WDT_XTAL 0x0u
#define FUN_WDT_T0CONFIG 0x0u
#define FUN_WDT_T1CONFIG 0x24u
#define FUN_WDT_WDTCONFIG0 0x48u
#define FUN_WDT_WDTCONFIG1 0x4cu
#define FUN_WDT_WDTCONFIG2 0x50u
#define FUN_WDT_WDTCONFIG3 0x54u
#define FUN_WDT_WDTCONFIG4 0x58u
#define FUN_WDT_WDTCONFIG5 0x5cu
#define FUN_WDT_WDTFEED 0x60u
#define FUN_WDT_WDTWPROTECT 0x64u
#define FUN_WDT_INT_ENA_TIMERS 0x98u
#define FUN_WDT_INT_RAW_TIMERS 0x9cu
#define FUN_WDT_INT_CLR_TIMERS 0xa4u
#elif defined(ESP32FUN_ESP32S2)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x2u
#define FUN_WDT_BASES { 0x3f41f000u, 0x3f420000u }
#define FUN_WDT_BUS_CLOCKS { 0x3f4c0040u, 0x3f4c0040u }
#define FUN_WDT_BUS_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_RESETS { 0x3f4c0048u, 0x3f4c0048u }
#define FUN_WDT_RESET_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_CLOCKS { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_MASKS { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_VALUES { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x0u, 0x0u }
#define FUN_WDT_CONFIG_MASK 0xfffff000u
#define FUN_WDT_CONFIG_VALUE 0x601fb000u
#define FUN_WDT_UPDATE 0x0u
#define FUN_WDT_ENABLE 0x80000000u
#define FUN_WDT_FLASHBOOT 0x4000u
#define FUN_WDT_PRESCALE_MASK 0xffff0000u
#define FUN_WDT_PRESCALE_SHIFT 0x10u
#define FUN_WDT_UNLOCK 0x50d83aa1u
#define FUN_WDT_TIMER_BUSY 0x80000400u
#define FUN_WDT_XTAL 0x0u
#define FUN_WDT_T0CONFIG 0x0u
#define FUN_WDT_T1CONFIG 0x24u
#define FUN_WDT_WDTCONFIG0 0x48u
#define FUN_WDT_WDTCONFIG1 0x4cu
#define FUN_WDT_WDTCONFIG2 0x50u
#define FUN_WDT_WDTCONFIG3 0x54u
#define FUN_WDT_WDTCONFIG4 0x58u
#define FUN_WDT_WDTCONFIG5 0x5cu
#define FUN_WDT_WDTFEED 0x60u
#define FUN_WDT_WDTWPROTECT 0x64u
#define FUN_WDT_INT_ENA_TIMERS 0x98u
#define FUN_WDT_INT_RAW_TIMERS 0x9cu
#define FUN_WDT_INT_CLR_TIMERS 0xa4u
#elif defined(ESP32FUN_ESP32S3)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x2u
#define FUN_WDT_BASES { 0x6001f000u, 0x60020000u }
#define FUN_WDT_BUS_CLOCKS { 0x600c0018u, 0x600c0018u }
#define FUN_WDT_BUS_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_RESETS { 0x600c0020u, 0x600c0020u }
#define FUN_WDT_RESET_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_CLOCKS { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_MASKS { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_VALUES { 0x0u, 0x0u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x0u, 0x0u }
#define FUN_WDT_CONFIG_MASK 0xff9ff000u
#define FUN_WDT_CONFIG_VALUE 0x601fb000u
#define FUN_WDT_UPDATE 0x0u
#define FUN_WDT_ENABLE 0x80000000u
#define FUN_WDT_FLASHBOOT 0x4000u
#define FUN_WDT_PRESCALE_MASK 0xffff0000u
#define FUN_WDT_PRESCALE_SHIFT 0x10u
#define FUN_WDT_UNLOCK 0x50d83aa1u
#define FUN_WDT_TIMER_BUSY 0x80000400u
#define FUN_WDT_XTAL 0x0u
#define FUN_WDT_T0CONFIG 0x0u
#define FUN_WDT_T1CONFIG 0x24u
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
#elif defined(ESP32FUN_ESP32C2)
#define FUN_WDT_GROUPS 0x1u
#define FUN_WDT_TIMERS 0x1u
#define FUN_WDT_BASES { 0x6001f000u }
#define FUN_WDT_BUS_CLOCKS { 0x600c0010u }
#define FUN_WDT_BUS_MASKS { 0x2000u }
#define FUN_WDT_RESETS { 0x600c0018u }
#define FUN_WDT_RESET_MASKS { 0x2000u }
#define FUN_WDT_CLOCKS { 0x6001f0fcu }
#define FUN_WDT_CLOCK_MASKS { 0x20000000u }
#define FUN_WDT_CLOCK_VALUES { 0x20000000u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x20000000u }
#define FUN_WDT_CONFIG_MASK 0xfffff000u
#define FUN_WDT_CONFIG_VALUE 0x603fb000u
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
#elif defined(ESP32FUN_ESP32C3)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x1u
#define FUN_WDT_BASES { 0x6001f000u, 0x60020000u }
#define FUN_WDT_BUS_CLOCKS { 0x600c0010u, 0x600c0010u }
#define FUN_WDT_BUS_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_RESETS { 0x600c0018u, 0x600c0018u }
#define FUN_WDT_RESET_MASKS { 0x2000u, 0x8000u }
#define FUN_WDT_CLOCKS { 0x6001f0fcu, 0x600200fcu }
#define FUN_WDT_CLOCK_MASKS { 0x20000000u, 0x20000000u }
#define FUN_WDT_CLOCK_VALUES { 0x20000000u, 0x20000000u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x20000000u, 0x20000000u }
#define FUN_WDT_CONFIG_MASK 0xfffff000u
#define FUN_WDT_CONFIG_VALUE 0x603fb000u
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
#elif defined(ESP32FUN_ESP32C6)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x1u
#define FUN_WDT_BASES { 0x60008000u, 0x60009000u }
#define FUN_WDT_BUS_CLOCKS { 0x6009603cu, 0x60096048u }
#define FUN_WDT_BUS_MASKS { 0x1u, 0x1u }
#define FUN_WDT_RESETS { 0x6009603cu, 0x60096048u }
#define FUN_WDT_RESET_MASKS { 0x2u, 0x2u }
#define FUN_WDT_CLOCKS { 0x60096044u, 0x60096050u }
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
#elif defined(ESP32FUN_ESP32H2)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x1u
#define FUN_WDT_BASES { 0x60009000u, 0x6000a000u }
#define FUN_WDT_BUS_CLOCKS { 0x60096044u, 0x60096050u }
#define FUN_WDT_BUS_MASKS { 0x1u, 0x1u }
#define FUN_WDT_RESETS { 0x60096044u, 0x60096050u }
#define FUN_WDT_RESET_MASKS { 0x2u, 0x2u }
#define FUN_WDT_CLOCKS { 0x6009604cu, 0x60096058u }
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
#elif defined(ESP32FUN_ESP32P4)
#define FUN_WDT_GROUPS 0x2u
#define FUN_WDT_TIMERS 0x2u
#define FUN_WDT_BASES { 0x500c2000u, 0x500c3000u }
#define FUN_WDT_BUS_CLOCKS { 0x500e601cu, 0x500e601cu }
#define FUN_WDT_BUS_MASKS { 0x200000u, 0x400000u }
#define FUN_WDT_RESETS { 0x500e60c0u, 0x500e60c0u }
#define FUN_WDT_RESET_MASKS { 0x40u, 0x80u }
#define FUN_WDT_CLOCKS { 0x500e6094u, 0x500e6098u }
#define FUN_WDT_CLOCK_MASKS { 0x70000000u, 0x1c000000u }
#define FUN_WDT_CLOCK_VALUES { 0x40000000u, 0x10000000u }
#define FUN_WDT_CLOCK_WRITE_MASKS { 0x0u, 0x0u }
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
#define FUN_WDT_T1CONFIG 0x24u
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

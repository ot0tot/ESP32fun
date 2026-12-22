/*
 * SPDX-FileCopyrightText: 2015-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * SPDX-FileCopyrightText: 2021-2022 Espressif Systems (Shanghai) CO LTD
 *
 *  SPDX-License-Identifier: Apache-2.0
 */
// Copyright 2020 Espressif Systems (Shanghai) PTE LTD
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
 * SPDX-FileCopyrightText: 2020-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* ROM function interface esp32c3.rom.ld for esp32c3
 *
 *
 * Generated from ./interface-esp32c3.yml md5sum 93b28a9e1fe42d212018eb4336849208
 *
 * Compatible with ROM where ECO version equal or greater to 0.
 *
 * THIS FILE WAS AUTOMATICALLY GENERATED. DO NOT EDIT.
 */
/* Referenced notices above include the generated ROM map preamble. This
 * hand-written adapter is not generated. Full licenses: ../licenses/. */
/* SPDX-License-Identifier: MIT */
/* C3 sleep's scoped analog-transport setup. Pinned SDK enable/gate/ADC facts
 * and preserved notices are recorded in docs/upstream-files.json. The two
 * private-master BUSY bits are observed C3 ROM-protocol fields. They provide a
 * best-effort veto, not an
 * ownership registry or proof that an unregistered RF/ADC client is quiescent.
 *
 * Main context, IRQs already masked, exclusive/quiescent analog clients.
 * ROM read/write waits are UNBOUNDED. MMIO setup/readback does not prove bus
 * liveness. A stalled ROM call requires a reset before resources can be reclaimed.
 */
#ifndef FUN_SLEEP_C3_TRANSPORT_H
#define FUN_SLEEP_C3_TRANSPORT_H
#include "fun_runtime.h"
#if !defined(ESP32FUN_ESP32C3) && !defined(FUN_SLEEP_HOST_MODEL)
#error "Sleep analog transport is scoped to ESP32-C3"
#endif
#ifndef FUN_SLEEP_TRANSPORT_READ
#ifdef FUN_SLEEP_READ
#define FUN_SLEEP_TRANSPORT_READ(a) FUN_SLEEP_READ(a)
#define FUN_SLEEP_TRANSPORT_WRITE(a, v) FUN_SLEEP_WRITE(a, v)
#else
#define FUN_SLEEP_TRANSPORT_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_SLEEP_TRANSPORT_WRITE(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (v))
#endif
#endif
#ifndef FUN_SLEEP_TRANSPORT_BARRIER
#ifdef FUN_SLEEP_BARRIER
#define FUN_SLEEP_TRANSPORT_BARRIER() FUN_SLEEP_BARRIER()
#else
#define FUN_SLEEP_TRANSPORT_BARRIER() __asm__ volatile ("fence iorw,iorw" ::: "memory")
#endif
#endif
#define FUN_SLEEP_C3_BUS_COMMAND0 0x6000e000u
#define FUN_SLEEP_C3_BUS_COMMAND1 0x6000e004u
#define FUN_SLEEP_C3_BUS_BUSY (1u << 25)
#define FUN_SLEEP_C3_BUS_CONFIG 0x6000e044u
#define FUN_SLEEP_C3_BUS_CONFIG2 0x6000e048u
#define FUN_SLEEP_C3_BUS_WIFI_CLOCK 0x60026014u
#define FUN_SLEEP_C3_BUS_RTC_ANALOG 0x60008034u
#define FUN_SLEEP_C3_BUS_ADC_CLOCK 0x600c0010u
#define FUN_SLEEP_C3_BUS_ADC_RESET 0x600c0018u
#define FUN_SLEEP_C3_BUS_ADC_CTRL 0x60040000u
#define FUN_SLEEP_C3_BUS_ADC_CTRL2 0x60040004u
#define FUN_SLEEP_C3_BUS_ADC_DMA 0x60040050u

typedef struct {
    uint32_t config, config2, wifi_clock, rtc_analog;
    unsigned opened;
} fun_sleep_c3_transport;

/* A raw observed veto only. Never enable/reset ADC merely to identify an owner.
 * A stopped/gated controller and an unregistered service can remain invisible. */
static inline int fun_sleep_c3_transport_observed_busy(void)
{
    if ((FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_COMMAND0) |
         FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_COMMAND1)) & FUN_SLEEP_C3_BUS_BUSY) return FUN_RUNTIME_BUSY;
    if (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_ADC_RESET) & (1u << 28)) return FUN_RUNTIME_BUSY;
    if (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_ADC_CLOCK) & (1u << 28)) {
        if ((FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_ADC_CTRL) & (1u << 1)) ||
            (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_ADC_CTRL2) & (1u << 24)) ||
            (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_ADC_DMA) & (1u << 31))) return FUN_RUNTIME_BUSY;
    }
    return FUN_RUNTIME_OK;
}
/* On late observed activity leave clock/power on rather than cutting an
 * outstanding transaction off. opened stays set; only retry close once every
 * client is quiescent, or reset the board. This is not a rollback guarantee. */
static inline int fun_sleep_c3_transport_close(fun_sleep_c3_transport *bus)
{
    if (!bus) return FUN_RUNTIME_INVALID;
    if (!bus->opened) return FUN_RUNTIME_OK;
    int result = fun_sleep_c3_transport_observed_busy();
    if (result) return result;
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_CONFIG, bus->config);
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_CONFIG2, bus->config2);
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_RTC_ANALOG,
        (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_RTC_ANALOG) & ~(1u << 22)) | (bus->rtc_analog & (1u << 22)));
    FUN_SLEEP_TRANSPORT_BARRIER();
    if (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_CONFIG) != bus->config ||
        FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_CONFIG2) != bus->config2 ||
        ((FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_RTC_ANALOG) ^ bus->rtc_analog) & (1u << 22))) return FUN_RUNTIME_STATE;
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_WIFI_CLOCK,
        (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_WIFI_CLOCK) & ~(1u << 5)) | (bus->wifi_clock & (1u << 5)));
    FUN_SLEEP_TRANSPORT_BARRIER();
    if ((FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_WIFI_CLOCK) ^ bus->wifi_clock) & (1u << 5)) return FUN_RUNTIME_STATE;
    bus->opened = 0;
    return FUN_RUNTIME_OK;
}
static inline int fun_sleep_c3_transport_open(fun_sleep_c3_transport *bus)
{
    if (!bus) return FUN_RUNTIME_INVALID;
    if (bus->opened) return FUN_RUNTIME_BUSY;
    int result = fun_sleep_c3_transport_observed_busy();
    if (result) return result;
    bus->config = FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_CONFIG);
    bus->config2 = FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_CONFIG2);
    bus->wifi_clock = FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_WIFI_CLOCK);
    bus->rtc_analog = FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_RTC_ANALOG);
    bus->opened = 1;
    /* SDK regi2c_saradc_enable plus the explicit modem I2C clock and RTC SAR
     * I2C power used by the existing ADC setup. Do not pulse/reset SAR ADC. */
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_WIFI_CLOCK, bus->wifi_clock | (1u << 5));
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_CONFIG, bus->config & ~(1u << 18));
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_CONFIG2, bus->config2 | (1u << 16));
    FUN_SLEEP_TRANSPORT_WRITE(FUN_SLEEP_C3_BUS_RTC_ANALOG, bus->rtc_analog | (1u << 22));
    FUN_SLEEP_TRANSPORT_BARRIER();
    if (!(FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_WIFI_CLOCK) & (1u << 5)) ||
        (FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_CONFIG) & (1u << 18)) ||
        !(FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_CONFIG2) & (1u << 16)) ||
        !(FUN_SLEEP_TRANSPORT_READ(FUN_SLEEP_C3_BUS_RTC_ANALOG) & (1u << 22))) result = FUN_RUNTIME_STATE;
    if (!result) result = fun_sleep_c3_transport_observed_busy();
    if (result) {
        int closed = fun_sleep_c3_transport_close(bus);
        if (closed) return closed;
    }
    return result;
}

#ifndef FUN_SLEEP_ANALOG_READ
static inline uint8_t fun_sleep_c3_analog_read(uint8_t reg)
{
    typedef uint8_t (*read_reg)(uint8_t, uint8_t, uint8_t);
    return ((read_reg)(uintptr_t)0x40001954u)(0x6d, 0, reg);
}
static inline void fun_sleep_c3_analog_write(uint8_t reg, uint8_t value)
{
    typedef void (*write_mask)(uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t);
    ((write_mask)(uintptr_t)0x40001960u)(0x6d, 0, reg, 4, 0, value & 31u);
}
#define FUN_SLEEP_ANALOG_READ(reg) fun_sleep_c3_analog_read(reg)
#define FUN_SLEEP_ANALOG_WRITE(reg, value) fun_sleep_c3_analog_write(reg, value)
#endif
#endif

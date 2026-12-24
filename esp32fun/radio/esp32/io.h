/* SPDX-License-Identifier: MIT */
#ifndef ESP32_RADIO_IO_H
#define ESP32_RADIO_IO_H
#include <stdint.h>
#ifndef ESP32FUN_ESP32
#error "Original ESP32 register map required"
#endif
#ifndef ESP32_RADIO_READ
#define ESP32_RADIO_READ(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
#ifndef ESP32_RADIO_WRITE
#define ESP32_RADIO_WRITE(address, value) do { \
    *(volatile uint32_t *)(uintptr_t)(address) = (value); \
    __asm__ volatile ("memw" ::: "memory"); \
} while (0)
#endif
#ifndef ESP32_RADIO_DELAY
extern void Delay_Us(uint32_t);
#define ESP32_RADIO_DELAY(us) Delay_Us(us)
#endif
#ifndef ESP32_RADIO_FENCE
#ifdef __XTENSA__
#define ESP32_RADIO_FENCE() __asm__ volatile ("memw" ::: "memory")
#else
#define ESP32_RADIO_FENCE() __asm__ volatile ("" ::: "memory")
#endif
#endif
static inline void esp32_radio_update(uint32_t address, uint32_t mask, uint32_t value)
{
    ESP32_RADIO_WRITE(address, (ESP32_RADIO_READ(address) & ~mask) | (value & mask));
}
static inline int esp32_radio_wait_clear(uint32_t address, uint32_t mask, unsigned *polls)
{
    while (*polls) {
        --*polls;
        if (!(ESP32_RADIO_READ(address) & mask)) return 0;
    }
    return -1;
}
#endif

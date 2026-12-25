/* SPDX-License-Identifier: MIT */
/* Original register-protocol implementation. S3 routing is recovered from
 * ram_get_i2c_hostid in the pinned libphy archive, not from the stale public
 * host constant. S2 preserves its documented host1 and current routing.
 * The source engine makes no ROM calls. Single-owner/excluded-interrupt use.
 * Timeout leaves the active bus enabled: reset/recover before another user.
 */
#ifndef FUN_XTENSA_ANALOG_H
#define FUN_XTENSA_ANALOG_H
#include <stdint.h>
#if defined(ESP32FUN_ESP32S3)
#define FX_ANALOG_HOST 0u
#define FX_ANALOG_ROUTE 0x0001fe00u
#elif defined(ESP32FUN_ESP32S2)
#define FX_ANALOG_HOST 1u
#else
#error "Choose the S2 or S3 analog-controller profile"
#endif
#ifndef FXA_READ
#define FXA_READ(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
#ifndef FXA_WRITE
#define FXA_WRITE(address, value) do { \
    *(volatile uint32_t *)(uintptr_t)(address) = (value); \
    __asm__ volatile ("memw" ::: "memory"); \
} while (0)
#endif
#define FXA_COMMAND (0x6000e000u + 4u * FX_ANALOG_HOST)
#define FXA_CONFIG 0x6000e044u
#define FXA_CONFIG2 0x6000e048u
#define FXA_BUSY (1u << 25)
static inline int fun_xtensa_analog_idle_at(uintptr_t address, unsigned *budget)
{
    while (*budget) {
        --*budget;
        if (!(FXA_READ(address) & FXA_BUSY)) return 0;
    }
    return -1;
}
static inline int fun_xtensa_analog_transaction(uint8_t block, uint8_t reg, uint8_t *value,
                                               int write, unsigned budget)
{
#ifdef ESP32FUN_ESP32S3
    if (!value || (write != 0 && write != 1) || budget < 3u) return -2;
#else
    if (!value || (write != 0 && write != 1) || budget < 2u) return -2;
#endif
#ifdef ESP32FUN_ESP32S3
    /* Captured independently on the S3 from its published ROM mask getter.
     * Block0x6c has no enable mask and is deliberately rejected. */
    static const uint32_t read_masks[13] = {
        0x400000u, 0x800u, 0x200u, 0x100u, 0x10000u, 0x20000u, 0x400u,
        0x8000u, 0x40000u, 0x2000u, 0x1000u, 0, 0x4000u
    };
    if (block < 0x61u || block > 0x6du || !read_masks[block-0x61u]) return -2;
    unsigned index = (uint8_t)(block-98u);
    unsigned host = index <= 9u && ((1u << index) & 0x227u) ? 1u : 0u;
    uintptr_t address = 0x6000e000u + 4u*host;
    uint32_t mask = read_masks[block-0x61u];
#else
    /* S2 has only BBPLL's host/mask facts established in this implementation. */
    if (block != 0x66u) return -2;
    uintptr_t address = FXA_COMMAND;
    uint32_t mask = 1u << 17;
#endif
#ifdef ESP32FUN_ESP32S3
    /* Routing is shared by both masters; wait on both before changing it. */
    if (fun_xtensa_analog_idle_at(0x6000e000u, &budget) ||
        fun_xtensa_analog_idle_at(0x6000e004u, &budget)) return -1;
#else
    if (fun_xtensa_analog_idle_at(address, &budget)) return -1;
#endif
    if (!budget) return -1;
    uint32_t saved = FXA_READ(FXA_CONFIG), saved2 = FXA_READ(FXA_CONFIG2);
#ifdef FX_ANALOG_ROUTE
    FXA_WRITE(FXA_CONFIG2, (saved2 & 0xfffe000fu) | FX_ANALOG_ROUTE);
#endif
    FXA_WRITE(FXA_CONFIG, ~mask);
    uint32_t command = 0x04000000u | block | ((uint32_t)reg << 8);
    if (write) command |= 0x01000000u | ((uint32_t)*value << 16);
    FXA_WRITE(address, command);
    int result = fun_xtensa_analog_idle_at(address, &budget);
    if (!result && !write) *value = (uint8_t)(FXA_READ(address) >> 16);
    if (!result) {
        FXA_WRITE(FXA_CONFIG, saved);
        FXA_WRITE(FXA_CONFIG2, saved2);
    }
    return result;
}
static inline int fun_xtensa_bbpll_read(uint8_t reg, uint8_t *value, unsigned budget)
{
    if (reg > 7u) return -2;
    return fun_xtensa_analog_transaction(0x66u, reg, value, 0, budget);
}
static inline int fun_xtensa_bbpll_write(uint8_t reg, uint8_t value, unsigned budget)
{
    if (reg > 7u) return -2;
    return fun_xtensa_analog_transaction(0x66u, reg, &value, 1, budget);
}
static inline int fun_xtensa_analog_read(uint8_t block, uint8_t reg, uint8_t *value, unsigned budget)
{
    return fun_xtensa_analog_transaction(block, reg, value, 0, budget);
}
static inline int fun_xtensa_analog_write(uint8_t block, uint8_t reg, uint8_t value, unsigned budget)
{
    return fun_xtensa_analog_transaction(block, reg, &value, 1, budget);
}
static inline int fun_xtensa_analog_update(uint8_t block, uint8_t reg, unsigned msb,
                                          unsigned lsb, uint8_t value, unsigned budget)
{
    if (msb > 7u || lsb > msb || value > ((1u << (msb-lsb+1u))-1u)) return -2;
    uint8_t old;
    int result = fun_xtensa_analog_read(block, reg, &old, budget);
    if (result) return result;
    unsigned mask = ((1u << (msb-lsb+1u))-1u) << lsb;
    uint8_t next = (uint8_t)((old & ~mask) | ((unsigned)value << lsb));
    return fun_xtensa_analog_write(block, reg, next, budget);
}
#ifdef ESP32FUN_ESP32S3
/* Self-calibration completion for the existing BBPLL setting. This is not RF
 * PLL, channel or IQ calibration. Caller must confirm CPU/USB clock ownership
 * before using it: the PLL is shared with CPU/peripheral clock domains. */
static inline int fun_xtensa_bbpll_self_cal(unsigned budget)
{
    if (!budget) return -2;
    const uintptr_t control = 0x6000e040u;
    uint32_t saved = FXA_READ(control);
    FXA_WRITE(control, (saved & ~4u) | 8u);
    int result = -1;
    while (budget--) {
        if (FXA_READ(control) & (1u << 24)) { result = 0; break; }
    }
    /* Stop the calibration even when completion did not arrive. */
    FXA_WRITE(control, (FXA_READ(control) & ~8u) | 4u);
    return result;
}
#endif
#endif

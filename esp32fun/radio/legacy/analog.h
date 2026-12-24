/* SPDX-License-Identifier: MIT */
/* C3 internal analog bus. Numeric protocol facts are scoped to the observed
 * v0.4 ROM and pinned C3 PHY archive; no ROM routine or radio archive is called.
 * ROM-default routing and the PHY RAM-workaround routing are distinct profiles.
 * This single-owner interface requires modem clocks and excludes IRQ bus users.
 */
#ifndef FUN_LEGACY_C3_ANALOG_H
#define FUN_LEGACY_C3_ANALOG_H
#include <stdint.h>
#ifndef LEGACY_READ
#define LEGACY_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif
#ifndef LEGACY_WRITE
#define LEGACY_WRITE(a, v) do { *(volatile uint32_t *)(uintptr_t)(a) = (v); \
    __asm__ volatile ("fence iorw, iorw" ::: "memory"); } while (0)
#endif

enum { LEGACY_BUS_TIMEOUT = -1, LEGACY_BUS_ARGUMENT = -2 };
enum { LEGACY_ROUTE_ROM, LEGACY_ROUTE_PHY };
#define LEGACY_ANALOG_BASE 0x6000e000u
#define LEGACY_ANALOG_CONFIG 0x6000e044u
#define LEGACY_ANALOG_CONFIG2 0x6000e048u
#define LEGACY_ANALOG_BUSY (1u << 25)

static inline uint32_t legacy_c3_read_mask(unsigned block)
{
    static const uint32_t masks[13] = {
        0x400000u, 0x800u, 0x200u, 0x100u, 0x10000u, 0x20000u, 0x400u,
        0x8000u, 0x40000u, 0x2000u, 0x1000u, 0, 0x4000u
    };
    return block >= 0x61u && block <= 0x6du ? masks[block-0x61u] : 0;
}

static inline unsigned legacy_c3_host(unsigned block, unsigned route)
{
    if (route == LEGACY_ROUTE_ROM) return block >= 98u && block <= 100u;
    return block >= 98u && block <= 107u && ((1u << (block-98u)) & 0x227u);
}

static inline int legacy_c3_wait(uint32_t command_reg, unsigned *budget)
{
    while (*budget) {
        --*budget;
        if (!(LEGACY_READ(command_reg) & LEGACY_ANALOG_BUSY)) return 0;
    }
    return LEGACY_BUS_TIMEOUT;
}

static inline int legacy_c3_transfer(unsigned route, unsigned block, unsigned reg,
                                      uint8_t *value, unsigned write, unsigned budget)
{
    uint32_t enable = legacy_c3_read_mask(block);
    if (!value || !enable || reg > 255u || write > 1u || route > LEGACY_ROUTE_PHY || budget < 3u)
        return LEGACY_BUS_ARGUMENT;
    /* Routing is shared by both masters. Do not change it while either master
     * has an outstanding transaction, even when this request uses the other. */
    if (legacy_c3_wait(LEGACY_ANALOG_BASE, &budget) ||
        legacy_c3_wait(LEGACY_ANALOG_BASE+4u, &budget)) return LEGACY_BUS_TIMEOUT;
    uint32_t saved = LEGACY_READ(LEGACY_ANALOG_CONFIG);
    uint32_t saved2 = LEGACY_READ(LEGACY_ANALOG_CONFIG2);
    unsigned host = legacy_c3_host(block, route) != 0;
    uint32_t port = LEGACY_ANALOG_BASE + 4u*host;
    uint32_t routing = route == LEGACY_ROUTE_PHY ? 0x1fe00u : 0x1ff40u;
    LEGACY_WRITE(LEGACY_ANALOG_CONFIG2, (saved2 & 0xfffe000fu) | routing);
    LEGACY_WRITE(LEGACY_ANALOG_CONFIG, ~enable);
    uint32_t command = 0x04000000u | (reg << 8) | block;
    if (write) command |= 0x01000000u | (uint32_t)*value << 16;
    LEGACY_WRITE(port, command);
    int result = legacy_c3_wait(port, &budget);
    if (!result && !write) *value = (uint8_t)(LEGACY_READ(port) >> 16);
    if (!result) {
        LEGACY_WRITE(LEGACY_ANALOG_CONFIG, saved);
        LEGACY_WRITE(LEGACY_ANALOG_CONFIG2, saved2);
    }
    /* On timeout, keep block power/routing intact until caller recovery. */
    return result;
}

static inline int legacy_c3_read(unsigned route, unsigned block, unsigned reg, uint8_t *value)
{
    return legacy_c3_transfer(route, block, reg, value, 0, 10000u);
}

static inline int legacy_c3_write(unsigned route, unsigned block, unsigned reg, uint8_t value)
{
    return legacy_c3_transfer(route, block, reg, &value, 1, 10000u);
}

static inline int legacy_c3_mask_write(unsigned block, unsigned reg,
                                       unsigned msb, unsigned lsb, unsigned value)
{
    if (lsb > msb || msb > 7u || value >= (1u << (msb-lsb+1u))) return LEGACY_BUS_ARGUMENT;
    uint8_t byte = 0;
    int result = legacy_c3_read(LEGACY_ROUTE_PHY, block, reg, &byte);
    if (result) return result;
    unsigned mask = ((1u << (msb-lsb+1u))-1u) << lsb;
    byte = (uint8_t)((byte & ~mask) | value << lsb);
    return legacy_c3_write(LEGACY_ROUTE_PHY, block, reg, byte);
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Original Espressif PHY library notice:
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 *
 * These binary libraries are provided under the same license as the parent
 * esp-idf project - the Apache License 2.0 as provided in the file LICENSE.
 * (The license text refers to this as "Object" form.)
 *
 * Adaptation: source implementation of the recovered analog command protocol,
 * routing and mask data. Adds explicit reference profiles, shared polling
 * budgets, preserved control registers and failure poisoning. No vendor
 * archive or ROM function is called. See docs/radio-sources.json for archive/object hashes.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_MODERN_PHY_ANALOG_H
#define FUN_MODERN_PHY_ANALOG_H
#include <stdint.h>
#include <stddef.h>

#ifndef FUN_MODERN_READ32
#define FUN_MODERN_READ32(address) (*(volatile uint32_t *)(uintptr_t)(address))
#endif
#ifndef FUN_MODERN_WRITE32
#define FUN_MODERN_WRITE32(address, value) do { \
    *(volatile uint32_t *)(uintptr_t)(address) = (value); \
    __asm__ volatile ("fence iorw, iorw" ::: "memory"); \
} while (0)
#endif

#define FUN_MODERN_BUSY (1u << 25)
#define FUN_MODERN_TIMEOUT (-1)
#define FUN_MODERN_INVALID (-2)
#define FUN_MODERN_RECOVERY_REQUIRED (-3)

enum fun_modern_phy_profile {
    /* Library version and ROM revision are not interchangeable. */
    FUN_MODERN_C5_CRATE_030 = 0,
    FUN_MODERN_C5_ROM_ECO2 = 1,
    FUN_MODERN_C6 = 2,
    FUN_MODERN_H2 = 3
};

typedef struct {
    uintptr_t base;
    uint32_t host_mask, host_bits;
    const uint16_t *read_masks;
    uint16_t host_bitmap;
    uint8_t host_first, host_count, blocks, read_shift, remap_62;
} fun_modern_phy_layout;

/* These are distinct analog domains from CPU BBPLL control. In particular,
 * C5's logical0x62/master0 remaps to physical0x65 and must not be conflated
 * with logical0x65/master1. Caller-supplied host IDs are intentionally absent. */
static const uint16_t fun_modern_c5_prod_masks[15] = {
    0x0040,0x0000,0x0004,0x0000,0x0400,0x0020,0x0001,0x0008,
    0x0080,0x0010,0x0002,0x0800,0x0100,0x0200,0x1000
};
static const uint16_t fun_modern_c5_legacy_masks[15] = {
    0x0040,0x0008,0x0004,0x0000,0x0400,0x0020,0x0001,0x0000,
    0x0080,0x0010,0x0002,0x0800,0x0100,0x0200,0x1000
};
static const uint16_t fun_modern_c6_h2_masks[13] = {
    0x0100,0x0020,0x0010,0x0000,0x0000,0x0080,0x0004,
    0x0000,0x0200,0x0040,0x0008,0x0000,0x0400
};
static const fun_modern_phy_layout fun_modern_phy_layouts[4] = {
    {0x600af800u,0xfffe000fu,0x00019c10u,fun_modern_c5_prod_masks,0x09adu,99,12,15,2,1},
    {0x600af800u,0xfffe000fu,0x0001de10u,fun_modern_c5_legacy_masks,0x1303u,98,13,15,2,1},
    {0x600af800u,0xffffe00fu,0x00001f00u,fun_modern_c6_h2_masks,0x0223u,98,10,13,0,0},
    {0x600ad800u,0xffffe00fu,0x00001f00u,fun_modern_c6_h2_masks,0x0223u,98,10,13,0,0}
};

typedef struct {
    const fun_modern_phy_layout *layout;
    uint32_t saved_mask, saved_host;
    uint8_t poisoned, controls_saved;
} fun_modern_phy_bus;

static inline int fun_modern_phy_bus_init(fun_modern_phy_bus *bus, unsigned profile)
{
    if (!bus || profile >= 4u) return FUN_MODERN_INVALID;
    bus->layout = &fun_modern_phy_layouts[profile];
    bus->poisoned = bus->controls_saved = 0;
    return 0;
}

static inline int fun_modern_phy_route(const fun_modern_phy_layout *layout,
                                      unsigned block, unsigned *master, unsigned *slave,
                                      uint32_t *read_mask)
{
    if (!layout || !master || !slave || !read_mask || block < 0x61u ||
        block >= 0x61u + layout->blocks) return FUN_MODERN_INVALID;
    unsigned index = block - layout->host_first;
    *master = index < layout->host_count ? (layout->host_bitmap >> index) & 1u : 0;
    *slave = layout->remap_62 && block == 0x62u ? 0x65u : block;
    *read_mask = (uint32_t)layout->read_masks[block-0x61u] << layout->read_shift;
    return 0;
}

static inline int fun_modern_phy_wait(uintptr_t command, unsigned *budget)
{
    while (*budget) {
        --*budget;
        if (!(FUN_MODERN_READ32(command) & FUN_MODERN_BUSY)) return 0;
    }
    return FUN_MODERN_TIMEOUT;
}

static inline int fun_modern_phy_transact(fun_modern_phy_bus *bus, unsigned block,
                                         unsigned reg, uint8_t *value, int write,
                                         unsigned *budget)
{
    unsigned master, slave;
    uint32_t read_mask;
    if (!bus || !bus->layout || !value || !budget || reg > 255u ||
        (write != 0 && write != 1) ||
        fun_modern_phy_route(bus->layout, block, &master, &slave, &read_mask))
        return FUN_MODERN_INVALID;
    if (bus->poisoned) return FUN_MODERN_RECOVERY_REQUIRED;
    const fun_modern_phy_layout *layout = bus->layout;
    /* Host selection and enable masks are shared by the two masters. Wait
     * for both before touching those controls, under one caller-owned budget. */
    if (fun_modern_phy_wait(layout->base, budget) ||
        fun_modern_phy_wait(layout->base+4u, budget)) {
        bus->poisoned = 1;
        return FUN_MODERN_TIMEOUT;
    }
    bus->saved_mask = FUN_MODERN_READ32(layout->base+0x1cu);
    bus->saved_host = FUN_MODERN_READ32(layout->base+0x20u);
    bus->controls_saved = 1;
    FUN_MODERN_WRITE32(layout->base+0x20u,
        (bus->saved_host & layout->host_mask) | layout->host_bits);
    FUN_MODERN_WRITE32(layout->base+0x1cu, ~read_mask);
    uintptr_t command_reg = layout->base + 4u*master;
    uint32_t command = 0x04000000u | ((uint32_t)reg << 8) | slave;
    if (write) command |= 0x01000000u | ((uint32_t)*value << 16);
    FUN_MODERN_WRITE32(command_reg, command);
    if (fun_modern_phy_wait(command_reg, budget)) {
        /* Keep the selected analog block powered while completion is unknown.
         * No further transaction is accepted until explicit idle recovery. */
        bus->poisoned = 1;
        return FUN_MODERN_TIMEOUT;
    }
    if (!write) *value = (uint8_t)(FUN_MODERN_READ32(command_reg) >> 16);
    FUN_MODERN_WRITE32(layout->base+0x1cu, bus->saved_mask);
    FUN_MODERN_WRITE32(layout->base+0x20u, bus->saved_host);
    bus->controls_saved = 0;
    return 0;
}

static inline int fun_modern_phy_read(fun_modern_phy_bus *bus, unsigned block,
                                     unsigned reg, uint8_t *value, unsigned budget)
{
    return fun_modern_phy_transact(bus, block, reg, value, 0, &budget);
}

static inline int fun_modern_phy_write(fun_modern_phy_bus *bus, unsigned block,
                                      unsigned reg, uint8_t value, unsigned budget)
{
    return fun_modern_phy_transact(bus, block, reg, &value, 1, &budget);
}

static inline int fun_modern_phy_write_field(fun_modern_phy_bus *bus, unsigned block,
                                            unsigned reg, unsigned msb, unsigned lsb,
                                            unsigned value, unsigned budget)
{
    if (msb > 7u || lsb > msb || value >= (1u << (msb-lsb+1u))) return FUN_MODERN_INVALID;
    uint8_t byte = 0;
    int result = fun_modern_phy_transact(bus, block, reg, &byte, 0, &budget);
    if (result) return result;
    unsigned mask = ((1u << (msb-lsb+1u))-1u) << lsb;
    byte = (uint8_t)(((unsigned)byte & ~mask) | (value << lsb));
    return fun_modern_phy_transact(bus, block, reg, &byte, 1, &budget);
}

static inline int fun_modern_phy_recover_idle(fun_modern_phy_bus *bus, unsigned budget)
{
    if (!bus || !bus->layout) return FUN_MODERN_INVALID;
    if (fun_modern_phy_wait(bus->layout->base, &budget) ||
        fun_modern_phy_wait(bus->layout->base+4u, &budget)) return FUN_MODERN_TIMEOUT;
    if (bus->controls_saved) {
        FUN_MODERN_WRITE32(bus->layout->base+0x1cu, bus->saved_mask);
        FUN_MODERN_WRITE32(bus->layout->base+0x20u, bus->saved_host);
        bus->controls_saved = 0;
    }
    bus->poisoned = 0;
    return 0;
}

/* C5 RF SDM coordinate only. This does not select the RF band, initialize a
 * VCO, calibrate a channel, prove a tuning range, or start transmission. */
static inline int fun_modern_c5_pll_word(unsigned mhz, unsigned xtal_mhz,
                                       int offset_khz, uint32_t *word)
{
    if (!word || !mhz || mhz > 8191u ||
        (xtal_mhz != 26u && xtal_mhz != 32u && xtal_mhz != 40u && xtal_mhz != 48u) ||
        offset_khz < -8191 || offset_khz > 8191) return FUN_MODERN_INVALID;
    int64_t offset = (int64_t)offset_khz * 262144 / 1000;
    int64_t coord_signed = (int64_t)mhz * 262144 + offset;
    if (coord_signed <= 0 || coord_signed > 0xffffffffll) return FUN_MODERN_INVALID;
    uint64_t coordinate = (uint64_t)coord_signed;
    uint64_t divided = mhz <= 4000u ? coordinate * 3u / xtal_mhz :
                         (coordinate * 4u / 3u) / xtal_mhz;
    if (divided < 0x01000000ull || (divided - 0x01000000ull) > 0xffffffffull)
        return FUN_MODERN_INVALID;
    *word = (uint32_t)(divided - 0x01000000ull);
    return 0;
}

static inline int fun_modern_c5_write_sdm(fun_modern_phy_bus *bus, uint32_t word,
                                         unsigned budget)
{
    if (!bus || bus->layout != &fun_modern_phy_layouts[FUN_MODERN_C5_CRATE_030])
        return FUN_MODERN_INVALID;
    uint8_t control;
    int result = fun_modern_phy_transact(bus, 0x63u, 0, &control, 0, &budget);
    if (result) return result;
    control &= (uint8_t)~8u;
    result = fun_modern_phy_transact(bus, 0x63u, 0, &control, 1, &budget);
    if (result) return result;
    for (unsigned reg = 2; reg <= 5; ++reg) {
        uint8_t byte = (uint8_t)(word >> (8u*(5u-reg)));
        result = fun_modern_phy_transact(bus, 0x63u, reg, &byte, 1, &budget);
        if (result) return result;
    }
    control |= 8u;
    return fun_modern_phy_transact(bus, 0x63u, 0, &control, 1, &budget);
}
#endif

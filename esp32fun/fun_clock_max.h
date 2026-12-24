/* SPDX-License-Identifier: MIT
 * Unified opt-in high-speed CPU clock switcher with save/restore for
 * ESP32-C3 (80/160 MHz), ESP32-S3 (80/160/240 MHz), ESP32-C5 (80/240 MHz),
 * and ESP32-C6 (80/160 MHz).
 *
 * Uses only an already-running 480 MHz / PLL root clock (no analog PLL
 * reprogramming or SDK dependency). Enforces chip-specific bus constraints:
 *   - C3: SYSTEM_CPU_PER_CONF (0x600c0008), SYSTEM_SYSCLK_CONF (0x600c0058).
 *   - S3: SYSTEM_CPU_PER_CONF (0x600c0010), SYSTEM_SYSCLK_CONF (0x600c0060),
 *         active LDO slaves in RTC_CNTL_REG (0x600081fc bits 18:13).
 *   - C5: PCR_SYSCLK_CONF (0x60096110), PCR_CPU/AHB/APB_FREQ_CONF
 *         (0x60096118..20), PCR_PLL_DIV_CLK_EN (0x60096128), and commit via
 *         PCR_BUS_CLK_UPDATE (0x60096144). Rejects direct F160M<->F240M cross
 *         per C5 v1.0/1.1 ICG erratum.
 *   - C6: PCR_SYSCLK_CONF (0x60096110), PCR_CPU/AHB/APB_FREQ_CONF
 *         (0x60096118..20, AHB kept at 40 MHz via HS_DIV_NUM=3, clearing
 *         PCR_CPU_HS_120M_FORCE bit 16), PCR_PLL_DIV_CLK_EN (0x60096128).
 *         C6 PCR has no PCR_BUS_CLK_UPDATE register; writes take effect directly.
 *
 * Caller owns clock transitions and must restore clocks before returning to
 * ROM or clock-dependent peripherals.
 */
#ifndef FUN_CLOCK_MAX_H
#define FUN_CLOCK_MAX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FUN_CLOCK_OK          0
#define FUN_CLOCK_INVALID    -1
#define FUN_CLOCK_STATE      -2
#define FUN_CLOCK_UNSUPPORTED -3
#define FUN_CLOCK_VERIFY     -4
#define FUN_CLOCK_TIMEOUT    -5

#ifndef FUN_CLOCK_READ
#define FUN_CLOCK_READ(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#endif
#ifndef FUN_CLOCK_WRITE
#define FUN_CLOCK_WRITE(addr, val) (*(volatile uint32_t *)(uintptr_t)(addr) = (uint32_t)(val))
#endif

typedef struct {
    uint32_t r0, r1, r2, r3, r4;
    uint32_t old_mhz;
    uint32_t active_mhz;
    unsigned active;
} fun_clock_state;

static inline uint32_t fun_clock_target_max_mhz(void)
{
#if defined(ESP32FUN_ESP32C3)
    return 160u;
#elif defined(ESP32FUN_ESP32S3)
    return 240u;
#elif defined(ESP32FUN_ESP32C5)
    return 240u;
#elif defined(ESP32FUN_ESP32C6)
    return 160u;
#else
    return 0u;
#endif
}

static inline void fun_clock_update_bits(uint32_t addr, uint32_t mask, uint32_t value)
{
    uint32_t cur = FUN_CLOCK_READ(addr);
    FUN_CLOCK_WRITE(addr, (cur & ~mask) | (value & mask));
}

#if defined(ESP32FUN_ESP32C5)
static inline int fun_clock_c5_i2c_wait(uint32_t reg, unsigned *budget)
{
    while (*budget) {
        --(*budget);
        if (!(FUN_CLOCK_READ(reg) & (UINT32_C(1) << 25))) return FUN_CLOCK_OK;
    }
    return FUN_CLOCK_TIMEOUT;
}

static inline int fun_clock_c5_bbpll_i2c(uint32_t reg, uint8_t *val, int write, unsigned *budget)
{
    if (fun_clock_c5_i2c_wait(0x600af800u, budget) != FUN_CLOCK_OK ||
        fun_clock_c5_i2c_wait(0x600af804u, budget) != FUN_CLOCK_OK) {
        return FUN_CLOCK_TIMEOUT;
    }
    uint32_t saved_mask = FUN_CLOCK_READ(0x600af81cu);
    uint32_t saved_host = FUN_CLOCK_READ(0x600af820u);
    FUN_CLOCK_WRITE(0x600af820u, (saved_host & 0xfffe000fu) | 0x00019c10u);
    FUN_CLOCK_WRITE(0x600af81cu, ~UINT32_C(0x0080));
    uint32_t cmd = 0x04000000u | ((reg & 0xffu) << 8) | 0x66u;
    if (write) cmd |= 0x01000000u | ((uint32_t)(*val) << 16);
    FUN_CLOCK_WRITE(0x600af804u, cmd);
    int rc = fun_clock_c5_i2c_wait(0x600af804u, budget);
    if (rc == FUN_CLOCK_OK && !write) {
        *val = (uint8_t)((FUN_CLOCK_READ(0x600af804u) >> 16) & 0xffu);
    }
    FUN_CLOCK_WRITE(0x600af81cu, saved_mask);
    FUN_CLOCK_WRITE(0x600af820u, saved_host);
    return rc;
}

/* On ESP32-C5 boards with a 48 MHz crystal, ROM leaves BBPLL uncalibrated
 * (reset divider 12 -> 576 MHz, making PLL_F240M = 288 MHz). Calibrate BBPLL
 * to 480 MHz (divider 10) while CPU is still on XTAL so PLL_F240M = 240 MHz. */
static inline int fun_clock_c5_ensure_bbpll_480m(unsigned src, uint32_t current_mhz, unsigned budget)
{
    if (src != 0u || current_mhz != 48u) return FUN_CLOCK_OK;
    uint32_t lp_pwr = FUN_CLOCK_READ(0x600af020u);
    uint32_t lp_fo  = FUN_CLOCK_READ(0x600af01cu);
    uint32_t lp_rst = FUN_CLOCK_READ(0x600af024u);
    uint32_t lp_clk = FUN_CLOCK_READ(0x600af018u);
    fun_clock_update_bits(0x600af020u, 0xff000000u, 0x44000000u);
    fun_clock_update_bits(0x600af01cu, 4u, 4u);
    fun_clock_update_bits(0x600af024u, 4u, 0u);
    fun_clock_update_bits(0x600af018u, 4u, 4u);

    /* Ensure BBPLL power and digital gate are enabled via PMU immediate command. */
    FUN_CLOCK_WRITE(0x600b00ccu, 0x70000000u);
    FUN_CLOCK_WRITE(0x600b00ccu, 0x02000000u);
    unsigned pmu_budget = budget;
    while (pmu_budget && ((FUN_CLOCK_READ(0x600b0198u) & 0x72000000u) != 0x72000000u)) {
        --pmu_budget;
    }
    if ((FUN_CLOCK_READ(0x600b0198u) & 0x72000000u) != 0x72000000u) {
        FUN_CLOCK_WRITE(0x600af018u, lp_clk);
        FUN_CLOCK_WRITE(0x600af024u, lp_rst);
        FUN_CLOCK_WRITE(0x600af01cu, lp_fo);
        FUN_CLOCK_WRITE(0x600af020u, lp_pwr);
        return FUN_CLOCK_TIMEOUT;
    }

    static const uint8_t regs[5] = { 2u, 3u, 5u, 6u, 9u };
    uint8_t saved[5] = { 0 };
    unsigned i2c_budget = budget;
    int rc = FUN_CLOCK_OK;
    for (unsigned i = 0; i < 5u; i++) {
        rc = fun_clock_c5_bbpll_i2c(regs[i], &saved[i], 0, &i2c_budget);
        if (rc != FUN_CLOCK_OK) break;
    }
    if (rc == FUN_CLOCK_OK) {
        uint8_t expect[5];
        expect[0] = 0x51u;
        expect[1] = 10u; /* 48 MHz * 10 = 480 MHz */
        expect[2] = (uint8_t)((saved[2] & 0x88u) | 0x11u);
        expect[3] = (uint8_t)((saved[3] & 0x0fu) | 0x70u);
        expect[4] = (uint8_t)((saved[4] & 0xfcu) | 0x03u);
        int match = (FUN_CLOCK_READ(0x600af818u) & 0x01000000u) != 0u;
        for (unsigned i = 0; i < 5u; i++) {
            if (saved[i] != expect[i]) match = 0;
        }
        if (!match) {
            fun_clock_update_bits(0x600af818u, 4u, 0u);
            fun_clock_update_bits(0x600af818u, 8u, 8u);
            for (unsigned i = 0; i < 5u; i++) {
                uint8_t v = expect[i];
                rc = fun_clock_c5_bbpll_i2c(regs[i], &v, 1, &i2c_budget);
                if (rc != FUN_CLOCK_OK) break;
                uint8_t rd = 0;
                rc = fun_clock_c5_bbpll_i2c(regs[i], &rd, 0, &i2c_budget);
                if (rc != FUN_CLOCK_OK) break;
                if (rd != expect[i]) { rc = FUN_CLOCK_VERIFY; break; }
            }
            if (rc == FUN_CLOCK_OK) {
                unsigned cal_budget = budget;
                while (cal_budget && !(FUN_CLOCK_READ(0x600af818u) & 0x01000000u)) {
                    --cal_budget;
                }
                if (!(FUN_CLOCK_READ(0x600af818u) & 0x01000000u)) {
                    rc = FUN_CLOCK_TIMEOUT;
                } else {
                    for (volatile unsigned d = 0; d < 480u; d++) {}
                }
            }
            fun_clock_update_bits(0x600af818u, 8u, 0u);
            fun_clock_update_bits(0x600af818u, 4u, 4u);
        }
    }

    FUN_CLOCK_WRITE(0x600af018u, lp_clk);
    FUN_CLOCK_WRITE(0x600af024u, lp_rst);
    FUN_CLOCK_WRITE(0x600af01cu, lp_fo);
    FUN_CLOCK_WRITE(0x600af020u, lp_pwr);
    return rc;
}
#endif

/* Switch CPU to target_mhz (must be a valid PLL frequency for the active chip:
 * C3: 80/160, S3: 80/160/240, C5: 80/240, C6: 80/160). Pass current_mhz
 * (e.g. fun_cpu_mhz()) and set_mhz callback (e.g. fun_rom_set_cpu_mhz). */
static inline int fun_clock_set_mhz(fun_clock_state *s, uint32_t target_mhz,
                                    uint32_t current_mhz, unsigned budget,
                                    void (*set_mhz)(uint32_t))
{
    if (!s || s->active || !current_mhz || !budget || !set_mhz) return FUN_CLOCK_INVALID;

#if defined(ESP32FUN_ESP32C3)
    uint32_t sel;
    if (target_mhz == 80u) sel = 0u;
    else if (target_mhz == 160u) sel = 1u;
    else return FUN_CLOCK_INVALID;
    uint32_t period = FUN_CLOCK_READ(0x600c0008u);
    uint32_t sysclk = FUN_CLOCK_READ(0x600c0058u);
    unsigned src = (sysclk >> 10) & 3u;
    if (!(period & 4u) || src > 1u) return FUN_CLOCK_STATE;
    s->r0 = period; s->r1 = sysclk; s->old_mhz = current_mhz; s->active_mhz = target_mhz; s->active = 1u;
    FUN_CLOCK_WRITE(0x600c0008u, (period & ~3u) | sel);
    FUN_CLOCK_WRITE(0x600c0058u, (sysclk & ~0xfffu) | 0x400u);
    set_mhz(target_mhz);
    return ((FUN_CLOCK_READ(0x600c0008u) & 7u) == (4u | sel) &&
            (FUN_CLOCK_READ(0x600c0058u) & 0xfffu) == 0x400u) ? FUN_CLOCK_OK : FUN_CLOCK_VERIFY;

#elif defined(ESP32FUN_ESP32S3)
    uint32_t sel;
    if (target_mhz == 80u) sel = 0u;
    else if (target_mhz == 160u) sel = 1u;
    else if (target_mhz == 240u) sel = 2u;
    else return FUN_CLOCK_INVALID;
    uint32_t period = FUN_CLOCK_READ(0x600c0010u);
    uint32_t sysclk = FUN_CLOCK_READ(0x600c0060u);
    uint32_t rtc = FUN_CLOCK_READ(0x600081fcu);
    unsigned src = (sysclk >> 10) & 3u;
    if (!(period & 4u) || src > 1u) return FUN_CLOCK_STATE;
    s->r0 = period; s->r1 = sysclk; s->r2 = rtc; s->old_mhz = current_mhz; s->active_mhz = target_mhz; s->active = 1u;
    /* Enable 4 active LDO slaves (bits 18:13 = 3) before raising CPU clock. */
    fun_clock_update_bits(0x600081fcu, 0x3fu << 13, 3u << 13);
    fun_clock_update_bits(0x600c0010u, 3u, sel);
    fun_clock_update_bits(0x600c0060u, 0xfffu, 0x400u);
    set_mhz(target_mhz);
    return ((FUN_CLOCK_READ(0x600c0010u) & 7u) == (4u | sel) &&
            (FUN_CLOCK_READ(0x600c0060u) & 0xfffu) == 0x400u) ? FUN_CLOCK_OK : FUN_CLOCK_VERIFY;

#elif defined(ESP32FUN_ESP32C5)
    uint32_t cpu_div;
    if (target_mhz == 80u) cpu_div = 2u;       /* 240 / 3 = 80 MHz */
    else if (target_mhz == 240u) cpu_div = 0u; /* 240 / 1 = 240 MHz */
    else return FUN_CLOCK_INVALID;
    uint32_t root = FUN_CLOCK_READ(0x60096110u);
    unsigned src = (root >> 16) & 3u;
    /* C5 v1.0/1.1 ICG erratum: never cross directly between PLL_F160M (2) and PLL_F240M (3). */
    if (src != 0u && src != 3u) return FUN_CLOCK_STATE;
    if (!(FUN_CLOCK_READ(0x60096128u) & 1u)) return FUN_CLOCK_STATE;
    int pll_rc = fun_clock_c5_ensure_bbpll_480m(src, current_mhz, budget);
    if (pll_rc != FUN_CLOCK_OK) return pll_rc;
    s->r0 = root;
    s->r1 = FUN_CLOCK_READ(0x60096118u);
    s->r2 = FUN_CLOCK_READ(0x6009611cu);
    s->r3 = FUN_CLOCK_READ(0x60096120u);
    s->old_mhz = current_mhz; s->active_mhz = target_mhz; s->active = 1u;
    fun_clock_update_bits(0x60096118u, 0xffu, cpu_div);
    fun_clock_update_bits(0x6009611cu, 0xffu, 5u);     /* AHB: 240 / 6 = 40 MHz */
    fun_clock_update_bits(0x60096120u, 0xff00u, 0u);   /* APB = AHB */
    fun_clock_update_bits(0x60096110u, 0x30000u, 0x30000u); /* PLL_F240M */
    FUN_CLOCK_WRITE(0x60096144u, 1u);
    while (budget--) {
        if (!(FUN_CLOCK_READ(0x60096144u) & 1u)) {
            if (((FUN_CLOCK_READ(0x60096110u) >> 16) & 3u) != 3u ||
                (FUN_CLOCK_READ(0x60096118u) & 0xffu) != cpu_div ||
                (FUN_CLOCK_READ(0x6009611cu) & 0xffu) != 5u ||
                (FUN_CLOCK_READ(0x60096120u) & 0xff00u) != 0u) {
                return FUN_CLOCK_VERIFY;
            }
            set_mhz(target_mhz);
            return FUN_CLOCK_OK;
        }
    }
    return FUN_CLOCK_TIMEOUT;

#elif defined(ESP32FUN_ESP32C6)
    uint32_t hs_div;
    if (target_mhz == 80u) hs_div = 1u;        /* 160 / 2 = 80 MHz */
    else if (target_mhz == 160u) hs_div = 0u;  /* 160 / 1 = 160 MHz */
    else return FUN_CLOCK_INVALID;
    uint32_t root = FUN_CLOCK_READ(0x60096110u);
    unsigned src = (root >> 16) & 3u;
    if (src > 1u) return FUN_CLOCK_STATE;
    /* Verify SPLL HS_DIV_NUM == 2 (480 / 3 = 160 MHz PLL root). */
    if (((root >> 8) & 0xffu) != 2u) return FUN_CLOCK_STATE;
    if (!(FUN_CLOCK_READ(0x60096128u) & 1u)) return FUN_CLOCK_STATE;
    s->r0 = root;
    s->r1 = FUN_CLOCK_READ(0x60096118u);
    s->r2 = FUN_CLOCK_READ(0x6009611cu);
    s->r3 = FUN_CLOCK_READ(0x60096120u);
    s->old_mhz = current_mhz; s->active_mhz = target_mhz; s->active = 1u;
    /* Program HS dividers and clear PCR_CPU_HS_120M_FORCE (bit 16) before
     * selecting PLL root (160 MHz PLL; AHB max 40 MHz). */
    fun_clock_update_bits(0x60096118u, 0x1ff00u, hs_div << 8);
    fun_clock_update_bits(0x6009611cu, 0xff00u, 3u << 8); /* 160 / 4 = 40 MHz */
    fun_clock_update_bits(0x60096120u, 0xff00u, 0u);      /* APB = AHB */
    fun_clock_update_bits(0x60096110u, 0x30000u, 0x10000u); /* SOC_CLK_SEL = PLL */
    (void)budget;
    if (((FUN_CLOCK_READ(0x60096110u) >> 16) & 3u) != 1u ||
        (FUN_CLOCK_READ(0x60096118u) & 0x1ff00u) != (hs_div << 8) ||
        ((FUN_CLOCK_READ(0x6009611cu) >> 8) & 0xffu) != 3u ||
        (FUN_CLOCK_READ(0x60096120u) & 0xff00u) != 0u) {
        return FUN_CLOCK_VERIFY;
    }
    set_mhz(target_mhz);
    return FUN_CLOCK_OK;
#else
    (void)target_mhz;
    return FUN_CLOCK_UNSUPPORTED;
#endif
}

static inline int fun_clock_set_max(fun_clock_state *s, uint32_t current_mhz,
                                    unsigned budget, void (*set_mhz)(uint32_t))
{
    uint32_t max_mhz = fun_clock_target_max_mhz();
    if (!max_mhz) return FUN_CLOCK_UNSUPPORTED;
    return fun_clock_set_mhz(s, max_mhz, current_mhz, budget, set_mhz);
}

static inline int fun_clock_restore(fun_clock_state *s, unsigned budget,
                                    void (*set_mhz)(uint32_t))
{
    if (!s || !s->active || !budget || !set_mhz) return FUN_CLOCK_INVALID;
#if defined(ESP32FUN_ESP32C3)
    FUN_CLOCK_WRITE(0x600c0058u, s->r1);
    FUN_CLOCK_WRITE(0x600c0008u, s->r0);
    set_mhz(s->old_mhz);
    s->active = 0u; s->active_mhz = 0u;
    return (FUN_CLOCK_READ(0x600c0058u) == s->r1 && FUN_CLOCK_READ(0x600c0008u) == s->r0)
        ? FUN_CLOCK_OK : FUN_CLOCK_VERIFY;
#elif defined(ESP32FUN_ESP32S3)
    FUN_CLOCK_WRITE(0x600c0060u, s->r1);
    FUN_CLOCK_WRITE(0x600c0010u, s->r0);
    FUN_CLOCK_WRITE(0x600081fcu, s->r2);
    set_mhz(s->old_mhz);
    s->active = 0u; s->active_mhz = 0u;
    return (FUN_CLOCK_READ(0x600c0060u) == s->r1 && FUN_CLOCK_READ(0x600c0010u) == s->r0)
        ? FUN_CLOCK_OK : FUN_CLOCK_VERIFY;
#elif defined(ESP32FUN_ESP32C5)
    fun_clock_update_bits(0x60096118u, 0xffu, s->r1 & 0xffu);
    fun_clock_update_bits(0x6009611cu, 0xffu, s->r2 & 0xffu);
    fun_clock_update_bits(0x60096120u, 0xff00u, s->r3 & 0xff00u);
    fun_clock_update_bits(0x60096110u, 0x30000u, s->r0 & 0x30000u);
    FUN_CLOCK_WRITE(0x60096144u, 1u);
    while (budget--) {
        if (!(FUN_CLOCK_READ(0x60096144u) & 1u)) {
            int ok = !((FUN_CLOCK_READ(0x60096110u) ^ s->r0) & 0x30000u) &&
                     !((FUN_CLOCK_READ(0x60096118u) ^ s->r1) & 0xffu) &&
                     !((FUN_CLOCK_READ(0x6009611cu) ^ s->r2) & 0xffu) &&
                     !((FUN_CLOCK_READ(0x60096120u) ^ s->r3) & 0xff00u);
            set_mhz(s->old_mhz);
            s->active = 0u; s->active_mhz = 0u;
            return ok ? FUN_CLOCK_OK : FUN_CLOCK_VERIFY;
        }
    }
    return FUN_CLOCK_TIMEOUT;
#elif defined(ESP32FUN_ESP32C6)
    fun_clock_update_bits(0x60096110u, 0x30000u, s->r0 & 0x30000u);
    fun_clock_update_bits(0x60096118u, 0x1ff00u, s->r1 & 0x1ff00u);
    fun_clock_update_bits(0x6009611cu, 0xff00u, s->r2 & 0xff00u);
    fun_clock_update_bits(0x60096120u, 0xff00u, s->r3 & 0xff00u);
    (void)budget;
    int ok = !((FUN_CLOCK_READ(0x60096110u) ^ s->r0) & 0x30000u) &&
             !((FUN_CLOCK_READ(0x60096118u) ^ s->r1) & 0x1ff00u) &&
             !((FUN_CLOCK_READ(0x6009611cu) ^ s->r2) & 0xff00u) &&
             !((FUN_CLOCK_READ(0x60096120u) ^ s->r3) & 0xff00u);
    set_mhz(s->old_mhz);
    s->active = 0u; s->active_mhz = 0u;
    return ok ? FUN_CLOCK_OK : FUN_CLOCK_VERIFY;
#else
    return FUN_CLOCK_UNSUPPORTED;
#endif
}

#ifdef __cplusplus
}
#endif
#endif

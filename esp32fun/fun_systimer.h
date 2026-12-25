/* SPDX-License-Identifier: MIT
 * Lock-free, zero-IRQ raw 1 us / 62.5 ns monotonic SYSTIMER counter reader for
 * ESP32-C3, ESP32-S3, ESP32-C5, and ESP32-C6.
 *
 * Unlike fun_time.h (which owns TIMG0/T0 and a 1 kHz IRQ tick), SYSTIMER UNIT0
 * ticks continuously at 16 MHz (16 ticks/us, 52-bit counter wrapping at ~8.92 yr)
 * with no interrupt handler required. Safe to read inside IRAM capture loops
 * with interrupts masked and alongside S3 core-1 workers (when initialized
 * once on core 0 and read from core 0, or serialized by caller across cores).
 *
 * Register bases and offsets match Espressif SoC headers:
 *   C3/S3: DR_REG_SYSTIMER_BASE = 0x60023000
 *   C5/C6: DR_REG_SYSTIMER_BASE = 0x6000A000
 *   CONF=+0x00, UNIT0_OP=+0x04, UNIT0_VALUE_HI=+0x40, UNIT0_VALUE_LO=+0x44.
 */
#ifndef FUN_SYSTIMER_H
#define FUN_SYSTIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FUN_SYSTIMER_TICKS_PER_US 16u
#define FUN_SYSTIMER_HI_MASK      UINT32_C(0x000fffff)

#define FUN_SYSTIMER_CONF_OFFSET     0x00u
#define FUN_SYSTIMER_UNIT0_OP_OFFSET 0x04u
#define FUN_SYSTIMER_UNIT0_HI_OFFSET 0x40u
#define FUN_SYSTIMER_UNIT0_LO_OFFSET 0x44u

#define FUN_SYSTIMER_CLK_EN          (UINT32_C(1) << 31)
#define FUN_SYSTIMER_UNIT0_WORK_EN   (UINT32_C(1) << 30)
#define FUN_SYSTIMER_UNIT0_UPDATE    (UINT32_C(1) << 30)
#define FUN_SYSTIMER_UNIT0_VALID     (UINT32_C(1) << 29)

#define FUN_SYSTIMER_OK          0
#define FUN_SYSTIMER_INVALID    -1
#define FUN_SYSTIMER_TIMEOUT    -2
#define FUN_SYSTIMER_UNSUPPORTED -3

#if defined(ESP32FUN_ESP32C3)
#define FUN_SYSTIMER_SUPPORTED     1
#define FUN_SYSTIMER_BASE          0x60023000u
#define FUN_SYSTIMER_PERIP_CLK_REG 0x600c0010u /* SYSTEM_PERIP_CLK_EN0_REG */
#define FUN_SYSTIMER_PERIP_CLK_BIT (UINT32_C(1) << 29)
#define FUN_SYSTIMER_PERIP_RST_REG 0x600c0018u /* SYSTEM_PERIP_RST_EN0_REG */
#define FUN_SYSTIMER_PERIP_RST_BIT (UINT32_C(1) << 29)
#define FUN_SYSTIMER_FUNC_CLK_REG  0u
#define FUN_SYSTIMER_FUNC_CLK_BIT  0u
#define FUN_SYSTIMER_FUNC_CLK_SEL_BIT 0u
#elif defined(ESP32FUN_ESP32S3)
#define FUN_SYSTIMER_SUPPORTED     1
#define FUN_SYSTIMER_BASE          0x60023000u
#define FUN_SYSTIMER_PERIP_CLK_REG 0x600c0018u /* SYSTEM_PERIP_CLK_EN0_REG */
#define FUN_SYSTIMER_PERIP_CLK_BIT (UINT32_C(1) << 29)
#define FUN_SYSTIMER_PERIP_RST_REG 0x600c0020u /* SYSTEM_PERIP_RST_EN0_REG */
#define FUN_SYSTIMER_PERIP_RST_BIT (UINT32_C(1) << 29)
#define FUN_SYSTIMER_FUNC_CLK_REG  0u
#define FUN_SYSTIMER_FUNC_CLK_BIT  0u
#define FUN_SYSTIMER_FUNC_CLK_SEL_BIT 0u
#elif defined(ESP32FUN_ESP32C5)
#define FUN_SYSTIMER_SUPPORTED     1
#define FUN_SYSTIMER_BASE          0x6000a000u
#define FUN_SYSTIMER_PERIP_CLK_REG 0x6009606cu /* PCR_SYSTIMER_CONF_REG */
#define FUN_SYSTIMER_PERIP_CLK_BIT (UINT32_C(1) << 0)
#define FUN_SYSTIMER_PERIP_RST_REG 0x6009606cu /* PCR_SYSTIMER_CONF_REG */
#define FUN_SYSTIMER_PERIP_RST_BIT (UINT32_C(1) << 1)
#define FUN_SYSTIMER_FUNC_CLK_REG  0x60096070u /* PCR_SYSTIMER_FUNC_CLK_CONF_REG */
#define FUN_SYSTIMER_FUNC_CLK_BIT  (UINT32_C(1) << 22) /* PCR_SYSTIMER_FUNC_CLK_EN */
#define FUN_SYSTIMER_FUNC_CLK_SEL_BIT (UINT32_C(1) << 20) /* PCR_SYSTIMER_FUNC_CLK_SEL: 0=XTAL */
#elif defined(ESP32FUN_ESP32C6)
#define FUN_SYSTIMER_SUPPORTED     1
#define FUN_SYSTIMER_BASE          0x6000a000u
#define FUN_SYSTIMER_PERIP_CLK_REG 0x60096054u /* PCR_SYSTIMER_CONF_REG */
#define FUN_SYSTIMER_PERIP_CLK_BIT (UINT32_C(1) << 0)
#define FUN_SYSTIMER_PERIP_RST_REG 0x60096054u /* PCR_SYSTIMER_CONF_REG */
#define FUN_SYSTIMER_PERIP_RST_BIT (UINT32_C(1) << 1)
#define FUN_SYSTIMER_FUNC_CLK_REG  0x60096058u /* PCR_SYSTIMER_FUNC_CLK_CONF_REG */
#define FUN_SYSTIMER_FUNC_CLK_BIT  (UINT32_C(1) << 22) /* PCR_SYSTIMER_FUNC_CLK_EN */
#define FUN_SYSTIMER_FUNC_CLK_SEL_BIT (UINT32_C(1) << 20) /* PCR_SYSTIMER_FUNC_CLK_SEL: 0=XTAL */
#else
#define FUN_SYSTIMER_SUPPORTED     0
#define FUN_SYSTIMER_BASE          0u
#define FUN_SYSTIMER_PERIP_CLK_REG 0u
#define FUN_SYSTIMER_PERIP_CLK_BIT 0u
#define FUN_SYSTIMER_PERIP_RST_REG 0u
#define FUN_SYSTIMER_PERIP_RST_BIT 0u
#define FUN_SYSTIMER_FUNC_CLK_REG  0u
#define FUN_SYSTIMER_FUNC_CLK_BIT  0u
#define FUN_SYSTIMER_FUNC_CLK_SEL_BIT 0u
#endif

#ifndef FUN_SYSTIMER_READ
#define FUN_SYSTIMER_READ(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#endif
#ifndef FUN_SYSTIMER_WRITE
#define FUN_SYSTIMER_WRITE(addr, val) (*(volatile uint32_t *)(uintptr_t)(addr) = (uint32_t)(val))
#endif
#ifndef FUN_SYSTIMER_SAVE
static inline uintptr_t fun_systimer_irq_save_(void)
{
#if defined(__XTENSA__)
    uintptr_t state;
    __asm__ volatile("rsil %0,15\n memw" : "=a"(state) :: "memory");
    return (state & 15u) ^ 15u;
#elif defined(__riscv)
    uintptr_t state;
    __asm__ volatile("csrrci %0,mstatus,8\n fence iorw,iorw" : "=r"(state) :: "memory");
    return state & 8u;
#else
    return 0u;
#endif
}
static inline void fun_systimer_irq_restore_(uintptr_t token)
{
#if defined(__XTENSA__)
    uintptr_t current, level;
    __asm__ volatile("rsil %0,15\n memw\n movi %1,15\n xor %1,%1,%2\n"
        "extui %1,%1,0,4\n rsr %0,PS\n srli %0,%0,4\n slli %0,%0,4\n"
        "or %0,%0,%1\n wsr %0,PS\n rsync"
        : "=&a"(current), "=&a"(level) : "a"(token) : "memory");
#elif defined(__riscv)
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    if (token & 8u) __asm__ volatile("csrsi mstatus,8" ::: "memory");
    else __asm__ volatile("csrci mstatus,8" ::: "memory");
#else
    (void)token;
#endif
}
#define FUN_SYSTIMER_SAVE() fun_systimer_irq_save_()
#define FUN_SYSTIMER_RESTORE(t) fun_systimer_irq_restore_(t)
#endif

static inline int fun_systimer_supported(void)
{
    return FUN_SYSTIMER_SUPPORTED;
}

/* Ensure SYSTIMER peripheral clocks and UNIT0 counter are running. Does not
 * reset an already-running counter so boot uptime is preserved. */
static inline int fun_systimer_init(void)
{
#if FUN_SYSTIMER_SUPPORTED
    uint32_t clk = FUN_SYSTIMER_READ(FUN_SYSTIMER_PERIP_CLK_REG);
    FUN_SYSTIMER_WRITE(FUN_SYSTIMER_PERIP_CLK_REG, clk | FUN_SYSTIMER_PERIP_CLK_BIT);
    uint32_t rst = FUN_SYSTIMER_READ(FUN_SYSTIMER_PERIP_RST_REG);
    if (rst & FUN_SYSTIMER_PERIP_RST_BIT) {
        FUN_SYSTIMER_WRITE(FUN_SYSTIMER_PERIP_RST_REG, rst & ~FUN_SYSTIMER_PERIP_RST_BIT);
    }
    if (FUN_SYSTIMER_FUNC_CLK_REG != 0u) {
        uint32_t fclk = FUN_SYSTIMER_READ(FUN_SYSTIMER_FUNC_CLK_REG);
        FUN_SYSTIMER_WRITE(FUN_SYSTIMER_FUNC_CLK_REG,
                           (fclk & ~FUN_SYSTIMER_FUNC_CLK_SEL_BIT) | FUN_SYSTIMER_FUNC_CLK_BIT);
    }
    uint32_t conf = FUN_SYSTIMER_READ(FUN_SYSTIMER_BASE + FUN_SYSTIMER_CONF_OFFSET);
    FUN_SYSTIMER_WRITE(FUN_SYSTIMER_BASE + FUN_SYSTIMER_CONF_OFFSET,
                       conf | FUN_SYSTIMER_CLK_EN | FUN_SYSTIMER_UNIT0_WORK_EN);
    return FUN_SYSTIMER_OK;
#else
    return FUN_SYSTIMER_UNSUPPORTED;
#endif
}

/* Latch and read the 52-bit 16 MHz UNIT0 tick counter with a bounded poll.
 * Masks interrupts and verifies HI-LO-HI stability so preemption or shadow
 * updates across a 32-bit carry cannot produce a torn reading. */
static inline int fun_systimer_ticks(uint64_t *ticks_out, unsigned budget)
{
    if (!ticks_out || budget == 0u) return FUN_SYSTIMER_INVALID;
#if FUN_SYSTIMER_SUPPORTED
    uintptr_t token = FUN_SYSTIMER_SAVE();
    int rc = FUN_SYSTIMER_TIMEOUT;
    while (budget) {
        FUN_SYSTIMER_WRITE(FUN_SYSTIMER_BASE + FUN_SYSTIMER_UNIT0_OP_OFFSET, FUN_SYSTIMER_UNIT0_UPDATE);
        int valid = 0;
        while (budget--) {
            if (FUN_SYSTIMER_READ(FUN_SYSTIMER_BASE + FUN_SYSTIMER_UNIT0_OP_OFFSET) & FUN_SYSTIMER_UNIT0_VALID) {
                valid = 1;
                break;
            }
        }
        if (!valid) break;
        uint32_t hi1 = FUN_SYSTIMER_READ(FUN_SYSTIMER_BASE + FUN_SYSTIMER_UNIT0_HI_OFFSET) & FUN_SYSTIMER_HI_MASK;
        uint32_t lo = FUN_SYSTIMER_READ(FUN_SYSTIMER_BASE + FUN_SYSTIMER_UNIT0_LO_OFFSET);
        uint32_t hi2 = FUN_SYSTIMER_READ(FUN_SYSTIMER_BASE + FUN_SYSTIMER_UNIT0_HI_OFFSET) & FUN_SYSTIMER_HI_MASK;
        if (hi1 == hi2) {
            *ticks_out = ((uint64_t)hi1 << 32) | (uint64_t)lo;
            rc = FUN_SYSTIMER_OK;
            break;
        }
    }
    FUN_SYSTIMER_RESTORE(token);
    return rc;
#else
    return FUN_SYSTIMER_UNSUPPORTED;
#endif
}

/* Convert 16 MHz SYSTIMER ticks to microseconds (exact integer division by 16). */
static inline uint64_t fun_systimer_ticks_to_us(uint64_t ticks)
{
    return ticks >> 4;
}

/* Convert 16 MHz SYSTIMER ticks to nanoseconds (62.5 ns/tick) without overflow
 * for the full 52-bit counter range. */
static inline uint64_t fun_systimer_ticks_to_ns(uint64_t ticks)
{
    return (ticks >> 4) * UINT64_C(1000) + (((ticks & UINT64_C(15)) * UINT64_C(125)) >> 1);
}

static inline int fun_systimer_us(uint64_t *us_out, unsigned budget)
{
    if (!us_out) return FUN_SYSTIMER_INVALID;
    uint64_t ticks = 0;
    int rc = fun_systimer_ticks(&ticks, budget);
    if (rc != FUN_SYSTIMER_OK) return rc;
    *us_out = fun_systimer_ticks_to_us(ticks);
    return FUN_SYSTIMER_OK;
}

static inline int fun_systimer_ns(uint64_t *ns_out, unsigned budget)
{
    if (!ns_out) return FUN_SYSTIMER_INVALID;
    uint64_t ticks = 0;
    int rc = fun_systimer_ticks(&ticks, budget);
    if (rc != FUN_SYSTIMER_OK) return rc;
    *ns_out = fun_systimer_ticks_to_ns(ticks);
    return FUN_SYSTIMER_OK;
}

#ifdef __cplusplus
}
#endif
#endif

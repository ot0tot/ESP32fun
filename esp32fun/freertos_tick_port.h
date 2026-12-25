/* SPDX-License-Identifier: MIT
 * Register-level tick start shared by firmware and the host register model.
 * Caller holds interrupts masked; all ownership refusals precede writes.
 * If the tick peripheral is clock-gated or held in reset, enable its clock
 * and release reset before reading peripheral registers, and restore them
 * if the timer turns out to be busy. */
static inline void fun_rtos_tick_clk_restore_(uint32_t clock, uint32_t reset)
{
    FUN_RTOS_REG(FUN_RTOS_TICK_RESET) = reset;
#if FUN_RTOS_TICK_CLOCK != FUN_RTOS_TICK_RESET
    FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK) = clock;
#else
    (void)clock;
#endif
}

static inline int fun_rtos_tick_start_(void)
{
#if defined(FUN_RTOS_TICK_TG)
#ifndef FUN_ESP32_XTAL_MHZ
#define FUN_ESP32_XTAL_MHZ 40u
#endif
    uint32_t input_hz = fun_time_esp32_apb_input_hz(
        FUN_RTOS_REG(FUN_TIME_CPU_CLOCK), FUN_RTOS_REG(FUN_TIME_CPU_PERIOD),
        FUN_RTOS_REG(FUN_TIME_XTAL_STORE), FUN_RTOS_REG(FUN_TIME_APB_DIVIDER),
        FUN_ESP32_XTAL_MHZ * 1000000u);
    if (!input_hz) return FUN_RUNTIME_STATE;
    uint32_t divider = input_hz / 1000000u;
    uint32_t saved_clock = FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK);
    uint32_t saved_reset = FUN_RTOS_REG(FUN_RTOS_TICK_RESET);
    int was_active = (saved_clock & FUN_RTOS_TICK_CLOCK_MASK) &&
                     !(saved_reset & FUN_RTOS_TICK_RESET_MASK);
    if (was_active) {
        if ((FUN_RTOS_REG(FUN_RTOS_TICK_CONF) & (1u<<31)) ||
            (FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) & 1u)) return FUN_RUNTIME_BUSY;
    } else {
        FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK) |= FUN_RTOS_TICK_CLOCK_MASK;
        FUN_RTOS_REG(FUN_RTOS_TICK_RESET) &= ~FUN_RTOS_TICK_RESET_MASK;
        if ((FUN_RTOS_REG(FUN_RTOS_TICK_CONF) & (1u<<31)) ||
            (FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) & 1u)) {
            fun_rtos_tick_clk_restore_(saved_clock, saved_reset);
            return FUN_RUNTIME_BUSY;
        }
    }
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF + 0x18u) = 0;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF + 0x1cu) = 0;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF + 0x20u) = 1;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF + 0x10u) = FUN_RTOS_TICK_INPUT_HZ / configTICK_RATE_HZ;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF + 0x14u) = 0;
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_CLR) = 1;
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) |= 1;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF) = (1u<<31)|(1u<<30)|(1u<<29)|(divider<<13)|(1u<<11)|(1u<<10);
    return FUN_RUNTIME_OK;
#elif defined(FUN_RTOS_TICK_S2)
    uint32_t saved_clock = FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK);
    uint32_t saved_reset = FUN_RTOS_REG(FUN_RTOS_TICK_RESET);
    int was_active = (saved_clock & FUN_RTOS_TICK_CLOCK_MASK) &&
                     !(saved_reset & FUN_RTOS_TICK_RESET_MASK);
    if (!was_active) {
        FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK) |= FUN_RTOS_TICK_CLOCK_MASK;
        FUN_RTOS_REG(FUN_RTOS_TICK_RESET) &= ~FUN_RTOS_TICK_RESET_MASK;
    }
    /* S2 STEP affects every comparator; refuse another active comparator. */
    if ((FUN_RTOS_REG(FUN_RTOS_TICK_TARGET0_CONF) & (1u<<31)) ||
        (FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) & 1u) ||
        (FUN_RTOS_REG(FUN_RTOS_TICK_TARGET0_CONF + 4u) & (1u<<31)) ||
        (FUN_RTOS_REG(FUN_RTOS_TICK_TARGET0_CONF + 8u) & (1u<<31))) {
        if (!was_active) fun_rtos_tick_clk_restore_(saved_clock, saved_reset);
        return FUN_RUNTIME_BUSY;
    }
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF) |= 0x80000000u;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF + 0x10u) = (1u<<10)|2u;
    FUN_RTOS_REG(FUN_RTOS_TICK_TARGET0_CONF) = 0xc0000000u | (FUN_RTOS_TICK_INPUT_HZ / configTICK_RATE_HZ);
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_CLR) = 1;
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) |= 1;
    return FUN_RUNTIME_OK;
#else
    uint32_t saved_clock = FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK);
    uint32_t saved_reset = FUN_RTOS_REG(FUN_RTOS_TICK_RESET);
#ifdef FUN_RTOS_TICK_FUNC_CLOCK
    uint32_t saved_func = FUN_RTOS_REG(FUN_RTOS_TICK_FUNC_CLOCK);
    int func_active = (saved_func & FUN_RTOS_TICK_FUNC_CLOCK_SET) == FUN_RTOS_TICK_FUNC_CLOCK_SET;
#else
    int func_active = 1;
#endif
    int was_active = (saved_clock & FUN_RTOS_TICK_CLOCK_MASK) &&
                     !(saved_reset & FUN_RTOS_TICK_RESET_MASK) && func_active;
    if (!was_active) {
        FUN_RTOS_REG(FUN_RTOS_TICK_CLOCK) |= FUN_RTOS_TICK_CLOCK_MASK;
        FUN_RTOS_REG(FUN_RTOS_TICK_RESET) &= ~FUN_RTOS_TICK_RESET_MASK;
#ifdef FUN_RTOS_TICK_FUNC_CLOCK
        FUN_RTOS_REG(FUN_RTOS_TICK_FUNC_CLOCK) = (saved_func &
            ~FUN_RTOS_TICK_FUNC_CLOCK_CLEAR) | FUN_RTOS_TICK_FUNC_CLOCK_SET;
#endif
    }
    if ((FUN_RTOS_REG(FUN_RTOS_TICK_CONF) & FUN_RTOS_TICK_CONF_TARGET0_EN) ||
        (FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) & FUN_RTOS_TICK_INT_TARGET0)) {
        if (!was_active) {
#ifdef FUN_RTOS_TICK_FUNC_CLOCK
            FUN_RTOS_REG(FUN_RTOS_TICK_FUNC_CLOCK) = saved_func;
#endif
            fun_rtos_tick_clk_restore_(saved_clock, saved_reset);
        }
        return FUN_RUNTIME_BUSY;
    }
#ifdef FUN_RTOS_TICK_FUNC_CLOCK
    FUN_RTOS_REG(FUN_RTOS_TICK_FUNC_CLOCK) = (FUN_RTOS_REG(FUN_RTOS_TICK_FUNC_CLOCK) &
        ~FUN_RTOS_TICK_FUNC_CLOCK_CLEAR) | FUN_RTOS_TICK_FUNC_CLOCK_SET;
#endif
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF) |= FUN_RTOS_TICK_CONF_CLK_EN | FUN_RTOS_TICK_CONF_UNIT0_EN;
    FUN_RTOS_REG(FUN_RTOS_TICK_TARGET0_CONF) = FUN_RTOS_TICK_PERIOD_MODE |
        ((FUN_RTOS_TICK_INPUT_HZ / configTICK_RATE_HZ) & FUN_RTOS_TICK_PERIOD_MASK);
    FUN_RTOS_REG(FUN_RTOS_TICK_COMP0_LOAD) = 1u;
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_CLR) = FUN_RTOS_TICK_INT_TARGET0;
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF) |= FUN_RTOS_TICK_CONF_TARGET0_EN;
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_ENA) |= FUN_RTOS_TICK_INT_TARGET0;
    return FUN_RUNTIME_OK;
#endif
}

/* SPDX-License-Identifier: MIT */
#include "freertos_xtensa_frame.h"
/* A fresh task is restored by the same RFE path as an unsolicited interrupt.
 * Bootstrap is entered with a2=code, a3=argument, WB=0, WS=1, UM/WOE set. */
extern void fun_rtos_xtensa_bootstrap(void);
extern void fun_irq_xtensa_dispatch(void *line);
StackType_t *pxPortInitialiseStack(StackType_t *top, TaskFunction_t code, void *parameters)
{
    uintptr_t sp = ((uintptr_t)top & ~(uintptr_t)15u) - 16u;
    uint32_t *frame = (uint32_t *)(sp - FUN_XT_FRAME_BYTES);
    memset(frame, 0, FUN_XT_FRAME_BYTES);
    frame[FUN_XT_PC / 4] = (uint32_t)(uintptr_t)fun_rtos_xtensa_bootstrap;
    frame[FUN_XT_PS / 4] = 0x40020u; /* WOE, UM; interrupts enabled */
    frame[FUN_XT_WS / 4] = 1;
    frame[FUN_XT_AR / 4 + 1] = (uint32_t)sp;
    frame[FUN_XT_AR / 4 + 2] = (uint32_t)(uintptr_t)code;
    frame[FUN_XT_AR / 4 + 3] = (uint32_t)(uintptr_t)parameters;
#if !defined(ESP32FUN_ESP32S2)
    frame[(320 + 16) / 4] =
#if defined(ESP32FUN_ESP32S3)
        9u;
#else
        1u;
#endif
#endif
    return frame;
}
/* Override to write a caller-owned fun_crash record if desired. No console,
 * heap or kernel API is safe here. The full frame remains on the fault stack. */
__attribute__((used, externally_visible)) const uint32_t *volatile fun_rtos_fault_frame;
__attribute__((used, externally_visible, aligned(16))) uint32_t fun_rtos_emergency_frame[FUN_XT_FRAME_BYTES / 4];
__attribute__((weak, noreturn)) void fun_rtos_xtensa_exception(const uint32_t *frame)
{
    fun_rtos_fault_frame = frame;
    fun_last_trap.cause = frame[5];
    fun_last_trap.pc = frame[FUN_XT_PC / 4];
    fun_last_trap.value = frame[6];
    for (;;) portNOP();
}
/* Called only after all physical ARs/optional state were saved and the
 * assembly installed a fresh canonical window on the dedicated ISR stack.
 * Nested entries restore their own frame; only the outermost may select a TCB. */
__attribute__((used, externally_visible)) uint32_t *fun_rtos_xtensa_dispatch(uint32_t *frame, unsigned level)
{
    if (!level || level > 3) fun_rtos_xtensa_exception(frame);
    unsigned outer = fun_rtos_nesting++;
    /* Only an entry that interrupted task level (PS.INTLEVEL == 0) may save or
     * switch the TCB; a Level-3 IRQ preempting Level-2's vector prologue enters
     * with outer == 0 while Task A's EPC2/EPS2/EXCSAVE2 are still live. */
    int from_task = !outer && !(frame[FUN_XT_PS / 4] & 15u);
    if (from_task) *(uint32_t **)pxCurrentTCB = frame;
    fun_rtos_enter_hook(outer + 1u);
    uint32_t mask = level == 1 ? FUN_IRQ_LEVEL1_MASK : level == 2 ? FUN_IRQ_LEVEL2_MASK : FUN_IRQ_LEVEL3_MASK;
    for (unsigned budget = 0; budget < 32; ++budget) {
        uint32_t pending, enabled;
        __asm__ volatile("rsr %0,INTERRUPT\n rsr %1,INTENABLE" : "=a"(pending), "=a"(enabled));
        pending &= enabled & mask;
        if (!pending) break;
        unsigned line = 31u - (unsigned)__builtin_clz(pending);
        fun_irq_xtensa_dispatch((void *)(uintptr_t)line);
    }
    portDISABLE_INTERRUPTS();
    fun_rtos_nesting = outer;
    if (from_task) {
        if (fun_rtos_switch_pending) {
            fun_rtos_switch_pending = 0;
            fun_rtos_switch_context();
        }
        frame = *(uint32_t **)pxCurrentTCB;
    }
    return frame;
}

__attribute__((used, externally_visible)) void fun_rtos_task_returned(void) { fun_rtos_task_exit_(); }

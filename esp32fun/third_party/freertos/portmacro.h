/* SPDX-License-Identifier: MIT
 * ESP32fun FreeRTOS port definitions: RV32IMC soft float and Xtensa windowed,
 * single core, over fun_interrupts.h. Yield uses a matrix software interrupt;
 * the tick comes from a per-target timer owned by the port. */
#ifndef PORTMACRO_H
#define PORTMACRO_H
#include <stdint.h>
#if (!defined(__riscv) && !defined(__XTENSA__)) || defined(__riscv_flen)
#error "This FreeRTOS port requires RV32 soft-float or Xtensa"
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define portCHAR char
#define portFLOAT float
#define portDOUBLE double
#define portLONG long
#define portSHORT short
#define portSTACK_TYPE uint32_t
#define portBASE_TYPE int32_t
typedef portSTACK_TYPE StackType_t;
typedef int32_t BaseType_t;
typedef uint32_t UBaseType_t;
typedef uint32_t TickType_t;
#define portMAX_DELAY ((TickType_t)0xffffffffUL)
#define portTICK_TYPE_IS_ATOMIC 1
#define portSTACK_GROWTH (-1)
#define portTICK_PERIOD_MS ((TickType_t)1000 / configTICK_RATE_HZ)
#define portBYTE_ALIGNMENT 16
#define portNOP() __asm__ volatile("nop")
#if defined(__riscv)
#define portMEMORY_BARRIER() __asm__ volatile("fence iorw, iorw" ::: "memory")
#define portDISABLE_INTERRUPTS() __asm__ volatile("csrci mstatus, 8\n fence iorw, iorw" ::: "memory")
#define portENABLE_INTERRUPTS() __asm__ volatile("fence iorw, iorw\n csrsi mstatus, 8" ::: "memory")
#else
#define portMEMORY_BARRIER() __asm__ volatile("memw" ::: "memory")
#define portDISABLE_INTERRUPTS() do { unsigned s; __asm__ volatile("rsil %0,15\n memw" : "=a"(s) :: "memory"); } while (0)
#define portENABLE_INTERRUPTS() fun_irq_restore(15u)
#endif
void vPortEnterCritical(void);
void vPortExitCritical(void);
#define portENTER_CRITICAL() vPortEnterCritical()
#define portEXIT_CRITICAL() vPortExitCritical()
UBaseType_t fun_rtos_mask_from_isr(void);
void fun_rtos_unmask_from_isr(UBaseType_t state);
#define portSET_INTERRUPT_MASK_FROM_ISR() fun_rtos_mask_from_isr()
#define portCLEAR_INTERRUPT_MASK_FROM_ISR(x) fun_rtos_unmask_from_isr(x)
void vPortYield(void);
#define portYIELD() vPortYield()
extern volatile uint32_t fun_rtos_switch_pending;
#define portYIELD_FROM_ISR(x) do { if (x) fun_rtos_switch_pending = 1u; } while (0)
#define portEND_SWITCHING_ISR(x) portYIELD_FROM_ISR(x)
BaseType_t fun_rtos_in_isr(void);
#define xPortIsInsideInterrupt() fun_rtos_in_isr()
/* Task-level API used from an interrupt handler is invalid. */
#define portASSERT_IF_IN_ISR() configASSERT(!fun_rtos_in_isr())
#define portTASK_FUNCTION_PROTO(f, p) void f(void *p)
#define portTASK_FUNCTION(f, p) void f(void *p)
#ifdef __cplusplus
}
#endif
#endif

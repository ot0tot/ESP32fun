/* SPDX-License-Identifier: MIT */
#ifndef FUN_INTERRUPTS_H
#define FUN_INTERRUPTS_H
#include "fun_runtime.h"
#if !FUN_USE_INTERRUPTS
#error "Enable the interrupts feature when using fun_interrupts.h"
#endif
#if defined(ESP32FUN_ESP32C3)
#include "targets/runtime_esp32c3.h"
#elif defined(ESP32FUN_ESP32C2)
#include "targets/runtime_esp32c2.h"
#elif defined(ESP32FUN_ESP32C6)
#include "targets/runtime_esp32c6.h"
#elif defined(ESP32FUN_ESP32H2)
#include "targets/runtime_esp32h2.h"
#elif defined(ESP32FUN_ESP32C5)
#include "targets/runtime_esp32c5.h"
#elif defined(ESP32FUN_ESP32P4)
#include "targets/runtime_esp32p4.h"
#elif defined(ESP32FUN_ESP32S3)
#include "targets/runtime_esp32s3.h"
#elif defined(ESP32FUN_ESP32)
#include "targets/runtime_esp32.h"
#elif defined(ESP32FUN_ESP32S2)
#include "targets/runtime_esp32s2.h"
#else
#error "This target's interrupt backend is pending implementation"
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef FUN_RUNTIME_HOST_MODEL
fun_critical_token fun_irq_save(void);
void fun_irq_restore(fun_critical_token token);
#elif defined(__XTENSA__)
/* Opaque token: prior INTLEVEL xor 15. Zero represents fully masked state,
 * as on the other backend; tokens must not be interpreted by applications. */
static inline __attribute__((always_inline)) fun_critical_token fun_irq_save(void)
{
    unsigned state;
    __asm__ volatile("rsil %0,15\n memw":"=a"(state)::"memory");
    return (state&15u)^15u;
}
static inline __attribute__((always_inline)) void fun_irq_restore(fun_critical_token token)
{
    unsigned state,level;
    /* Touch every operand before reading the final PS. First use of another
     * register window can itself update PS.OWB through an overflow exception.
     * Restoring an older complete PS would discard that window bookkeeping. */
    __asm__ volatile("rsil %0,15\n memw\n movi %1,15\n xor %1,%1,%2\n"
        "extui %1,%1,0,4\n rsr %0,PS\n srli %0,%0,4\n slli %0,%0,4\n"
        "or %0,%0,%1\n wsr %0,PS\n rsync"
        :"=&a"(state),"=&a"(level):"a"(token):"memory");
}
#else
/* Token contains only the prior MIE bit, not privilege/exception state. */
static inline fun_critical_token fun_irq_save(void)
{
    uintptr_t state;
    __asm__ volatile("csrrci %0, mstatus, 8\n fence iorw, iorw" : "=r"(state) :: "memory");
    return state&8u;
}
static inline void fun_irq_restore(fun_critical_token token)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    if(token&8u)__asm__ volatile("csrsi mstatus, 8" ::: "memory");
    else __asm__ volatile("csrci mstatus, 8" ::: "memory");
}
#endif
typedef void (*fun_irq_handler)(void *context);
enum { FUN_IRQ_EDGE=1u, FUN_IRQ_ALLOW_NESTING=2u };
enum { FUN_IRQ_FAULT_UNHANDLED=1u, FUN_IRQ_FAULT_STUCK=2u,
       FUN_IRQ_FAULT_DEPTH=4u, FUN_IRQ_FAULT_CAUSE=8u };
typedef struct {
    uint64_t calls[32];
    uint32_t faults, last_fault_line, maximum_depth;
} fun_irq_statistics;
/* Claims the main CPU's controller while globally masked. Snapshot/restore
 * preserves its previous routes, types, priorities, vector and enable mask.
 * init never enables global interrupts; direct-ROM builds remain unchanged.
 * C2/C3 use INTC; C6/H2 use PLIC and exclude core-local lines 3, 4 and 7.
 * C5 and P4 (core 0) use the CLIC: external lines 0-31 map to CLIC ids 16-47, the vector
 * runs in hardware-vectored mode 3 and priority is the CLIC level byte.
 * These backends own all external routes; concurrent ROM/radio/controller
 * clients and separately configured core-local interrupts are not supported.
 * Xtensa retains ROM vectors and their register-window handlers; it requires
 * the ROM VECBASE on core 0. Line priorities and edge types are fixed. Classic
 * ESP32 additionally requires core 1 clock-gated for the entire ownership
 * lifetime; init refuses a running second core. */
int fun_irq_init(void);
int fun_irq_deinit(void);
int fun_irq_global_enable(void);
/* Registration/unregistration runs in the owning main context, not an ISR.
 * One source per CPU line; reserved lines and duplicate owners are rejected.
 * Handlers acknowledge the peripheral. Edge latches are cleared before calls.
 * A level source still asserted after a bounded drain is disabled and reported.
 * Nesting admits strictly higher priorities, with a maximum depth of four.
 * On Xtensa priority must match the line's fixed level (1-3), and EDGE must match
 * its fixed type. Internal and high-priority assembly-only lines are rejected. */
int fun_irq_bind(unsigned source, unsigned line, unsigned priority,
                 fun_irq_handler handler, void *context, unsigned flags);
int fun_irq_unbind(unsigned line);
int fun_irq_statistics_get(fun_irq_statistics *statistics);
/* True only while executing a registered interrupt handler. */
int fun_irq_in_handler(void);
fun_critical_section fun_irq_critical_section(void);
#ifdef __cplusplus
}
#endif
#endif

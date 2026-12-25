/* SPDX-License-Identifier: MIT
 * Optional FreeRTOS (pinned FreeRTOS-Kernel V11.1.0, MIT) for single-core
 * ESP32fun targets, over fun_interrupts.h. Static allocation only.
 *
 * Use: call fun_irq_init() while globally masked, bind any other sources,
 * create tasks with the xTaskCreateStatic family, then fun_rtos_start().
 * Enable it with the `freertos` runtime feature (FUN_USE_FREERTOS=1);
 * fun_freertos.c then compiles the kernel and the port. Project options go
 * in an optional fun_freertos_config.h in the project folder.
 *
 * Port: the port owns one CPU line for the yield software interrupt
 * (FUN_IRQ_SOFTWARE0) and one for its tick timer (a per-target timer that is
 * not TIMG0, so fun_time.h can still be used). It installs its own vector that
 * saves the full integer frame on the interrupted task's stack, runs ISRs on
 * a dedicated stack through fun_irq_dispatch(), and switches task on the way
 * out of the outermost interrupt. FUN_IRQ_ALLOW_NESTING bindings still nest.
 * RV32 builds are soft-float; Xtensa adds full register-window/optional state
 * preservation (see freertos_xtensa.S). Not reentrant across cores. */
#ifndef FUN_FREERTOS_H
#define FUN_FREERTOS_H
#include "fun_interrupts.h"
#if !FUN_USE_FREERTOS
#error "Enable the freertos feature when using fun_freertos.h"
#endif
#if defined(ESP32FUN_ESP32)
#include "targets/rtos_tick_esp32.h"
#elif defined(ESP32FUN_ESP32S2)
#include "targets/rtos_tick_esp32s2.h"
#elif defined(ESP32FUN_ESP32S3)
#include "targets/rtos_tick_esp32s3.h"
#elif defined(ESP32FUN_ESP32C3)
#include "targets/rtos_tick_esp32c3.h"
#elif defined(ESP32FUN_ESP32C2)
#include "targets/rtos_tick_esp32c2.h"
#elif defined(ESP32FUN_ESP32C6)
#include "targets/rtos_tick_esp32c6.h"
#elif defined(ESP32FUN_ESP32H2)
#include "targets/rtos_tick_esp32h2.h"
#elif defined(ESP32FUN_ESP32C5)
#include "targets/rtos_tick_esp32c5.h"
#elif defined(ESP32FUN_ESP32P4)
#include "targets/rtos_tick_esp32p4.h"
#elif !defined(FUN_RUNTIME_HOST_MODEL)
#error "No FreeRTOS tick timer facts for this target yet"
#endif
#include "third_party/freertos/FreeRTOS.h"
#include "third_party/freertos/task.h"
#include "third_party/freertos/queue.h"
#include "third_party/freertos/semphr.h"
#include "third_party/freertos/timers.h"
#include "third_party/freertos/event_groups.h"
#include "third_party/freertos/stream_buffer.h"
#ifdef __cplusplus
extern "C" {
#endif

#if defined(__XTENSA__)
#include "freertos_xtensa_frame.h"
#endif
#ifndef FUN_RTOS_ISR_STACK_BYTES
#define FUN_RTOS_ISR_STACK_BYTES 2048
#endif

#if defined(__XTENSA__)
#define FUN_RTOS_DEFAULT_YIELD_LINE 2u
#if defined(ESP32FUN_ESP32S2)
#define FUN_RTOS_DEFAULT_TICK_LINE 10u /* S2 SYSTIMER has edge output */
#else
#define FUN_RTOS_DEFAULT_TICK_LINE 3u
#endif
#define FUN_RTOS_DEFAULT_ISR_LINE 19u
#if defined(ESP32FUN_ESP32S2)
#define FUN_RTOS_DEFAULT_STACK_WORDS(n) ((n) + 64u) /* no FP/PIE frame */
#else
#define FUN_RTOS_DEFAULT_STACK_WORDS(n) ((n) + 128u)
#endif
#else
#define FUN_RTOS_DEFAULT_YIELD_LINE 2u
#define FUN_RTOS_DEFAULT_TICK_LINE 5u
#define FUN_RTOS_DEFAULT_ISR_LINE 9u
#define FUN_RTOS_DEFAULT_STACK_WORDS(n) (n)
#endif

typedef struct {
    uint64_t switches, ticks, yields, interrupts;
    uint32_t maximum_nesting, assertions, last_assert_line;
    const char *last_assert_file;
    const char *overflowed_task;
    uint32_t isr_stack_free_bytes; /* never-written bytes left on the ISR stack */
} fun_rtos_statistics;

/* Main context, globally masked, after fun_irq_init(). Binds the yield and
 * tick sources at `priority` on two distinct free lines, then starts the
 * scheduler. Returns only on failure (BUSY: tick timer in use or a line taken;
 * STATE: interrupts not initialized; INVALID: bad lines/priority). */
int fun_rtos_start(unsigned yield_line, unsigned tick_line, unsigned priority);
void fun_rtos_statistics_get(fun_rtos_statistics *out);
/* Nonzero: assertions are counted and execution continues (tests only).
 * Zero (default): the first failed assertion masks interrupts and stops. */
extern volatile int fun_rtos_assert_continue;

#ifdef FUN_FREERTOS_IMPLEMENTATION
/* ---- Kernel, compiled unchanged ---------------------------------------- */
#include <string.h>
__attribute__((unused)) static size_t fun_rtos_strlen_(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }
#define strlen fun_rtos_strlen_
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wtype-limits"
#include "third_party/freertos/list.c"
#include "third_party/freertos/queue.c"
#include "third_party/freertos/tasks.c"
#include "third_party/freertos/timers.c"
#include "third_party/freertos/event_groups.c"
#include "third_party/freertos/stream_buffer.c"
#pragma GCC diagnostic pop
#undef strlen

/* ---- Port state --------------------------------------------------------- */
#define FUN_RTOS_REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
volatile uint32_t fun_rtos_switch_pending, fun_rtos_switches_low, fun_rtos_switches_high;
volatile uint32_t fun_rtos_nesting;          /* ISR nesting, maintained by the vector */
volatile int fun_rtos_assert_continue;
static UBaseType_t fun_rtos_critical_token_;
static volatile UBaseType_t fun_rtos_critical_ = 0xaaaaaaaau; /* no unmask before start */
static unsigned fun_rtos_yield_line_, fun_rtos_tick_line_, fun_rtos_priority_;
static volatile uint64_t fun_rtos_ticks_, fun_rtos_yields_, fun_rtos_interrupts_;
static volatile uint32_t fun_rtos_max_nesting_, fun_rtos_assertions_, fun_rtos_assert_line_;
static const char *volatile fun_rtos_assert_file_;
static const char *volatile fun_rtos_overflowed_;
/* These symbols are referenced by the inline assembly vector, outside LTO's
 * C call graph. Preserve their external names and out-of-line definitions. */
#if defined(__XTENSA__)
extern uint32_t __stack_top[], __stack_bottom[];
extern char fun_rtos_asm_stack_bytes;
#define fun_rtos_isr_stack ((uint32_t *)((uintptr_t)__stack_top - FUN_RTOS_ISR_STACK_BYTES))
#else
__attribute__((aligned(16), used, externally_visible)) uint32_t fun_rtos_isr_stack[FUN_RTOS_ISR_STACK_BYTES / 4];
#endif
#define FUN_RTOS_STR2_(x) #x
#define FUN_RTOS_STR_(x) FUN_RTOS_STR2_(x)

void fun_rtos_assert_failed(const char *file, int line)
{
    ++fun_rtos_assertions_; fun_rtos_assert_file_ = file; fun_rtos_assert_line_ = (uint32_t)line;
    if (fun_rtos_assert_continue) return;
    portDISABLE_INTERRUPTS();
    fun_printf("RTOS ASSERT %s:%d\n", file, line);
    for (;;) portNOP();
}

/* Task-level critical sections. Every blocking or task-only kernel call
 * passes through here, so a call from an interrupt handler (which must use
 * the FromISR API) is caught as an assertion. Inside a handler the section
 * never unmasks interrupts on exit. */
void vPortEnterCritical(void)
{
    UBaseType_t token = fun_rtos_mask_from_isr();
    if (!fun_rtos_critical_) fun_rtos_critical_token_ = token;
    configASSERT(!fun_rtos_nesting || fun_rtos_critical_ == 0xaaaaaaaau);
    ++fun_rtos_critical_;
}

void vPortExitCritical(void)
{
    configASSERT(fun_rtos_critical_);
    if (--fun_rtos_critical_ == 0 && !fun_rtos_nesting) fun_rtos_unmask_from_isr(fun_rtos_critical_token_);
}

UBaseType_t fun_rtos_mask_from_isr(void) { return (UBaseType_t)fun_irq_save(); }
void fun_rtos_unmask_from_isr(UBaseType_t state) { fun_irq_restore((fun_critical_token)state); }
BaseType_t fun_rtos_in_isr(void) { return fun_rtos_nesting != 0; }

static uint32_t fun_rtos_mie_(void)
{
    uint32_t s;
#if defined(__XTENSA__)
    __asm__ volatile("rsr %0,PS" : "=a"(s)); return (s & 15u) == 0;
#else
    __asm__ volatile("csrr %0, mstatus" : "=r"(s)); return s & 8u;
#endif
}

void vPortYield(void)
{
    if (fun_rtos_nesting) { fun_rtos_switch_pending = 1u; return; }
    fun_critical_token token = fun_irq_save();
    ++fun_rtos_yields_;
    fun_irq_restore(token);
    FUN_RTOS_REG(FUN_IRQ_SOFTWARE0) = 1u;
    portMEMORY_BARRIER();
    /* With interrupts enabled the switch happens before this returns: wait
     * for the handler to clear the request. Inside a critical section it is
     * taken when the section ends. */
    if (fun_rtos_mie_() && !fun_rtos_critical_)
        while (FUN_RTOS_REG(FUN_IRQ_SOFTWARE0) & 1u) {}
}

static void fun_rtos_yield_isr_(void *context)
{
    (void)context;
    FUN_RTOS_REG(FUN_IRQ_SOFTWARE0) = 0u;
    (void)FUN_RTOS_REG(FUN_IRQ_SOFTWARE0);
    fun_rtos_switch_pending = 1u;
}

static void fun_rtos_tick_isr_(void *context)
{
    (void)context;
#ifdef FUN_RTOS_TICK_TRACE_PIN
    fun_digital_write(FUN_RTOS_TICK_TRACE_PIN, 1);
#endif
    FUN_RTOS_REG(FUN_RTOS_TICK_INT_CLR) = FUN_RTOS_TICK_INT_TARGET0;
    (void)FUN_RTOS_REG(FUN_RTOS_TICK_INT_RAW);
#ifdef FUN_RTOS_TICK_TG
    FUN_RTOS_REG(FUN_RTOS_TICK_CONF) |= 1u << 10; /* autoreload clears alarm enable */
#endif
    ++fun_rtos_ticks_;
    if (xTaskIncrementTick() != pdFALSE) fun_rtos_switch_pending = 1u;
#ifdef FUN_RTOS_TICK_TRACE_PIN
    fun_digital_write(FUN_RTOS_TICK_TRACE_PIN, 0);
#endif
}

/* Called by the vector, outermost level, interrupts masked, on the ISR stack. */
__attribute__((used, externally_visible)) void fun_rtos_switch_context(void)
{
    configASSERT(fun_rtos_critical_ == 0);
    vTaskSwitchContext();
}

/* Called by the vector on every entry (before dispatch) for accounting. */
__attribute__((used, externally_visible)) void fun_rtos_enter_hook(uint32_t nesting)
{
    ++fun_rtos_interrupts_;
    if (nesting > fun_rtos_max_nesting_) fun_rtos_max_nesting_ = nesting;
}

static void fun_rtos_task_exit_(void)
{
    /* A task function that returns is deleted rather than left running. */
    vTaskDelete(NULL);
    for (;;) {}
}

#if defined(__XTENSA__)
#include "freertos_xtensa_port.h"
#else
/* Frame layout shared with fun_irq_entry: 36 words. */
enum { FUN_RTOS_FRAME = 144 };
StackType_t *pxPortInitialiseStack(StackType_t *top, TaskFunction_t code, void *parameters)
{
    extern char __global_pointer$[];
    uintptr_t sp = (uintptr_t)top & ~(uintptr_t)15u;
    uint32_t *frame = (uint32_t *)(sp - FUN_RTOS_FRAME);
    for (unsigned i = 0; i < FUN_RTOS_FRAME / 4; ++i) frame[i] = 0;
    frame[0] = (uint32_t)(uintptr_t)fun_rtos_task_exit_;   /* ra */
    frame[1] = (uint32_t)sp;                               /* sp after restore */
    frame[2] = (uint32_t)(uintptr_t)__global_pointer$;     /* gp */
    frame[9] = (uint32_t)(uintptr_t)parameters;            /* a0 */
    frame[31] = (uint32_t)(uintptr_t)code;                 /* mepc */
    frame[32] = 0x1880u;                                   /* mstatus: MPP=M, MPIE */
#ifdef FUN_IRQ_CLIC
    frame[33] = 0xb8000000u;                               /* mcause: interrupt, MPP=M, MPIE, MPIL 0 */
#endif
    return (StackType_t *)frame;
}

#endif

#include "freertos_tick_port.h"

extern const uint32_t fun_rtos_vector[];
void fun_rtos_start_first(void) __attribute__((noreturn));
static int fun_rtos_start_error_;

BaseType_t xPortStartScheduler(void)
{
#if defined(__XTENSA__)
    if ((uintptr_t)&fun_rtos_asm_stack_bytes != FUN_RTOS_ISR_STACK_BYTES ||
        (uintptr_t)__stack_top - (uintptr_t)__stack_bottom < FUN_RTOS_ISR_STACK_BYTES) {
        fun_rtos_start_error_ = FUN_RUNTIME_INVALID; return pdFALSE;
    }
#endif
    int r = fun_irq_bind(FUN_IRQ_SOFTWARE0_SOURCE, fun_rtos_yield_line_, fun_rtos_priority_,
                         fun_rtos_yield_isr_, 0, 0);
    int yield_bound = !r, tick_bound = 0;
    if (!r) r = fun_irq_bind(FUN_RTOS_TICK_SOURCE, fun_rtos_tick_line_, fun_rtos_priority_,
                             fun_rtos_tick_isr_, 0,
#if defined(FUN_RTOS_TICK_S2)
                             FUN_IRQ_EDGE
#else
                             0
#endif
                             );
    if (!r) { tick_bound = 1; r = fun_rtos_tick_start_(); }
    if (r) {
        if (yield_bound) (void)fun_irq_unbind(fun_rtos_yield_line_);
        if (tick_bound) (void)fun_irq_unbind(fun_rtos_tick_line_);
        fun_rtos_start_error_ = r; return pdFALSE;
    }
#ifdef FUN_RTOS_TICK_TRACE_PIN
    fun_pin_mode(FUN_RTOS_TICK_TRACE_PIN, FUN_OUTPUT);
    fun_digital_write(FUN_RTOS_TICK_TRACE_PIN, 0);
#endif
#if !defined(__XTENSA__)
    for (unsigned i = 0; i < FUN_RTOS_ISR_STACK_BYTES / 4; ++i) fun_rtos_isr_stack[i] = 0xa5a5a5a5u;
#endif
    fun_rtos_critical_ = 0; fun_rtos_nesting = 0; fun_rtos_switch_pending = 0;
#if defined(__XTENSA__)
    __asm__ volatile("wsr %0,VECBASE\n rsync" :: "a"(fun_rtos_vector) : "memory");
#elif defined(FUN_IRQ_CLIC)
    __asm__ volatile("csrw mtvec, %0\n fence.i" :: "r"((uintptr_t)fun_rtos_vector | 3u) : "memory");
#else
    __asm__ volatile("csrw mtvec, %0\n fence.i" :: "r"((uintptr_t)fun_rtos_vector | 1u) : "memory");
#endif
    fun_rtos_start_first();
}

void vPortEndScheduler(void) { configASSERT(0); }

int fun_rtos_start(unsigned yield_line, unsigned tick_line, unsigned priority)
{
    if (yield_line == tick_line || yield_line >= 32 || tick_line >= 32 || priority < 1 || priority > 7)
        return FUN_RUNTIME_INVALID;
    fun_critical_token token = fun_irq_save();
    if (token) { fun_irq_restore(token); return FUN_RUNTIME_BUSY; }
    fun_rtos_yield_line_ = yield_line; fun_rtos_tick_line_ = tick_line; fun_rtos_priority_ = priority;
    fun_rtos_start_error_ = FUN_RUNTIME_STATE;
    vTaskStartScheduler();
    return fun_rtos_start_error_;
}

void fun_rtos_statistics_get(fun_rtos_statistics *out)
{
    if (!out) return;
    UBaseType_t s = fun_rtos_mask_from_isr();
    unsigned untouched = 0;
    while (untouched < FUN_RTOS_ISR_STACK_BYTES / 4 && fun_rtos_isr_stack[untouched] == 0xa5a5a5a5u) ++untouched;
    *out = (fun_rtos_statistics){
        ((uint64_t)fun_rtos_switches_high << 32) | fun_rtos_switches_low, fun_rtos_ticks_,
        fun_rtos_yields_, fun_rtos_interrupts_, fun_rtos_max_nesting_, fun_rtos_assertions_,
        fun_rtos_assert_line_, fun_rtos_assert_file_, fun_rtos_overflowed_, untouched * 4u};
    fun_rtos_unmask_from_isr(s);
}

/* ---- Default hooks and static kernel memory (applications may override) - */
__attribute__((weak)) void vApplicationIdleHook(void)
{
#if defined(__XTENSA__)
    __asm__ volatile("waiti 0");
#else
    __asm__ volatile("wfi");
#endif
}
__attribute__((weak)) void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task; fun_rtos_overflowed_ = name;
    fun_rtos_assert_failed("stack overflow", 0);
}
void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack, configSTACK_DEPTH_TYPE *size)
{
    static StaticTask_t idle_tcb;
    static StackType_t idle_stack[configMINIMAL_STACK_SIZE] __attribute__((aligned(16)));
    *tcb = &idle_tcb; *stack = idle_stack; *size = configMINIMAL_STACK_SIZE;
}
void vApplicationGetTimerTaskMemory(StaticTask_t **tcb, StackType_t **stack, configSTACK_DEPTH_TYPE *size)
{
    static StaticTask_t timer_tcb;
    static StackType_t timer_stack[configTIMER_TASK_STACK_DEPTH] __attribute__((aligned(16)));
    *tcb = &timer_tcb; *stack = timer_stack; *size = configTIMER_TASK_STACK_DEPTH;
}

/* ---- Vector, entry and first-task start --------------------------------- */
#if !defined(__XTENSA__)
#if defined(ESP32FUN_ESP32C6) || defined(ESP32FUN_ESP32H2)
#define FUN_RTOS_CORE_RESERVED "0x98"
#else
#define FUN_RTOS_CORE_RESERVED "0"
#endif
#define FUN_RTOS_SAVE_REST \
    "sw ra,0(sp)\n sw gp,8(sp)\n sw tp,12(sp)\n sw t1,20(sp)\n sw t2,24(sp)\n" \
    "sw s0,28(sp)\n sw s1,32(sp)\n sw a0,36(sp)\n sw a1,40(sp)\n sw a2,44(sp)\n" \
    "sw a3,48(sp)\n sw a4,52(sp)\n sw a5,56(sp)\n sw a6,60(sp)\n sw a7,64(sp)\n" \
    "sw s2,68(sp)\n sw s3,72(sp)\n sw s4,76(sp)\n sw s5,80(sp)\n sw s6,84(sp)\n" \
    "sw s7,88(sp)\n sw s8,92(sp)\n sw s9,96(sp)\n sw s10,100(sp)\n sw s11,104(sp)\n" \
    "sw t3,108(sp)\n sw t4,112(sp)\n sw t5,116(sp)\n sw t6,120(sp)\n"
/* Exceptions (and reserved vector slots) go here with the interrupted
 * registers intact. A project may name its own handler, for example to print
 * a fault over the console; it must not rely on gp, which a task may use. */
#ifndef FUN_RTOS_EXCEPTION_TARGET
#define FUN_RTOS_EXCEPTION_TARGET "_trap"
#endif
__asm__(
#ifdef FUN_IRQ_CLIC
    "    .section .text.fun_rtos_vector,\"ax\",@progbits\n"
    "    .balign 64\n"
    "    .global fun_rtos_vector\n"
    "fun_rtos_vector:\n"
    "    csrrw t0,mscratch,t0\n"
    "    csrr t0,mcause\n"
    "    bltz t0,.Lfun_rtos_clic_irq\n"
    "    csrrw t0,mscratch,t0\n"
    "    j " FUN_RTOS_EXCEPTION_TARGET "\n"
    ".Lfun_rtos_clic_irq:\n"
    "    csrrw t0,mscratch,t0\n"
    "    addi sp,sp,-144\n"
    "    sw t0,16(sp)\n"
#else
    "    .section .text.fun_rtos_vector,\"ax\",@progbits\n"
    "    .balign 256\n"
    "    .option push\n"
    "    .option norvc\n"
    "    .global fun_rtos_vector\n"
    "fun_rtos_vector:\n"
    "    .set .Lfun_rtos_slot,0\n"
    "    .rept 32\n"
    "        .if (.Lfun_rtos_slot == 0) || ((.Lfun_rtos_slot >= 24) && (.Lfun_rtos_slot <= 27)) || ((1 << .Lfun_rtos_slot) & " FUN_RTOS_CORE_RESERVED ")\n"
    "            j " FUN_RTOS_EXCEPTION_TARGET "\n"
    "        .else\n"
    "            j fun_rtos_entry\n"
    "        .endif\n"
    "        .set .Lfun_rtos_slot,.Lfun_rtos_slot+1\n"
    "    .endr\n"
    "    .option pop\n"
    "fun_rtos_entry:\n"
    "    addi sp,sp,-144\n"
    "    sw t0,16(sp)\n"
#endif
    "fun_rtos_save:\n"
    FUN_RTOS_SAVE_REST
    "    addi t0,sp,144\n"
    "    sw t0,4(sp)\n"
    "    csrr t0,mepc\n"
    "    sw t0,124(sp)\n"
    "    csrr t0,mstatus\n"
    "    sw t0,128(sp)\n"
    "    csrr s0,mcause\n"
    "    sw s0,132(sp)\n"
    "    csrr t0,mtval\n"
    "    sw t0,136(sp)\n"
    "    .option push\n"
    "    .option norelax\n"
    "    la gp,__global_pointer$\n"
    "    .option pop\n"
    "    la t1,fun_rtos_nesting\n"
    "    lw s1,0(t1)\n"
    "    addi t2,s1,1\n"
    "    sw t2,0(t1)\n"
    "    bnez s1,1f\n"
    "    la t1,pxCurrentTCB\n"
    "    lw t1,0(t1)\n"
    "    sw sp,0(t1)\n"
    "    la sp,fun_rtos_isr_stack+" FUN_RTOS_STR_(FUN_RTOS_ISR_STACK_BYTES) "\n"
    "1:\n"
    "    addi a0,s1,1\n"
    "    call fun_rtos_enter_hook\n"
    "    mv a0,s0\n"
    "    call fun_irq_dispatch\n"
    "    csrci mstatus,8\n"
    "    la t1,fun_rtos_nesting\n"
    "    sw s1,0(t1)\n"
    "    bnez s1,fun_rtos_restore\n"
    "    la t1,fun_rtos_switch_pending\n"
    "    lw t2,0(t1)\n"
    "    beqz t2,2f\n"
    "    sw zero,0(t1)\n"
    "    call fun_rtos_switch_context\n"
    "2:\n"
    "    la t1,pxCurrentTCB\n"
    "    lw t1,0(t1)\n"
    "    lw sp,0(t1)\n"
    "fun_rtos_restore:\n"
    "    lw t0,124(sp)\n"
    "    csrw mepc,t0\n"
    "    lw t0,132(sp)\n"
    "    csrw mcause,t0\n"
    "    lw t0,136(sp)\n"
    "    csrw mtval,t0\n"
    "    lw t0,128(sp)\n"
    "    csrw mstatus,t0\n"
    "    lw ra,0(sp)\n lw gp,8(sp)\n lw tp,12(sp)\n lw t0,16(sp)\n lw t1,20(sp)\n lw t2,24(sp)\n"
    "    lw s0,28(sp)\n lw s1,32(sp)\n lw a0,36(sp)\n lw a1,40(sp)\n lw a2,44(sp)\n"
    "    lw a3,48(sp)\n lw a4,52(sp)\n lw a5,56(sp)\n lw a6,60(sp)\n lw a7,64(sp)\n"
    "    lw s2,68(sp)\n lw s3,72(sp)\n lw s4,76(sp)\n lw s5,80(sp)\n lw s6,84(sp)\n"
    "    lw s7,88(sp)\n lw s8,92(sp)\n lw s9,96(sp)\n lw s10,100(sp)\n lw s11,104(sp)\n"
    "    lw t3,108(sp)\n lw t4,112(sp)\n lw t5,116(sp)\n lw t6,120(sp)\n"
    "    lw sp,4(sp)\n"
    "    mret\n"
    "    .global fun_rtos_start_first\n"
    "fun_rtos_start_first:\n"
    "    csrci mstatus,8\n"
    "    la t1,pxCurrentTCB\n"
    "    lw t1,0(t1)\n"
    "    lw sp,0(t1)\n"
    "    j fun_rtos_restore\n"
    "    .text\n");
#endif /* RISC-V vector */
#endif /* FUN_FREERTOS_IMPLEMENTATION */

#ifdef __cplusplus
}
#endif
#endif

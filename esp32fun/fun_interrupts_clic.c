/* SPDX-License-Identifier: MIT */
/* CLIC backend for fun_interrupts.h (ESP32-C5 and ESP32-P4). Register facts from pinned
 * ESP-IDF clic_reg.h, interrupt_clic.h and interrupt_clic_ll.h: per-line
 * control word at CLIC_INT_CTRL_REG(line+16) with IP (bit 0), IE (bit 8),
 * ATTR (SHV bit 16, TRIG bits 17-18, MODE bits 22-23) and CTL (bits 24-31,
 * level in the top NLBITS); C5 uses the standard mintthresh CSR, P4 the
 * memory-mapped CLIC_INT_THRESH_REG; matrix routes take the
 * CPU interrupt id (line + 16). Ownership, bounded dispatch and restoration
 * follow the INTC/PLIC backend in fun_interrupts.c. All traps use the
 * non-vectored CLIC entry (mtvec mode 3, SHV clear). */
#include "fun_interrupts.h"
#if !defined(FUN_IRQ_CLIC)
#error "fun_interrupts_clic.c is the CLIC backend; use fun_interrupts.c"
#endif
#ifndef FUN_IRQ_READ
#define FUN_IRQ_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_IRQ_WRITE(a, v) (*(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v))
#endif
#define CTRL_ADDRESS(line) (FUN_IRQ_CLIC_CTRL + 4u * ((line) + FUN_IRQ_CLIC_OFFSET))
#define CTRL(line) FUN_IRQ_READ(CTRL_ADDRESS(line))
#define CTRL_SET(line, v) FUN_IRQ_WRITE(CTRL_ADDRESS(line), (v))
#define ROUTE(source, v) FUN_IRQ_WRITE(FUN_IRQ_MATRIX + 4u * (source), (v))
#define CLIC_IP 1u
#define CLIC_IE (1u << 8)
#define CLIC_ATTR_MASK (0xffu << 16)
#define CLIC_TRIG_EDGE (1u << 17)
#define CLIC_MODE_M (3u << 22)
#define CLIC_CTL_SHIFT 24u
#define LEVEL_BYTE(level) ((((level) & 7u) << (8u - FUN_IRQ_CLIC_NLBITS)) | ((1u << (8u - FUN_IRQ_CLIC_NLBITS)) - 1u))
#ifndef FUN_IRQ_CLIC_NLBITS_SHIFT
#define FUN_IRQ_CLIC_NLBITS_SHIFT 0u
#endif
#define CONFIG_MNLBITS_MASK (0xfu << FUN_IRQ_CLIC_NLBITS_SHIFT)

#ifndef FUN_IRQ_VECTOR_GET
static uintptr_t vector_get(void)
{ uintptr_t value; __asm__ volatile("csrr %0, mtvec" : "=r"(value)); return value; }
static void vector_set(uintptr_t value)
{ __asm__ volatile("csrw mtvec, %0\n fence.i" :: "r"(value) : "memory"); }
#ifdef FUN_IRQ_CLIC_THRESHOLD_REG
/* Non-standard CLIC (P4): raw register value, level byte in the top bits. A
 * read back completes the write before the caller proceeds, as in IDF. */
static uint32_t threshold_get(void) { return FUN_IRQ_READ(FUN_IRQ_CLIC_THRESHOLD_REG); }
static void threshold_set(uint32_t value)
{ FUN_IRQ_WRITE(FUN_IRQ_CLIC_THRESHOLD_REG, value); (void)FUN_IRQ_READ(FUN_IRQ_CLIC_THRESHOLD_REG); __asm__ volatile("fence iorw, iorw" ::: "memory"); }
#else
static uint32_t threshold_get(void)
{ uint32_t value; __asm__ volatile("csrr %0, 0x347" : "=r"(value)); return value; }
static void threshold_set(uint32_t value)
{ __asm__ volatile("csrw 0x347, %0\n fence iorw, iorw" :: "r"(value) : "memory"); }
#endif
#define FUN_IRQ_VECTOR_GET() vector_get()
#define FUN_IRQ_VECTOR_SET(v) vector_set(v)
#define FUN_IRQ_THRESHOLD_GET() threshold_get()
#define FUN_IRQ_THRESHOLD_SET(v) threshold_set(v)
#endif
#ifdef FUN_IRQ_CLIC_THRESHOLD_REG
#define THRESHOLD_VALUE(level) ((uint32_t)LEVEL_BYTE(level) << FUN_IRQ_CLIC_THRESHOLD_SHIFT)
#else
#define THRESHOLD_VALUE(level) ((uint32_t)LEVEL_BYTE(level))
#endif

extern const uint32_t fun_clic_vector[];
static struct {
    unsigned initialized, depth;
    uintptr_t vector;
    uint32_t clock, config, threshold, routes[FUN_IRQ_SOURCES], control[32];
    struct { fun_irq_handler handler; void *context; unsigned source, flags; } slot[32];
    fun_irq_statistics statistics;
} irq;

static void ack_edge(unsigned line)
{
    /* Standard CLIC: write 0 to clicintip to clear a stale edge pending bit.
     * Writing 1 pends the interrupt again (older IDF rv_utils_intr_edge_ack
     * bug, fixed in ESP-IDF d4090d3318). */
    CTRL_SET(line, CTRL(line) & ~CLIC_IP);
}

static void fault(unsigned line, unsigned reason)
{
    irq.statistics.faults |= reason; irq.statistics.last_fault_line = line;
    if (line < 32) CTRL_SET(line, CTRL(line) & ~CLIC_IE);
}

int fun_irq_init(void)
{
    fun_critical_token token = fun_irq_save();
    if (irq.initialized || token) { fun_irq_restore(token); return FUN_RUNTIME_BUSY; }
    irq.vector = FUN_IRQ_VECTOR_GET(); irq.clock = FUN_IRQ_READ(FUN_IRQ_CLOCK);
    irq.config = FUN_IRQ_READ(FUN_IRQ_CLIC_BASE); irq.threshold = FUN_IRQ_THRESHOLD_GET();
    FUN_IRQ_WRITE(FUN_IRQ_CLOCK, irq.clock | 1u);
    for (unsigned i = 0; i < 32; ++i) {
        irq.control[i] = CTRL(i);
        CTRL_SET(i, irq.control[i] & ~(CLIC_IE | CLIC_IP));
        irq.slot[i].handler = 0; irq.slot[i].source = FUN_IRQ_SOURCES;
    }
    for (unsigned i = 0; i < FUN_IRQ_SOURCES; ++i) {
        irq.routes[i] = FUN_IRQ_READ(FUN_IRQ_MATRIX + 4u * i);
        ROUTE(i, FUN_IRQ_DISABLED_LINE + FUN_IRQ_CLIC_OFFSET);
    }
    /* Machine-mode level bits: NLBITS of the 8 control bits carry the level. */
    FUN_IRQ_WRITE(FUN_IRQ_CLIC_BASE, (irq.config & ~CONFIG_MNLBITS_MASK) | (FUN_IRQ_CLIC_NLBITS << FUN_IRQ_CLIC_NLBITS_SHIFT));
    irq.statistics = (fun_irq_statistics){0}; irq.depth = 0;
    FUN_IRQ_THRESHOLD_SET(THRESHOLD_VALUE(FUN_IRQ_IDLE_THRESHOLD));
    FUN_IRQ_VECTOR_SET((uintptr_t)fun_clic_vector | 3u);
    irq.initialized = 1; fun_irq_restore(token); return FUN_RUNTIME_OK;
}

int fun_irq_deinit(void)
{
    fun_critical_token token = fun_irq_save();
    if (!irq.initialized || irq.depth) { fun_irq_restore(token); return FUN_RUNTIME_STATE; }
    for (unsigned i = 0; i < 32; ++i) CTRL_SET(i, CTRL(i) & ~CLIC_IE);
    for (unsigned i = 0; i < FUN_IRQ_SOURCES; ++i) ROUTE(i, irq.routes[i]);
    FUN_IRQ_VECTOR_SET(irq.vector);
    FUN_IRQ_THRESHOLD_SET(irq.threshold);
    FUN_IRQ_WRITE(FUN_IRQ_CLIC_BASE, irq.config);
    for (unsigned i = 0; i < 32; ++i) CTRL_SET(i, irq.control[i] & ~CLIC_IP);
    FUN_IRQ_WRITE(FUN_IRQ_CLOCK, (FUN_IRQ_READ(FUN_IRQ_CLOCK) & ~1u) | (irq.clock & 1u));
    irq.initialized = 0; fun_irq_restore(0); return FUN_RUNTIME_OK;
}

int fun_irq_global_enable(void)
{
    if (!irq.initialized) return FUN_RUNTIME_STATE;
    fun_irq_restore(8u); return FUN_RUNTIME_OK;
}

int fun_irq_bind(unsigned source, unsigned line, unsigned priority,
                 fun_irq_handler handler, void *context, unsigned flags)
{
    if (source >= FUN_IRQ_SOURCES || line >= 32 || ((UINT32_C(1) << line) & FUN_IRQ_RESERVED) ||
        priority < 1 || priority > 7 || !handler || (flags & ~3u)) return FUN_RUNTIME_INVALID;
    fun_critical_token token = fun_irq_save(); int result = FUN_RUNTIME_OK;
    if (!irq.initialized) result = FUN_RUNTIME_STATE;
    else if (irq.depth) result = FUN_RUNTIME_BUSY;
    else if (irq.slot[line].handler) result = FUN_RUNTIME_BUSY;
    else for (unsigned i = 0; i < 32; ++i)
        if (irq.slot[i].handler && irq.slot[i].source == source) result = FUN_RUNTIME_BUSY;
    if (!result) {
        irq.slot[line].handler = handler; irq.slot[line].context = context;
        irq.slot[line].source = source; irq.slot[line].flags = flags;
        /* Disabled while configured: M-mode, non-vectored, trigger, level. */
        CTRL_SET(line, ((uint32_t)LEVEL_BYTE(priority) << CLIC_CTL_SHIFT) | CLIC_MODE_M |
                       ((flags & FUN_IRQ_EDGE) ? CLIC_TRIG_EDGE : 0u));
        if (flags & FUN_IRQ_EDGE) ack_edge(line);
        ROUTE(source, line + FUN_IRQ_CLIC_OFFSET);
        CTRL_SET(line, CTRL(line) | CLIC_IE);
    }
    fun_irq_restore(token); return result;
}

int fun_irq_unbind(unsigned line)
{
    if (line >= 32) return FUN_RUNTIME_INVALID;
    fun_critical_token token = fun_irq_save(); int result = FUN_RUNTIME_OK;
    if (!irq.initialized || !irq.slot[line].handler) result = FUN_RUNTIME_STATE;
    else if (irq.depth) result = FUN_RUNTIME_BUSY;
    else {
        CTRL_SET(line, CTRL(line) & ~CLIC_IE);
        ROUTE(irq.slot[line].source, FUN_IRQ_DISABLED_LINE + FUN_IRQ_CLIC_OFFSET);
        if (irq.slot[line].flags & FUN_IRQ_EDGE) ack_edge(line);
        irq.slot[line].handler = 0; irq.slot[line].source = FUN_IRQ_SOURCES;
    }
    fun_irq_restore(token); return result;
}

int fun_irq_statistics_get(fun_irq_statistics *out)
{
    if (!out) return FUN_RUNTIME_INVALID;
    fun_critical_token token = fun_irq_save(); *out = irq.statistics;
    fun_irq_restore(token); return FUN_RUNTIME_OK;
}

int fun_irq_in_handler(void)
{
    fun_critical_token token = fun_irq_save(); int result = irq.depth != 0;
    fun_irq_restore(token); return result;
}

static fun_critical_token critical_enter(void *context) { (void)context; return fun_irq_save(); }
static void critical_leave(void *context, fun_critical_token token) { (void)context; fun_irq_restore(token); }
fun_critical_section fun_irq_critical_section(void)
{ return (fun_critical_section){critical_enter, critical_leave, 0}; }

/* Called only by the complete-register assembly entry; MIE is clear. CLIC
 * mcause: bit 31 interrupt, bits 11:0 the interrupt id, MPIL in 23:16. The
 * hardware already raised the current level to this line's level, so nesting
 * admits only strictly higher levels; mret restores the level from MPIL. */
void fun_irq_dispatch(uint32_t cause)
{
    unsigned id = cause & 0xfffu;
    unsigned line = id - FUN_IRQ_CLIC_OFFSET;
    if (!(cause & 0x80000000u) || id < FUN_IRQ_CLIC_OFFSET || line >= 32) { fault(32, FUN_IRQ_FAULT_CAUSE); return; }
    if (!irq.initialized || !irq.slot[line].handler) { fault(line, FUN_IRQ_FAULT_UNHANDLED); return; }
    if (irq.depth >= 4) { fault(line, FUN_IRQ_FAULT_DEPTH); return; }
    ++irq.depth; if (irq.depth > irq.statistics.maximum_depth) irq.statistics.maximum_depth = irq.depth;
    ++irq.statistics.calls[line]; unsigned flags = irq.slot[line].flags;
    fun_irq_handler handler = irq.slot[line].handler; void *context = irq.slot[line].context;
    if (flags & FUN_IRQ_EDGE) ack_edge(line);
    if (flags & FUN_IRQ_ALLOW_NESTING) fun_irq_restore(8u);
    handler(context);
    (void)fun_irq_save();
    if (!(flags & FUN_IRQ_EDGE) && (CTRL(line) & CLIC_IE)) {
        /* As in fun_interrupts.c: a level source still asserted after a
         * bounded settling window is disabled and reported, not re-entered. */
        unsigned source = irq.slot[line].source; uint32_t pending = 0;
        for (unsigned budget = 0; budget < 32; ++budget) {
            pending = FUN_IRQ_READ(FUN_IRQ_SOURCE_STATUS + 4u * (source / 32u)) & (UINT32_C(1) << (source % 32u));
            if (!pending) break;
        }
        if (pending) fault(line, FUN_IRQ_FAULT_STUCK);
    }
    --irq.depth;
}

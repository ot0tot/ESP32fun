/* SPDX-License-Identifier: MIT
 * fun_async.h backend for ESP32-C3 ADC continuous block capture over GDMA.
 *
 * Wraps the register sequence in fun_adc_dma.h as a non-blocking cooperative
 * operation with caller-owned descriptor storage and fun_resource exclusivity.
 * Call fun_adc_dma_init() before starting operations, and pass shared
 * fun_resource objects for GDMA channel pair 0 and ADC1.
 */
#ifndef FUN_ASYNC_ADC_DMA_H
#define FUN_ASYNC_ADC_DMA_H
#include "fun_async.h"
#ifndef FUN_ASYNC_DMA_HOST_MODEL
#include "fun_adc_dma.h"
#endif

typedef struct {
    uint32_t *samples;
    unsigned count;
    fun_dma_desc rx; /* owned by hardware while op is ACTIVE */
} fun_async_adc_dma;

static inline int fun_async_adc_dma_start_(fun_async_op *op)
{
    fun_async_adc_dma *t = (fun_async_adc_dma *)op->context;
    if (!t || !t->count || t->count > FUN_DMA_MAX_BYTES / 4u ||
        !fun_dma_ram(t, sizeof(*t)) ||
        fun_dma_overlap((uintptr_t)t, sizeof(*t), (uintptr_t)t->samples, t->count * 4u) ||
        fun_dma_descriptor(&t->rx, t->samples, t->count * 4u, 0, 1))
        return FUN_DMA_INVALID;
    FUN_ADC_REG(0x04) &= ~FUN_BIT(24);
    /* C3 erratum: sweep EOF threshold through its previous value to clear counter. */
    unsigned previous = FUN_ADC_REG(0x50) & 0xffffu;
    FUN_ADC_REG(0x50) &= ~FUN_BIT(31);
    for (unsigned i = 0; i <= previous; ++i) FUN_ADC_REG(0x50) = i;
    FUN_ADC_REG(0x50) = t->count;
    fun_dma_reset();
    FUN_GDMA_IN_PERIPHERAL = 8; /* ADC */
    fun_dma_fence();
    FUN_GDMA_IN_LINK = ((uint32_t)(uintptr_t)&t->rx & 0xfffffu) | FUN_BIT(22);
    FUN_ADC_REG(0x50) |= FUN_BIT(31);
    FUN_ADC_REG(0x04) |= FUN_BIT(24);
    return 0;
}

static inline int fun_async_adc_dma_poll_(fun_async_op *op)
{
    fun_async_adc_dma *t = (fun_async_adc_dma *)op->context;
    unsigned status = FUN_GDMA_RAW;
    if (status & FUN_GDMA_ERRORS) return FUN_DMA_ERROR;
    if (!(status & FUN_GDMA_RX_EOF)) return FUN_ASYNC_PENDING;
    fun_dma_fence(); /* observe descriptor writeback after RX_EOF */
    if (t->rx.control & FUN_DMA_OWNER) return FUN_ASYNC_PENDING;
    FUN_ADC_REG(0x04) &= ~FUN_BIT(24);
    FUN_ADC_REG(0x50) &= ~FUN_BIT(31);
    fun_dma_reset();
    if (((t->rx.control >> 12) & 4095u) != t->count * 4u)
        return FUN_DMA_ERROR;
    op->transferred = (size_t)t->count * 4u;
    return 0;
}

static inline void fun_async_adc_dma_cancel_(fun_async_op *op)
{
    (void)op;
    FUN_ADC_REG(0x04) &= ~FUN_BIT(24);
    FUN_ADC_REG(0x50) &= ~FUN_BIT(31);
    fun_dma_reset();
    op->transferred = 0;
}

static const fun_async_backend fun_async_adc_dma_backend = {
    fun_async_adc_dma_start_, fun_async_adc_dma_poll_, fun_async_adc_dma_cancel_
};
#endif

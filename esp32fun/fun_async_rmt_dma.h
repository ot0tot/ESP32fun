/* SPDX-License-Identifier: MIT
 * fun_async.h backend for ESP32-S3 RMT pulse-duration capture over GDMA.
 *
 * Wraps the register sequence in fun_rmt_dma.h and fun_rmt_dma_status.h as a
 * non-blocking cooperative operation with caller-owned descriptor storage and
 * fun_resource exclusivity. Call fun_rmt_dma_init() before starting operations
 * and pass shared fun_resource objects for GDMA channel pair 0 and RMT.
 *
 * On FUN_ASYNC_DONE, op->transferred holds the captured byte count (a multiple
 * of four; symbol count is op->transferred / 4u).
 */
#ifndef FUN_ASYNC_RMT_DMA_H
#define FUN_ASYNC_RMT_DMA_H
#include "fun_async.h"
#include "fun_rmt_dma_status.h"
#ifndef FUN_ASYNC_DMA_HOST_MODEL
#include "fun_rmt_dma.h"
#endif

typedef struct {
    uint32_t *symbols;
    unsigned capacity;
    fun_dma_desc rx; /* owned by hardware while op is ACTIVE */
} fun_async_rmt_dma;

static inline int fun_async_rmt_dma_start_(fun_async_op *op)
{
    fun_async_rmt_dma *t = (fun_async_rmt_dma *)op->context;
    if (!t || !t->capacity || t->capacity > FUN_DMA_MAX_BYTES / 4u ||
        !fun_dma_ram(t, sizeof(*t)) ||
        fun_dma_overlap((uintptr_t)t, sizeof(*t), (uintptr_t)t->symbols, t->capacity * 4u) ||
        fun_dma_descriptor(&t->rx, t->symbols, t->capacity * 4u, 0, 1))
        return FUN_DMA_INVALID;
    FUN_RMT_RX_CONF1 = FUN_BIT(13) | FUN_BIT(3) | FUN_BIT(1) | FUN_BIT(2) | FUN_BIT(14);
    FUN_RMT_RX_CONF1 = FUN_BIT(13) | FUN_BIT(3);
    FUN_RMT_REG(0x7c) = 0xffffffffu;
    fun_dma_reset();
    FUN_GDMA_IN_PERIPHERAL = 9; /* RMT */
    fun_dma_fence();
    FUN_GDMA_IN_LINK = ((uint32_t)(uintptr_t)&t->rx & 0xfffffu) | FUN_BIT(22);
    FUN_RMT_RX_CONF1 |= 1u | FUN_BIT(15);
    return 0;
}

static inline int fun_async_rmt_dma_poll_(fun_async_op *op)
{
    fun_async_rmt_dma *t = (fun_async_rmt_dma *)op->context;
    unsigned dma = FUN_GDMA_REG(0x08); /* S3 RX raw flags */
    unsigned rmt = FUN_RMT_REG(0x70);
    fun_dma_fence(); /* observe descriptor writeback after interrupt status */
    int state = fun_rmt_dma_poll(dma, rmt, t->rx.control, t->capacity * 4u);
    if (state == FUN_RMT_POLL_ERROR) return FUN_DMA_ERROR;
    if (state != FUN_RMT_POLL_READY) return FUN_ASYNC_PENDING;
    FUN_RMT_RX_CONF1 = (FUN_RMT_RX_CONF1 & ~1u) | FUN_BIT(15);
    fun_dma_reset();
    unsigned bytes = (t->rx.control >> 12) & 4095u;
    if ((t->rx.control & FUN_DMA_OWNER) || !bytes || bytes > t->capacity * 4u || (bytes & 3u))
        return FUN_DMA_ERROR;
    op->transferred = bytes;
    return 0;
}

static inline void fun_async_rmt_dma_cancel_(fun_async_op *op)
{
    FUN_RMT_RX_CONF1 = (FUN_RMT_RX_CONF1 & ~1u) | FUN_BIT(15);
    fun_dma_reset();
    op->transferred = 0;
}

static const fun_async_backend fun_async_rmt_dma_backend = {
    fun_async_rmt_dma_start_, fun_async_rmt_dma_poll_, fun_async_rmt_dma_cancel_
};
#endif

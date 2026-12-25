/* SPDX-License-Identifier: MIT
 * fun_async.h backends for the ESP32-C3/S3 GDMA engine: SPI2 full-duplex
 * transfers and memory-to-memory copies. The register sequence is the one in
 * fun_dma.h, split at the point where the synchronous calls wait.
 *
 * The scheduler adds no hardware: targets without a fun_dma.h backend have no
 * DMA here either. Use the bounded polling SPI in fun_async_bus.h there.
 */
#ifndef FUN_ASYNC_DMA_H
#define FUN_ASYNC_DMA_H
#include "fun_async.h"
#include "fun_dma.h"

/* Both backends drive GDMA channel pair 0. Pass one shared fun_resource for
 * that pair to every operation that uses it, and one for SPI2 with its pins.
 * Without the shared resource a second start would reset a running transfer.
 *
 * Descriptors and buffers follow fun_dma.h: word-aligned internal DRAM,
 * lengths in multiples of four. They belong to the hardware from a successful
 * start until the operation leaves ACTIVE. On success transferred is the byte
 * count. After cancel, timeout or an engine error it is zero: the engine was
 * stopped mid-list and no receive prefix is declared valid. */
typedef struct {
    fun_dma_desc *tx, *rx;
    unsigned tx_count, rx_count;
    unsigned clock, mosi, miso, select, divider; /* as given to fun_spi_dma_init */
    unsigned wanted, bytes;
} fun_async_spi_dma;

static inline int fun_async_spi_dma_start_(fun_async_op *op)
{
    fun_async_spi_dma *t = (fun_async_spi_dma *)op->context;
    if (!t) return FUN_DMA_INVALID;
    if (t->divider < 2u || t->divider > 64u || (t->divider & 1u) ||
        !fun_pin_valid(t->clock) || !fun_pin_valid(t->mosi) ||
        !fun_pin_valid(t->miso) || !fun_pin_valid(t->select) ||
        t->clock == t->mosi || t->clock == t->miso || t->clock == t->select ||
        t->mosi == t->miso || t->mosi == t->select || t->miso == t->select)
        return FUN_DMA_INVALID;
    unsigned mhz = fun_cpu_mhz();
    if (!mhz) return FUN_DMA_INVALID;
    fun_dma_desc *tx = t->tx, *rx = t->rx;
    int bytes = fun_dma_validate(tx, t->tx_count, 0);
    if (bytes < 0 || bytes > 32768 ||
        (rx ? fun_dma_validate(rx, t->rx_count, 1) != bytes || !fun_dma_lists_disjoint(tx, rx)
            : t->rx_count != 0)) return FUN_DMA_INVALID;
    FUN_SPI2_INT_CLEAR = 0x7fff;
    unsigned conf = FUN_BIT(28) | (rx ? FUN_BIT(27) | FUN_BIT(21) : 0u);
    FUN_SPI2_DMA_CONF = conf | FUN_BIT(31) | FUN_BIT(29);
    FUN_SPI2_DMA_CONF = conf;
    FUN_SPI2_USER = FUN_BIT(27) | (rx ? FUN_BIT(28) | 1u : 0u);
    FUN_SPI2_REG(0x1c) = (unsigned)bytes * 8u - 1u;
    fun_dma_start(tx, rx, 0);
    FUN_SPI2_COMMAND = FUN_SPI2_UPDATE;
    /* Clock-domain synchronization: bounded to 1 ms, as in fun_dma.h. */
    unsigned start = fun_cycle_count(), budget = mhz * 1000u;
    while (FUN_SPI2_COMMAND & FUN_SPI2_UPDATE) {
        if ((unsigned)(fun_cycle_count() - start) >= budget) {
            fun_dma_reset();
            return FUN_DMA_TIMEOUT;
        }
    }
    t->bytes = (unsigned)bytes;
    t->wanted = FUN_GDMA_TX_EOF | (rx ? FUN_GDMA_RX_EOF : 0u);
    fun_digital_write(t->select, 0);
    FUN_SPI2_COMMAND = FUN_SPI2_START;
    return 0;
}

static inline int fun_async_spi_dma_poll_(fun_async_op *op)
{
    fun_async_spi_dma *t = (fun_async_spi_dma *)op->context;
    unsigned status = FUN_GDMA_RAW;
    if ((status & FUN_GDMA_ERRORS) || (FUN_SPI2_INT_RAW & 3u)) return FUN_DMA_ERROR;
    /* DMA EOF alone is too early to release CS: also need SPI TRANS_DONE. */
    if ((status & t->wanted) != t->wanted || !(FUN_SPI2_INT_RAW & FUN_SPI2_DONE))
        return FUN_ASYNC_PENDING;
    fun_dma_fence();
    fun_dma_reset();
    fun_digital_write(t->select, 1);
    op->transferred = t->bytes;
    return 0;
}

/* Abort SPI2 before the buffers return to the caller, then restore the
 * configuration so the next start works without another init call. */
static inline void fun_async_spi_dma_cancel_(fun_async_op *op)
{
    fun_async_spi_dma *t = (fun_async_spi_dma *)op->context;
    FUN_REG(FUN_DMA_SPI_RESET) |= FUN_BIT(6);
    FUN_REG(FUN_DMA_SPI_RESET) &= ~FUN_BIT(6);
    fun_dma_reset();
    fun_digital_write(t->select, 1);
    /* fun_async.h overwrites op->result after cancel(), and start_() validates
     * pins and divider before hardware is touched. */
    (void)fun_spi_dma_init(t->clock, t->mosi, t->miso, t->select, t->divider);
    op->transferred = 0;
}

static const fun_async_backend fun_async_spi_dma_backend = {
    fun_async_spi_dma_start_, fun_async_spi_dma_poll_, fun_async_spi_dma_cancel_
};

/* Streaming copy between disjoint descriptor lists; see fun_dma_copy(). */
typedef struct {
    fun_dma_desc *tx, *rx;
    unsigned tx_count, rx_count;
    unsigned bytes;
} fun_async_dma_copy;

static inline int fun_async_dma_copy_start_(fun_async_op *op)
{
    fun_async_dma_copy *t = (fun_async_dma_copy *)op->context;
    if (!t) return FUN_DMA_INVALID;
    int bytes = fun_dma_validate(t->tx, t->tx_count, 0);
    if (bytes < 0 || fun_dma_validate(t->rx, t->rx_count, 1) != bytes ||
        !fun_dma_lists_disjoint(t->tx, t->rx)) return FUN_DMA_INVALID;
    t->bytes = (unsigned)bytes;
    fun_dma_start(t->tx, t->rx, 1);
    return 0;
}

static inline int fun_async_dma_copy_poll_(fun_async_op *op)
{
    fun_async_dma_copy *t = (fun_async_dma_copy *)op->context;
    unsigned status = FUN_GDMA_RAW, wanted = FUN_GDMA_RX_EOF | FUN_GDMA_TX_EOF;
    if (status & FUN_GDMA_ERRORS) return FUN_DMA_ERROR;
    if ((status & wanted) != wanted) return FUN_ASYNC_PENDING;
    fun_dma_fence();
    fun_dma_reset();
    op->transferred = t->bytes;
    return 0;
}

static inline void fun_async_dma_copy_cancel_(fun_async_op *op)
{
    fun_dma_reset();
    op->transferred = 0;
}

static const fun_async_backend fun_async_dma_copy_backend = {
    fun_async_dma_copy_start_, fun_async_dma_copy_poll_, fun_async_dma_copy_cancel_
};
#endif

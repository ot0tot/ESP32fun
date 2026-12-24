/* SPDX-License-Identifier: MIT
 * fun_async.h backends for the UART1/UHCI0 DMA transport in fun_uart_dma.h:
 * ESP32-C3 (GDMA pair 0) and classic ESP32 (integrated UHCI UDMA). The
 * register sequences are those of fun_uart_dma_send/receive, split where the
 * synchronous calls wait. Call fun_uart_dma_init() once before the first start.
 *
 * Other targets have no UART DMA backend yet; use fun_async_console_* or a
 * polled UART there. The scheduler adds no hardware.
 */
#ifndef FUN_ASYNC_UART_DMA_H
#define FUN_ASYNC_UART_DMA_H
#include "fun_async.h"
#include "fun_uart_dma.h"

/* Resources: pass one fun_resource for UART1 + UHCI0 + their pins. On the C3
 * also pass the fun_resource shared by every GDMA pair 0 user (fun_async_dma.h),
 * since a start resets that pair.
 *
 * One operation sends `tx_length` bytes from `tx`, receives one packet of up
 * to `rx_capacity` bytes into `rx`, or both at once (full duplex, as needed
 * for a TX-to-RX loopback); set the unused side's pointer to null. The
 * descriptors live in the context, so the context itself must be in internal
 * DMA-capable RAM (a static or stack object, not flash or PSRAM). Buffers
 * belong to the hardware from a successful start until the operation leaves
 * ACTIVE. The C3 receive capacity must be a multiple of four; classic ESP32
 * needs four spare bytes, so its largest packet is rx_capacity - 4.
 *
 * A start that receives first discards whatever is waiting in the UART RX
 * FIFO, so bytes that arrive before the start are not part of the packet.
 *
 * The operation finishes when the last sent bit has left the FIFO and the
 * receive packet ended at the idle delimiter (four character times) or filled
 * the buffer. On success transferred is sent + received bytes and `received`
 * holds the packet length. After cancel, timeout or an error transferred and
 * received are zero: the engine was stopped mid-descriptor and no prefix is
 * declared valid. A stopped receive discards the partial packet and the UART
 * RX FIFO, as fun_uart_dma_receive() does on error. */
typedef struct {
    fun_dma_desc tx_desc, rx_desc;
    const void *tx;
    void *rx;
    unsigned tx_length, rx_capacity;
    unsigned received;
} fun_async_uart_dma;

static inline int fun_async_uart_dma_check_(fun_async_uart_dma *t)
{
    if (!t || (!t->tx && !t->rx) || !fun_dma_ram(t, sizeof(*t))) return FUN_DMA_INVALID;
    if (t->rx) {
#ifdef ESP32FUN_ESP32
        if (t->rx_capacity < 8) return FUN_DMA_INVALID;
#endif
        if (fun_dma_overlap((uintptr_t)t, sizeof(*t), (uintptr_t)t->rx, t->rx_capacity) ||
            fun_dma_descriptor(&t->rx_desc, t->rx, t->rx_capacity, 0, 1)) return FUN_DMA_INVALID;
    }
    if (t->tx) {
        unsigned capacity = (t->tx_length + 3u) & ~3u;
        if (!t->tx_length || t->tx_length > FUN_DMA_MAX_BYTES || !fun_dma_ram((void *)t->tx, capacity) ||
            fun_dma_overlap((uintptr_t)t, sizeof(*t), (uintptr_t)t->tx, capacity) ||
            (t->rx && fun_dma_overlap((uintptr_t)t->rx, t->rx_capacity,
                                      (uintptr_t)t->tx, capacity))) return FUN_DMA_INVALID;
        t->tx_desc.control = FUN_DMA_OWNER | FUN_DMA_EOF | (t->tx_length << 12) | capacity;
        t->tx_desc.buffer = (uint32_t)(uintptr_t)t->tx;
        t->tx_desc.next = 0;
    }
    return 0;
}

#ifdef ESP32FUN_ESP32
#define FUN_ASYNC_UART_TX_DONE FUN_UART_UDMA_TX_EOF
#define FUN_ASYNC_UART_RX_DONE FUN_UART_UDMA_RX_EOF
static inline int fun_async_uart_tx_busy_(void)
{
    return (FUN_UART1_REG(0x1c) & ((255u << 16) | (15u << 24))) != 0;
}
static inline void fun_async_uart_arm_(fun_dma_desc *tx, fun_dma_desc *rx)
{
    fun_uart_dma_stop();
    /* A cancelled send can still shift out a byte that lands in the RX FIFO
     * after the abort; left there it puts every later packet one behind. */
    if (rx) (void)fun_uart_dma_discard_rx();
    FUN_UART1_REG(0x10) = 0x7ffff;
    if (rx) fun_uart_dma_start_receive(rx); /* includes the fence */
    else fun_dma_fence();
    if (tx) FUN_UHCI_REG(0x24) = ((uint32_t)(uintptr_t)tx & 0xfffffu) | FUN_BIT(29);
}
static inline void fun_async_uart_halt_(void) { fun_uart_dma_stop(); }
static inline unsigned fun_async_uart_rx_limit_(unsigned capacity) { return capacity - 4u; }
static inline void fun_async_uart_abort_(int tx, int rx)
{
    fun_uart_dma_stop();
    if (tx) {
        /* As in fun_uart_dma_send: this FIFO reset also resets UART2. */
        FUN_UART1_REG(0x20) |= FUN_BIT(18);
        FUN_UART1_REG(0x20) &= ~FUN_BIT(18);
    }
    if (rx) (void)fun_uart_dma_discard_rx();
}
#else
#define FUN_ASYNC_UART_TX_DONE FUN_GDMA_TX_EOF
#define FUN_ASYNC_UART_RX_DONE FUN_GDMA_RX_EOF
static inline int fun_async_uart_tx_busy_(void)
{
    return (FUN_UART1_REG(0x1c) & (0x3ffu << 16)) || (FUN_UART1_REG(0x6c) & (15u << 4));
}
static inline void fun_async_uart_rx_flush_(void)
{
    /* A cancelled send can still shift out a byte or two that land in the RX
     * FIFO after the abort. Left there, UHCI delivers them as the next packet
     * and every later packet arrives one behind (seen on a C3 loopback).
     * Reset UHCI RX and the FIFO, then read out anything the reset kept. */
    if (!(FUN_UART1_REG(0x1c) & 0x3ffu)) return;
    FUN_UHCI_REG(0x00) |= FUN_BIT(1);
    FUN_UHCI_REG(0x00) &= ~FUN_BIT(1);
    FUN_UART1_REG(0x20) |= FUN_BIT(17);
    (void)fun_uart_dma_sync();
    FUN_UART1_REG(0x20) &= ~FUN_BIT(17);
    (void)fun_uart_dma_sync();
    for (unsigned i = 0; i < 1024u && (FUN_UART1_REG(0x1c) & 0x3ffu); ++i) (void)FUN_UART1_REG(0x00);
}
static inline void fun_async_uart_arm_(fun_dma_desc *tx, fun_dma_desc *rx)
{
    fun_dma_reset();
    if (rx) fun_async_uart_rx_flush_();
    FUN_UART1_REG(0x10) = 0x7ffff;
    FUN_UHCI_REG(0x10) = 0x1ff;
    if (rx) fun_uart_dma_start_receive(rx); /* selects UHCI0 and fences */
    if (tx) {
        FUN_GDMA_OUT_PERIPHERAL = 2; /* UHCI0 */
        fun_dma_fence();
        FUN_GDMA_OUT_LINK = ((uint32_t)(uintptr_t)tx & 0xfffffu) | FUN_BIT(21);
    }
}
static inline void fun_async_uart_halt_(void) { fun_dma_reset(); }
static inline unsigned fun_async_uart_rx_limit_(unsigned capacity) { return capacity; }
static inline void fun_async_uart_abort_(int tx, int rx)
{
    fun_dma_reset();
    unsigned uhci = (tx ? FUN_BIT(0) : 0u) | (rx ? FUN_BIT(1) : 0u);
    unsigned fifo = (tx ? FUN_BIT(18) : 0u) | (rx ? FUN_BIT(17) : 0u);
    FUN_UHCI_REG(0x00) |= uhci;
    FUN_UHCI_REG(0x00) &= ~uhci;
    FUN_UART1_REG(0x20) |= fifo;
    (void)fun_uart_dma_sync();
    FUN_UART1_REG(0x20) &= ~fifo;
    (void)fun_uart_dma_sync();
}
#endif

static inline int fun_async_uart_dma_start_(fun_async_op *op)
{
    fun_async_uart_dma *t = (fun_async_uart_dma *)op->context;
    int error = fun_async_uart_dma_check_(t);
    if (error) return error;
    t->received = 0;
    fun_async_uart_arm_(t->tx ? &t->tx_desc : 0, t->rx ? &t->rx_desc : 0);
    return 0;
}

static inline int fun_async_uart_dma_poll_(fun_async_op *op)
{
    fun_async_uart_dma *t = (fun_async_uart_dma *)op->context;
    unsigned status = fun_uart_dma_status();
    if ((status & FUN_UART_DMA_ENGINE_ERRORS) || (t->rx && (FUN_UART1_REG(0x04) & FUN_UART_DMA_ERRORS)))
        return FUN_DMA_ERROR;
    if (t->tx && (!(status & FUN_ASYNC_UART_TX_DONE) || fun_async_uart_tx_busy_()))
        return FUN_ASYNC_PENDING;
    /* Ownership can return after EOF on classic UDMA; wait for both. */
    if (t->rx && (!(status & FUN_ASYNC_UART_RX_DONE) || (t->rx_desc.control & FUN_DMA_OWNER)))
        return FUN_ASYNC_PENDING;
    fun_dma_fence();
    fun_async_uart_halt_();
    unsigned bytes = 0;
    if (t->rx) {
        bytes = (t->rx_desc.control >> 12) & 4095u;
        if (!bytes || bytes > fun_async_uart_rx_limit_(t->rx_capacity)) return FUN_DMA_ERROR;
    }
    t->received = bytes;
    op->transferred = (t->tx ? t->tx_length : 0u) + bytes;
    return 0;
}

static inline void fun_async_uart_dma_cancel_(fun_async_op *op)
{
    fun_async_uart_dma *t = (fun_async_uart_dma *)op->context;
    fun_async_uart_abort_(t->tx != 0, t->rx != 0);
    t->received = 0;
    op->transferred = 0;
}

static const fun_async_backend fun_async_uart_dma_backend = {
    fun_async_uart_dma_start_, fun_async_uart_dma_poll_, fun_async_uart_dma_cancel_
};
#endif

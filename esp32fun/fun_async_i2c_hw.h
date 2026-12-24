/* SPDX-License-Identifier: MIT
 * fun_async.h backend for the hardware I2C0 master in fun_i2c_hw.h (classic
 * ESP32 and ESP32-C3). The command list and FIFO service are the ones in
 * fun_i2c_hw_transfer(), split at the point where that call loops.
 */
#ifndef FUN_ASYNC_I2C_HW_H
#define FUN_ASYNC_I2C_HW_H
#include "fun_async.h"
#include "fun_i2c_hw.h"

/* Write, read, or write/repeated-START/read; zero/zero probes the address.
 * Limits match the synchronous call: at most 254 written and 255 read bytes.
 *
 * Each poll drains the RX FIFO, refills the TX FIFO and reads the status
 * registers; it never waits for the bus. The controller clocks the bus
 * between polls, so a transfer longer than the 32-byte FIFO stalls SCL (within
 * the controller's own stall limit) until the next poll. Give the operation
 * a deadline through fun_async_start(); bus->timeout_us is used only for
 * validation here.
 *
 * result is a FUN_I2C_* code. transferred counts read bytes stored in rx;
 * they are valid after a cancel or failure. Written bytes are not counted
 * until the whole transfer succeeds, because the controller does not report
 * which queued byte was acknowledged. On success transferred is
 * tx_length + rx_length.
 *
 * Cancel, deadline and errors run a STOP (bounded to 1 ms) and reinitialize
 * the controller, so the next start needs no extra call. Share one
 * fun_resource for I2C0 and its two pins. */
typedef struct {
    const fun_i2c_hw *bus;
    const uint8_t *tx;
    uint8_t *rx;
    size_t tx_length, rx_length;
    uint8_t address;
    uint8_t outgoing[256];
    unsigned total, written, received, last, running;
} fun_async_i2c_hw;

static inline int fun_async_i2c_hw_start_(fun_async_op *op)
{
    fun_async_i2c_hw *t = (fun_async_i2c_hw *)op->context;
    if (!t || !t->bus || !fun_pin_valid(t->bus->sda) || !fun_pin_valid(t->bus->scl) ||
        t->bus->sda == t->bus->scl || (t->bus->hz != 100000u && t->bus->hz != 400000u) ||
        !t->bus->timeout_us || !fun_cpu_mhz() ||
        t->bus->timeout_us > 0x7fffffffu / fun_cpu_mhz() ||
        t->address > 127 || t->tx_length > 254 || t->rx_length > 255 ||
        (t->tx_length && !t->tx) || (t->rx_length && !t->rx)) return FUN_I2C_INVALID;
    const fun_i2c_hw *bus = t->bus;
    t->running = 0;
    if (!fun_digital_read(bus->scl) || !fun_digital_read(bus->sda)) return FUN_I2C_BUSY;
    int initialized = fun_i2c_hw_master_init(bus);
    if (initialized) return initialized;
    unsigned command = 0;
    t->total = 0; t->written = 0; t->received = 0;
    fun_i2c_hw_fifo_reset(FUN_BIT(12) | FUN_BIT(13));
    FUN_I2C_REG(0x24) = 0x3ffff;
    for (unsigned i = 0; i < 8; ++i) FUN_I2C_REG(0x58 + 4u * i) = fun_i2c_hw_cmd(4, 0, 0, 0);
    FUN_I2C_REG(0x58 + 4u * command++) = fun_i2c_hw_cmd(FUN_I2C_RESTART, 0, 0, 0);
    if (t->tx_length || !t->rx_length) {
        t->outgoing[t->total++] = (uint8_t)(t->address << 1);
        for (unsigned i = 0; i < t->tx_length; ++i) t->outgoing[t->total++] = t->tx[i];
        FUN_I2C_REG(0x58 + 4u * command++) = fun_i2c_hw_cmd(1, t->total, 1, 0);
    }
    if (t->rx_length) {
        if (t->tx_length) FUN_I2C_REG(0x58 + 4u * command++) = fun_i2c_hw_cmd(FUN_I2C_RESTART, 0, 0, 0);
        t->outgoing[t->total++] = (uint8_t)((t->address << 1) | 1u);
        FUN_I2C_REG(0x58 + 4u * command++) = fun_i2c_hw_cmd(1, 1, 1, 0);
        if (t->rx_length > 1)
            FUN_I2C_REG(0x58 + 4u * command++) = fun_i2c_hw_cmd(FUN_I2C_READ, (unsigned)t->rx_length - 1u, 0, 0);
        FUN_I2C_REG(0x58 + 4u * command++) = fun_i2c_hw_cmd(FUN_I2C_READ, 1, 0, 1);
    }
    t->last = command;
    FUN_I2C_REG(0x58 + 4u * command) = fun_i2c_hw_cmd(FUN_I2C_STOP, 0, 0, 0);
    while (t->written < t->total && fun_i2c_hw_tx_count() < 32u) FUN_I2C_FIFO = t->outgoing[t->written++];
    fun_i2c_hw_update();
    FUN_I2C_REG(4) |= FUN_BIT(5);
    t->running = 1;
    return 0;
}

static inline int fun_async_i2c_hw_poll_(fun_async_op *op)
{
    fun_async_i2c_hw *t = (fun_async_i2c_hw *)op->context;
    while (fun_i2c_hw_rx_count()) {
        uint8_t value = (uint8_t)FUN_I2C_FIFO;
        if (t->received >= t->rx_length) return FUN_I2C_FIFO_ERROR;
        t->rx[t->received++] = value;
        op->transferred = t->received;
    }
    while (t->written < t->total && fun_i2c_hw_tx_count() < 32u) FUN_I2C_FIFO = t->outgoing[t->written++];
    unsigned raw = FUN_I2C_REG(0x20);
    if (raw & FUN_BIT(10)) return FUN_I2C_NACK;
    if (raw & FUN_BIT(5)) return FUN_I2C_ARBITRATION;
    if (raw & FUN_BIT(8)) return FUN_I2C_TIMEOUT;
    if (raw & FUN_BIT(2)) return FUN_I2C_FIFO_ERROR; /* RXFIFO_OVF */
#ifdef ESP32FUN_ESP32C3
    /* On classic ESP32 bit 6 is MASTER_TRAN_COMP, not an error. */
    if (raw & FUN_BIT(6)) return FUN_I2C_FIFO_ERROR; /* MST_TXFIFO_UDF */
#endif
    if (FUN_I2C_REG(0x58 + 4u * t->last) & FUN_BIT(31)) {
        if (t->received == t->rx_length && t->written == t->total) {
            t->running = 0;
            op->transferred = t->tx_length + t->rx_length;
            return 0;
        }
        /* STOP done with bytes missing: drain a last byte on the next poll. */
        if (!fun_i2c_hw_rx_count()) return FUN_I2C_FIFO_ERROR;
    }
    return FUN_ASYNC_PENDING;
}

static inline void fun_async_i2c_hw_cancel_(fun_async_op *op)
{
    fun_async_i2c_hw *t = (fun_async_i2c_hw *)op->context;
    if (!t->running) return;
    t->running = 0;
    /* Replace the command list with a lone STOP so the frame is terminated,
     * then reset the engine and FIFOs. */
    FUN_I2C_REG(0x24) = 0x3ffff;
    FUN_I2C_REG(0x58) = fun_i2c_hw_cmd(FUN_I2C_STOP, 0, 0, 0);
    FUN_I2C_REG(0x5c) = fun_i2c_hw_cmd(4, 0, 0, 0);
    fun_i2c_hw_update(); FUN_I2C_REG(4) |= FUN_BIT(5);
    unsigned started = fun_cycle_count();
    while (!(FUN_I2C_REG(0x58) & FUN_BIT(31)) &&
           (uint32_t)(fun_cycle_count() - started) < fun_cpu_mhz() * 1000u) {}
    (void)fun_i2c_hw_master_init(t->bus);
    op->transferred = t->received;
}

static const fun_async_backend fun_async_i2c_hw_backend = {
    fun_async_i2c_hw_start_, fun_async_i2c_hw_poll_, fun_async_i2c_hw_cancel_
};
#endif

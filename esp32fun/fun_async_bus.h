/* SPDX-License-Identifier: MIT
 * Bounded polling backends for fun_async.h over the portable software buses
 * and the console. Available on every target. These are CPU bit-banged
 * transfers split into bounded steps; they do not provide hardware SPI, I2C,
 * UART FIFO interrupts or DMA.
 */
#ifndef FUN_ASYNC_BUS_H
#define FUN_ASYNC_BUS_H
#include "fun_async.h"
#include "fun_bus.h"

/* ---- Software SPI ------------------------------------------------------
 * One poll shifts at most `burst` bytes, so a poll blocks for at most
 * burst * 16 * half_period_us plus call overhead. tx or rx may be null
 * (zeros are sent, input is discarded). Select is asserted by start and
 * released on completion, error and cancel. A cancel lands on a byte
 * boundary: transferred bytes were fully clocked and rx holds that prefix. */
typedef struct {
    const fun_spi *bus;
    const uint8_t *tx;
    uint8_t *rx;
    size_t length;
    unsigned burst;
} fun_async_spi;

static inline int fun_async_spi_start_(fun_async_op *op)
{
    fun_async_spi *t = (fun_async_spi *)op->context;
    if (!t || !t->bus || !t->length || !t->burst || (!t->tx && !t->rx) ||
        t->bus->mode > 3u || !t->bus->half_period_us) return FUN_RUNTIME_INVALID;
    fun_digital_write(t->bus->clock, (t->bus->mode >> 1) & 1u);
    fun_digital_write(t->bus->select, 0);
    return FUN_RUNTIME_OK;
}

static inline void fun_async_spi_cancel_(fun_async_op *op)
{
    fun_async_spi *t = (fun_async_spi *)op->context;
    fun_digital_write(t->bus->clock, (t->bus->mode >> 1) & 1u);
    fun_digital_write(t->bus->select, 1);
}

static inline int fun_async_spi_poll_(fun_async_op *op)
{
    fun_async_spi *t = (fun_async_spi *)op->context;
    for (unsigned i = 0; i < t->burst && op->transferred < t->length; ++i) {
        uint8_t in = fun_spi_transfer(t->bus, t->tx ? t->tx[op->transferred] : 0);
        if (t->rx) t->rx[op->transferred] = in;
        ++op->transferred;
    }
    if (op->transferred < t->length) return FUN_ASYNC_PENDING;
    fun_digital_write(t->bus->select, 1);
    return FUN_RUNTIME_OK;
}

static const fun_async_backend fun_async_spi_backend = {
    fun_async_spi_start_, fun_async_spi_poll_, fun_async_spi_cancel_
};

/* ---- Software I2C ------------------------------------------------------
 * Write `write_length` bytes, then (after a repeated START) read
 * `read_length` bytes; either may be zero, not both. One poll performs one
 * bus phase: an address byte, one data byte or the STOP. Each phase is
 * bounded by 18 half periods plus the bus's clock-stretch timeout.
 *
 * result is a FUN_I2C_* code from fun_i2c_errors.h. transferred counts
 * acknowledged written bytes plus read bytes stored. Cancel, timeout and
 * errors send a STOP so the bus is released; a target holding SCL low past
 * the stretch timeout leaves the lines released by this controller only. */
enum { FUN_ASYNC_I2C_ADDRESS, FUN_ASYNC_I2C_WRITE, FUN_ASYNC_I2C_READ_ADDRESS,
       FUN_ASYNC_I2C_READ, FUN_ASYNC_I2C_STOP };
typedef struct {
    const fun_i2c *bus;
    const uint8_t *write;
    uint8_t *read;
    size_t write_length, read_length;
    size_t position;
    uint8_t address, phase, stop_needed;
} fun_async_i2c;

static inline int fun_async_i2c_start_(fun_async_op *op)
{
    fun_async_i2c *t = (fun_async_i2c *)op->context;
    if (!t || !t->bus || t->address > 0x7fu || (!t->write_length && !t->read_length) ||
        (t->write_length && !t->write) || (t->read_length && !t->read) ||
        t->write_length > SIZE_MAX - t->read_length) return FUN_I2C_INVALID;
    t->position = 0; t->stop_needed = 0;
    t->phase = t->write_length ? FUN_ASYNC_I2C_ADDRESS : FUN_ASYNC_I2C_READ_ADDRESS;
    return FUN_RUNTIME_OK;
}

static inline void fun_async_i2c_cancel_(fun_async_op *op)
{
    fun_async_i2c *t = (fun_async_i2c *)op->context;
    if (t->stop_needed) { (void)fun_i2c_stop(t->bus); t->stop_needed = 0; }
}

static inline int fun_async_i2c_poll_(fun_async_op *op)
{
    fun_async_i2c *t = (fun_async_i2c *)op->context;
    int error = 0;
    switch (t->phase) {
    case FUN_ASYNC_I2C_ADDRESS:
        error = fun_i2c_start(t->bus);
        if (error) return error;
        t->stop_needed = 1;
        error = fun_i2c_write_byte(t->bus, (uint8_t)(t->address << 1));
        t->phase = FUN_ASYNC_I2C_WRITE;
        break;
    case FUN_ASYNC_I2C_WRITE:
        error = fun_i2c_write_byte(t->bus, t->write[t->position]);
        if (!error) {
            ++t->position; ++op->transferred;
            if (t->position == t->write_length) {
                t->position = 0;
                t->phase = t->read_length ? FUN_ASYNC_I2C_READ_ADDRESS : FUN_ASYNC_I2C_STOP;
            }
        }
        break;
    case FUN_ASYNC_I2C_READ_ADDRESS:
        error = fun_i2c_start(t->bus); /* START, or repeated START after a write */
        if (!error) {
            t->stop_needed = 1;
            error = fun_i2c_write_byte(t->bus, (uint8_t)((t->address << 1) | 1u));
        }
        t->phase = FUN_ASYNC_I2C_READ;
        break;
    case FUN_ASYNC_I2C_READ:
        error = fun_i2c_read_byte(t->bus, t->read + t->position, t->position + 1 < t->read_length);
        if (!error) {
            ++t->position; ++op->transferred;
            if (t->position == t->read_length) t->phase = FUN_ASYNC_I2C_STOP;
        }
        break;
    case FUN_ASYNC_I2C_STOP:
        t->stop_needed = 0;
        return fun_i2c_stop(t->bus);
    default:
        return FUN_I2C_INVALID;
    }
    return error ? error : FUN_ASYNC_PENDING;
}

static const fun_async_backend fun_async_i2c_backend = {
    fun_async_i2c_start_, fun_async_i2c_poll_, fun_async_i2c_cancel_
};

/* ---- Console UART/USB ---------------------------------------------------
 * Receive: each poll takes at most `burst` bytes that are already waiting
 * and never waits for more. Finishes at `length` bytes or, when
 * `terminator_enabled`, after storing the terminator byte. Bytes taken before
 * a cancel or deadline stay valid in the buffer and are counted.
 *
 * Send: each poll writes at most `burst` bytes with fun_putchar(), which may
 * block for the console backend's own FIFO/flush wait. The ROM console
 * return value is not a portable error report and is ignored, as elsewhere. */
typedef struct {
    uint8_t *buffer;
    size_t length;
    unsigned burst;
    uint8_t terminator, terminator_enabled;
} fun_async_console_rx;

static inline int fun_async_console_rx_start_(fun_async_op *op)
{
    fun_async_console_rx *t = (fun_async_console_rx *)op->context;
    return t && t->buffer && t->length && t->burst ? FUN_RUNTIME_OK : FUN_RUNTIME_INVALID;
}

static inline int fun_async_console_rx_poll_(fun_async_op *op)
{
    fun_async_console_rx *t = (fun_async_console_rx *)op->context;
    for (unsigned i = 0; i < t->burst; ++i) {
        uint8_t byte;
        if (fun_getchar(&byte)) break;
        t->buffer[op->transferred++] = byte;
        if (op->transferred == t->length || (t->terminator_enabled && byte == t->terminator))
            return FUN_RUNTIME_OK;
    }
    return FUN_ASYNC_PENDING;
}

static inline void fun_async_console_cancel_(fun_async_op *op) { (void)op; }

static const fun_async_backend fun_async_console_rx_backend = {
    fun_async_console_rx_start_, fun_async_console_rx_poll_, fun_async_console_cancel_
};

typedef struct {
    const uint8_t *buffer;
    size_t length;
    unsigned burst;
} fun_async_console_tx;

static inline int fun_async_console_tx_start_(fun_async_op *op)
{
    fun_async_console_tx *t = (fun_async_console_tx *)op->context;
    return t && t->buffer && t->length && t->burst ? FUN_RUNTIME_OK : FUN_RUNTIME_INVALID;
}

static inline int fun_async_console_tx_poll_(fun_async_op *op)
{
    fun_async_console_tx *t = (fun_async_console_tx *)op->context;
    for (unsigned i = 0; i < t->burst && op->transferred < t->length; ++i) {
        (void)fun_putchar(t->buffer[op->transferred]);
        ++op->transferred;
    }
    return op->transferred < t->length ? FUN_ASYNC_PENDING : FUN_RUNTIME_OK;
}

static const fun_async_backend fun_async_console_tx_backend = {
    fun_async_console_tx_start_, fun_async_console_tx_poll_, fun_async_console_cancel_
};
#endif

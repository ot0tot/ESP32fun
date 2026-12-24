/* SPDX-License-Identifier: MIT
 * fun_async.h backend for ESP32-S3 8-bit parallel LCD_CAM output over GDMA.
 *
 * Wraps the register sequence in fun_lcd_dma.h as a non-blocking cooperative
 * operation with fun_resource exclusivity. Call fun_lcd_dma_init() before
 * starting operations, and pass shared fun_resource objects for GDMA channel
 * pair 0 and LCD_CAM.
 */
#ifndef FUN_ASYNC_LCD_DMA_H
#define FUN_ASYNC_LCD_DMA_H
#include "fun_async.h"
#ifndef FUN_ASYNC_DMA_HOST_MODEL
#include "fun_lcd_dma.h"
#endif

typedef struct {
    fun_dma_desc *tx;
    unsigned count;
    unsigned bytes;
} fun_async_lcd_dma;

static inline int fun_async_lcd_dma_start_(fun_async_op *op)
{
    fun_async_lcd_dma *t = (fun_async_lcd_dma *)op->context;
    if (!t) return FUN_DMA_INVALID;
    int bytes = fun_dma_validate(t->tx, t->count, 0);
    if (bytes < 0 || bytes > 8192) return FUN_DMA_INVALID;
    FUN_LCD_USER = FUN_LCD_RESET;
    /* LCD-239: keep setup/hold strictly above the faulty <=2 LCD_CLK range. */
    FUN_LCD_REG(0x18) = FUN_BIT(27) | FUN_LCD_SETUP_HOLD;
    FUN_LCD_REG(0x70) = 15;
    FUN_LCD_USER = FUN_BIT(24) | ((unsigned)bytes - 1u);
    fun_dma_reset();
    FUN_GDMA_OUT_PERIPHERAL = 5; /* LCD_CAM */
    fun_dma_fence();
    FUN_GDMA_OUT_LINK = ((uint32_t)(uintptr_t)t->tx & 0xfffffu) | FUN_BIT(21);
    Delay_Us(1); /* allow DMA to prefill LCD FIFO before the first output clock */
    FUN_LCD_USER |= FUN_LCD_UPDATE;
    FUN_LCD_USER |= FUN_LCD_START;
    t->bytes = (unsigned)bytes;
    return 0;
}

static inline int fun_async_lcd_dma_poll_(fun_async_op *op)
{
    fun_async_lcd_dma *t = (fun_async_lcd_dma *)op->context;
    unsigned status = FUN_GDMA_RAW;
    if (status & FUN_GDMA_ERRORS) return FUN_DMA_ERROR;
    if (!(status & FUN_GDMA_TX_EOF) || !(FUN_LCD_REG(0x68) & FUN_BIT(1)))
        return FUN_ASYNC_PENDING;
    FUN_LCD_USER &= ~FUN_LCD_START;
    fun_dma_fence();
    fun_dma_reset();
    op->transferred = t->bytes;
    return 0;
}

static inline void fun_async_lcd_dma_cancel_(fun_async_op *op)
{
    FUN_LCD_USER &= ~FUN_LCD_START;
    FUN_LCD_USER = FUN_LCD_RESET;
    fun_dma_reset();
    op->transferred = 0;
}

static const fun_async_backend fun_async_lcd_dma_backend = {
    fun_async_lcd_dma_start_, fun_async_lcd_dma_poll_, fun_async_lcd_dma_cancel_
};
#endif

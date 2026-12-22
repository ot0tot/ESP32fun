/* SPDX-License-Identifier: MIT
 * fun_sd_transport over the GPSPI2 hardware SPI master (fun_gpspi.h), for
 * fun_sd_spi.h. Chip select is a plain GPIO so the SD driver can keep CS
 * asserted across a command and its data. speed(0) runs at slow_hz (<= 400
 * kHz for identification), speed(1) at fast_hz (up to 25 MHz for SD default
 * speed; the achieved rate is the nearest divider of the 40 MHz source not
 * above it). Data blocks use the optional bulk receive/send hooks (64-byte
 * bursts); commands use the byte exchange. Header-only.
 */
#ifndef FUN_SD_GPSPI_H
#define FUN_SD_GPSPI_H
#include "fun_gpspi.h"
#include "fun_sd_spi.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    fun_gpspi spi;
    unsigned select;
    uint32_t slow_hz, fast_hz;
} fun_sd_gpspi;

static inline uint8_t fun_sd_gpspi_exchange_(void *c, uint8_t out)
{
    uint8_t in = 0xff;
    (void)fun_gpspi_burst(&((fun_sd_gpspi *)c)->spi, &out, &in, 1);   /* a timeout reads as 0xFF: no card */
    return in;
}
static inline void fun_sd_gpspi_select_(void *c, int asserted)
{
    fun_digital_write(((fun_sd_gpspi *)c)->select, asserted ? 0 : 1);
}
static inline void fun_sd_gpspi_speed_(void *c, int fast)
{
    fun_sd_gpspi *s = (fun_sd_gpspi *)c;
    (void)fun_gpspi_set_hz(&s->spi, fast ? s->fast_hz : s->slow_hz);
}
static inline int fun_sd_gpspi_receive_(void *c, uint8_t *data, unsigned length)
{
    return fun_gpspi_transfer(&((fun_sd_gpspi *)c)->spi, 0, data, length);
}
static inline int fun_sd_gpspi_send_(void *c, const uint8_t *data, unsigned length)
{
    return fun_gpspi_transfer(&((fun_sd_gpspi *)c)->spi, data, 0, length);
}

/* Routes the pins, starts at slow_hz with CS released and fills `out`. */
static inline int fun_sd_gpspi_transport(fun_sd_transport *out, fun_sd_gpspi *s, unsigned clock,
                                         unsigned mosi, unsigned miso, unsigned select)
{
    if (!out || !s || !s->slow_hz || s->slow_hz > 400000u || s->fast_hz < s->slow_hz ||
        select == clock || select == mosi || select == miso) return FUN_BLOCK_INVALID;
    if (fun_gpspi_init(&s->spi, clock, mosi, miso, s->slow_hz)) return FUN_BLOCK_INVALID;
    s->select = select;
    if (fun_pin_mode(select, FUN_OUTPUT)) return FUN_BLOCK_INVALID;
    fun_digital_write(select, 1);
    out->context = s; out->exchange = fun_sd_gpspi_exchange_;
    out->select = fun_sd_gpspi_select_; out->speed = fun_sd_gpspi_speed_;
    out->receive = fun_sd_gpspi_receive_; out->send = fun_sd_gpspi_send_;
    return 0;
}
#ifdef __cplusplus
}
#endif
#endif

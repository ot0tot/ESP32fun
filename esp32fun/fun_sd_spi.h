/* SPDX-License-Identifier: MIT
 * SD card in SPI mode, exposed as a fun_block_device. Original implementation
 * of the SD Physical Layer Simplified Specification SPI-mode protocol: CMD0,
 * CMD8, ACMD41, CMD58, CMD9, CMD17/18, CMD24/25, CMD12, CMD13, CMD59.
 *
 * Supported: SD v2 cards (SDSC v2, SDHC, SDXC) and SD v1 SDSC. MMC cards and
 * cards that refuse 3.3 V are rejected with FUN_SD_UNSUPPORTED. CRC7 is sent
 * on every command and CRC is switched on (CMD59), so the card checks command
 * and write CRC16 and the driver checks read CRC16.
 *
 * The transport is any byte-exchange SPI (mode 0): fun_sd_soft_transport()
 * adapts the portable bit-banged fun_spi from fun_bus.h; a hardware SPI
 * backend fills the same struct. Every wait is bounded by both the `now`
 * clock and a byte budget, so a removed card returns FUN_BLOCK_NO_MEDIA or
 * FUN_BLOCK_TIMEOUT instead of hanging. After any error the card must be
 * initialized again (FUN_BLOCK_STATE until then); fun_sd_init can be repeated.
 */
#ifndef FUN_SD_SPI_H
#define FUN_SD_SPI_H
#include "fun_block.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { FUN_SD_UNSUPPORTED = FUN_BLOCK_UNSUPPORTED };
enum { FUN_SD_NONE = 0, FUN_SD_V1_SDSC, FUN_SD_V2_SDSC, FUN_SD_V2_SDHC };

/* select(1) drives CS low; select(0) releases it. speed(0) is <=400 kHz for
 * identification; speed(1) is the transfer clock (<=25 MHz). */
typedef struct {
    void *context;
    uint8_t (*exchange)(void *context, uint8_t out);
    void (*select)(void *context, int asserted);
    void (*speed)(void *context, int fast);
    /* Optional bulk paths for data blocks (0 = use exchange byte by byte).
     * receive clocks out 0xFF and stores `length` bytes; send clocks out
     * `length` bytes and discards what comes back. Return 0 or nonzero on a
     * transport fault (reported as FUN_BLOCK_IO). */
    int (*receive)(void *context, uint8_t *data, unsigned length);
    int (*send)(void *context, const uint8_t *data, unsigned length);
} fun_sd_transport;

/* Bounds in microseconds. Zero picks the default from the specification:
 * init 1 s, read 100 ms, write busy 500 ms (SDXC). */
typedef struct {
    uint32_t init_us, read_us, write_us;
} fun_sd_limits;

typedef struct {
    fun_sd_transport transport;
    uint64_t (*now)(void *context);
    void *clock_context;
    fun_sd_limits limits;
    uint32_t blocks;          /* capacity in 512-byte blocks */
    uint8_t type, ready, last_r1, last_token;
    uint8_t csd[16], cid[16];
    uint32_t ocr;
    uint32_t commands, crc_errors, retries, inits;
} fun_sd;

/* ---- CRC ---------------------------------------------------------------- */
static inline uint8_t fun_sd_crc7(const uint8_t *data, unsigned length)
{
    unsigned crc = 0;
    for (unsigned i = 0; i < length; ++i)
        for (unsigned bit = 0; bit < 8; ++bit) {
            unsigned in = ((data[i] >> (7u - bit)) & 1u) ^ ((crc >> 6) & 1u);
            crc = ((crc << 1) & 0x7fu) ^ (in ? 0x09u : 0u);
        }
    return (uint8_t)((crc << 1) | 1u);
}

static inline uint16_t fun_sd_crc16(const uint8_t *data, unsigned length)
{
    uint16_t crc = 0;
    for (unsigned i = 0; i < length; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
    return crc;
}

/* ---- Low level ---------------------------------------------------------- */
static inline uint8_t fun_sd_xchg_(fun_sd *sd, uint8_t out)
{
    return sd->transport.exchange(sd->transport.context, out);
}

static inline void fun_sd_release_(fun_sd *sd)
{
    sd->transport.select(sd->transport.context, 0);
    (void)fun_sd_xchg_(sd, 0xff); /* card releases DO after one clocked byte */
}

/* Wait until the card stops answering `busy`. Returns the first other byte,
 * or -1 once both the time and byte bounds pass. A removed card reads 0xFF
 * (pull-up), so waits for a token or response see it as no answer. */
static inline int fun_sd_wait_(fun_sd *sd, uint8_t busy, uint32_t limit_us)
{
    uint64_t start = sd->now(sd->clock_context);
    for (uint32_t bytes = 0;; ++bytes) {
        uint8_t in = fun_sd_xchg_(sd, 0xff);
        if (in != busy) return in;
        /* At least 8 bytes even with a coarse clock, never unbounded. */
        if (bytes >= 8 && sd->now(sd->clock_context) - start >= limit_us) return -1;
        if (bytes >= 0x7fffffffu) return -1;
    }
}

/* Ready means a whole 0xFF byte. Busy holds DO low, and a card can release
 * it mid-byte (0x07, 0x3F...), so any other byte keeps waiting under the
 * same time and byte bounds. Measured on a 16 GB SDHC over ESP32-P4
 * software SPI: the first non-zero byte after a write was partial. */
static inline int fun_sd_wait_ready_(fun_sd *sd, uint32_t limit_us)
{
    uint64_t start = sd->now(sd->clock_context);
    for (uint32_t bytes = 0;; ++bytes) {
        if (fun_sd_xchg_(sd, 0xff) == 0xff) return 0;
        if (bytes >= 8 && sd->now(sd->clock_context) - start >= limit_us) return -1;
        if (bytes >= 0x7fffffffu) return -1;
    }
}

/* Sends a command with CS asserted and returns R1 (bit 7 clear) or -1 when
 * no response arrives within the 8-byte NCR window. CS stays asserted. */
static inline int fun_sd_command_(fun_sd *sd, uint8_t index, uint32_t argument)
{
    uint8_t frame[6] = {(uint8_t)(0x40u | index), (uint8_t)(argument >> 24), (uint8_t)(argument >> 16),
                        (uint8_t)(argument >> 8), (uint8_t)argument, 0};
    frame[5] = fun_sd_crc7(frame, 5);
    sd->transport.select(sd->transport.context, 1);
    /* Card must be ready (DO high) before a new command. Not for CMD0, and
     * not for CMD12, which interrupts a read while DO streams data. */
    if (index != 0 && index != 12) { if (fun_sd_wait_ready_(sd, sd->limits.write_us)) return -2; }
    else (void)fun_sd_xchg_(sd, 0xff);
    for (unsigned i = 0; i < 6; ++i) (void)fun_sd_xchg_(sd, frame[i]);
    if (index == 12) (void)fun_sd_xchg_(sd, 0xff); /* stuff byte after CMD12 */
    ++sd->commands;
    for (unsigned i = 0; i < 9; ++i) {
        uint8_t r1 = fun_sd_xchg_(sd, 0xff);
        if (!(r1 & 0x80u)) { sd->last_r1 = r1; return r1; }
    }
    return -1;
}

static inline int fun_sd_app_command_(fun_sd *sd, uint8_t index, uint32_t argument)
{
    int r1 = fun_sd_command_(sd, 55, 0);
    if (r1 < 0 || (r1 & 0xfeu)) return r1;
    return fun_sd_command_(sd, index, argument);
}

static inline uint32_t fun_sd_read32_(fun_sd *sd)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; ++i) v = (v << 8) | fun_sd_xchg_(sd, 0xff);
    return v;
}

/* Reads one data block after its start token. Returns 0, NO_MEDIA (no token),
 * IO (error token or CRC mismatch). */
static inline int fun_sd_read_data_(fun_sd *sd, uint8_t *data, unsigned length)
{
    int token = fun_sd_wait_(sd, 0xff, sd->limits.read_us);
    if (token < 0) return FUN_BLOCK_TIMEOUT;
    sd->last_token = (uint8_t)token;
    if (token != 0xfe) return FUN_BLOCK_IO; /* data error token 000xxxxx */
    if (sd->transport.receive) {
        if (sd->transport.receive(sd->transport.context, data, length)) return FUN_BLOCK_IO;
    } else
        for (unsigned i = 0; i < length; ++i) data[i] = fun_sd_xchg_(sd, 0xff);
    uint16_t crc = (uint16_t)(fun_sd_xchg_(sd, 0xff) << 8);
    crc |= fun_sd_xchg_(sd, 0xff);
    if (crc != fun_sd_crc16(data, length)) { ++sd->crc_errors; return FUN_BLOCK_IO; }
    return 0;
}

static inline int fun_sd_fail_(fun_sd *sd, int error)
{
    fun_sd_release_(sd);
    sd->ready = 0;
    return error;
}

static inline uint32_t fun_sd_bits_(const uint8_t *csd, unsigned high, unsigned low)
{
    /* CSD bit numbering: bit 127 is the MSB of csd[0]. */
    uint32_t v = 0;
    for (unsigned bit = high + 1u; bit-- > low;)
        v = (v << 1) | ((csd[15u - bit / 8u] >> (bit % 8u)) & 1u);
    return v;
}

/* Capacity in 512-byte blocks from a CSD register, or 0 if unsupported. */
static inline uint32_t fun_sd_csd_blocks(const uint8_t csd[16])
{
    unsigned structure = fun_sd_bits_(csd, 127, 126);
    if (structure == 0) {
        uint32_t c_size = fun_sd_bits_(csd, 73, 62), mult = fun_sd_bits_(csd, 49, 47);
        uint32_t read_bl_len = fun_sd_bits_(csd, 83, 80);
        if (read_bl_len < 9 || read_bl_len > 11) return 0;
        return (c_size + 1u) << (mult + 2u + read_bl_len - 9u);
    }
    if (structure == 1) {
        uint32_t c_size = fun_sd_bits_(csd, 69, 48); /* 22 bits (SDXC uses all) */
        uint64_t blocks = ((uint64_t)c_size + 1u) * 1024u;
        return blocks > 0xffffffffu ? 0 : (uint32_t)blocks;
    }
    return 0; /* CSD v3 (SDUC) is not supported */
}

/* ---- Block device callbacks -------------------------------------------- */
static inline uint32_t fun_sd_address_(const fun_sd *sd, uint32_t block)
{
    return sd->type == FUN_SD_V2_SDHC ? block : block * FUN_BLOCK_SIZE;
}

static inline int fun_sd_read_(void *context, uint32_t block, void *data, uint32_t count)
{
    fun_sd *sd = (fun_sd *)context;
    if (!sd->ready) return FUN_BLOCK_STATE;
    uint8_t *out = (uint8_t *)data;
    int r1 = fun_sd_command_(sd, count == 1 ? 17 : 18, fun_sd_address_(sd, block));
    if (r1 < 0) return fun_sd_fail_(sd, r1 == -2 ? FUN_BLOCK_TIMEOUT : FUN_BLOCK_NO_MEDIA);
    if (r1) return fun_sd_fail_(sd, (r1 & 0x40u) ? FUN_BLOCK_INVALID : FUN_BLOCK_IO);
    int error = 0;
    for (uint32_t i = 0; i < count && !error; ++i)
        error = fun_sd_read_data_(sd, out + (size_t)i * FUN_BLOCK_SIZE, FUN_BLOCK_SIZE);
    if (count > 1) {
        r1 = fun_sd_command_(sd, 12, 0);
        if (!error && (r1 < 0 || (r1 & 0x7eu))) error = r1 < 0 ? FUN_BLOCK_NO_MEDIA : FUN_BLOCK_IO;
        if (!error && fun_sd_wait_ready_(sd, sd->limits.write_us)) error = FUN_BLOCK_TIMEOUT;
    }
    if (error) return fun_sd_fail_(sd, error);
    fun_sd_release_(sd);
    return 0;
}

/* Sends one data block and checks the data response. */
static inline int fun_sd_write_data_(fun_sd *sd, uint8_t token, const uint8_t *data)
{
    (void)fun_sd_xchg_(sd, 0xff);
    (void)fun_sd_xchg_(sd, token);
    if (sd->transport.send) {
        if (sd->transport.send(sd->transport.context, data, FUN_BLOCK_SIZE)) return FUN_BLOCK_IO;
    } else
        for (unsigned i = 0; i < FUN_BLOCK_SIZE; ++i) (void)fun_sd_xchg_(sd, data[i]);
    uint16_t crc = fun_sd_crc16(data, FUN_BLOCK_SIZE);
    (void)fun_sd_xchg_(sd, (uint8_t)(crc >> 8));
    (void)fun_sd_xchg_(sd, (uint8_t)crc);
    int response = -1;
    for (unsigned i = 0; i < 8 && response < 0; ++i) {
        uint8_t in = fun_sd_xchg_(sd, 0xff);
        if ((in & 0x11u) == 0x01u) response = in & 0x1fu;
    }
    sd->last_token = (uint8_t)response;
    if (response < 0) return FUN_BLOCK_NO_MEDIA;
    if (response == 0x0b) { ++sd->crc_errors; return FUN_BLOCK_IO; }
    if (response != 0x05) return FUN_BLOCK_IO;
    return fun_sd_wait_ready_(sd, sd->limits.write_us) ? FUN_BLOCK_TIMEOUT : 0;
}

static inline int fun_sd_status_(fun_sd *sd)
{
    int r1 = fun_sd_command_(sd, 13, 0);
    if (r1 < 0) return FUN_BLOCK_NO_MEDIA;
    uint8_t r2 = fun_sd_xchg_(sd, 0xff);
    return (r1 & 0x7eu) || r2 ? FUN_BLOCK_IO : 0;
}

static inline int fun_sd_write_(void *context, uint32_t block, const void *data, uint32_t count)
{
    fun_sd *sd = (fun_sd *)context;
    if (!sd->ready) return FUN_BLOCK_STATE;
    const uint8_t *in = (const uint8_t *)data;
    int r1 = fun_sd_command_(sd, count == 1 ? 24 : 25, fun_sd_address_(sd, block));
    if (r1 < 0) return fun_sd_fail_(sd, r1 == -2 ? FUN_BLOCK_TIMEOUT : FUN_BLOCK_NO_MEDIA);
    if (r1) return fun_sd_fail_(sd, (r1 & 0x40u) ? FUN_BLOCK_INVALID : FUN_BLOCK_IO);
    int error = 0;
    for (uint32_t i = 0; i < count && !error; ++i)
        error = fun_sd_write_data_(sd, count == 1 ? 0xfe : 0xfc, in + (size_t)i * FUN_BLOCK_SIZE);
    if (count > 1 && error != FUN_BLOCK_NO_MEDIA) {
        /* Stop token, then wait for the card to program the last block. */
        (void)fun_sd_xchg_(sd, 0xfd);
        (void)fun_sd_xchg_(sd, 0xff);
        if (fun_sd_wait_ready_(sd, sd->limits.write_us) && !error) error = FUN_BLOCK_TIMEOUT;
    }
    if (!error) error = fun_sd_status_(sd);
    if (error) return fun_sd_fail_(sd, error);
    fun_sd_release_(sd);
    return 0;
}

static inline int fun_sd_sync_(void *context)
{
    fun_sd *sd = (fun_sd *)context;
    if (!sd->ready) return FUN_BLOCK_STATE;
    /* Writes already waited for programming. CMD13 waits until the card is
     * ready and proves it is still present: a removed card reads as idle. */
    int error = fun_sd_status_(sd);
    if (error) return fun_sd_fail_(sd, error);
    fun_sd_release_(sd);
    return 0;
}

/* ---- Initialization ----------------------------------------------------- */
/* Identifies and initializes the card, then fills `device`. Repeatable after
 * removal or an error. Returns 0, NO_MEDIA (nothing answered), TIMEOUT
 * (ACMD41 never left idle), UNSUPPORTED (MMC, voltage, SDUC) or IO. */
static inline int fun_sd_init(fun_sd *sd, fun_block_device *device)
{
    if (!sd || !device || !sd->transport.exchange || !sd->transport.select || !sd->now)
        return FUN_BLOCK_INVALID;
    if (!sd->limits.init_us) sd->limits.init_us = 1000000u;
    if (!sd->limits.read_us) sd->limits.read_us = 100000u;
    if (!sd->limits.write_us) sd->limits.write_us = 500000u;
    sd->ready = 0; sd->type = FUN_SD_NONE; sd->blocks = 0; ++sd->inits;
    device->context = sd; device->block_count = 0;
    device->read = fun_sd_read_; device->write = fun_sd_write_; device->sync = fun_sd_sync_;
    if (sd->transport.speed) sd->transport.speed(sd->transport.context, 0);
    sd->transport.select(sd->transport.context, 0);
    for (unsigned i = 0; i < 10; ++i) (void)fun_sd_xchg_(sd, 0xff); /* >= 74 clocks, CS high */

    int r1 = -1;
    for (unsigned attempt = 0; attempt < 8 && r1 != 0x01; ++attempt) {
        r1 = fun_sd_command_(sd, 0, 0);
        fun_sd_release_(sd);
        if (r1 != 0x01) ++sd->retries;
    }
    if (r1 < 0) return fun_sd_fail_(sd, FUN_BLOCK_NO_MEDIA);
    if (r1 != 0x01) return fun_sd_fail_(sd, FUN_BLOCK_IO);

    r1 = fun_sd_command_(sd, 59, 1); /* CRC on */
    fun_sd_release_(sd);
    if (r1 < 0 || (r1 & 0xfeu)) return fun_sd_fail_(sd, r1 < 0 ? FUN_BLOCK_NO_MEDIA : FUN_BLOCK_IO);

    int version2 = 0;
    r1 = fun_sd_command_(sd, 8, 0x1aau);
    if (r1 < 0) return fun_sd_fail_(sd, FUN_BLOCK_NO_MEDIA);
    if (!(r1 & 0x04u)) {
        uint32_t r7 = fun_sd_read32_(sd);
        if ((r7 & 0xfffu) != 0x1aau) return fun_sd_fail_(sd, FUN_SD_UNSUPPORTED);
        version2 = 1;
    }
    fun_sd_release_(sd);

    /* Check the 3.2-3.4 V window before asking the card to power up. */
    r1 = fun_sd_command_(sd, 58, 0);
    if (r1 < 0) return fun_sd_fail_(sd, FUN_BLOCK_NO_MEDIA);
    sd->ocr = fun_sd_read32_(sd);
    fun_sd_release_(sd);
    if (r1 & 0x04u) return fun_sd_fail_(sd, FUN_SD_UNSUPPORTED);
    if (!(sd->ocr & (3u << 20))) return fun_sd_fail_(sd, FUN_SD_UNSUPPORTED);

    uint64_t start = sd->now(sd->clock_context);
    for (;;) {
        r1 = fun_sd_app_command_(sd, 41, version2 ? 0x40000000u : 0u);
        fun_sd_release_(sd);
        if (r1 < 0) return fun_sd_fail_(sd, FUN_BLOCK_NO_MEDIA);
        if (r1 & 0x04u) return fun_sd_fail_(sd, FUN_SD_UNSUPPORTED); /* MMC: no ACMD41 */
        if (r1 == 0) break;
        if (r1 != 0x01) return fun_sd_fail_(sd, FUN_BLOCK_IO);
        if (sd->now(sd->clock_context) - start >= sd->limits.init_us) return fun_sd_fail_(sd, FUN_BLOCK_TIMEOUT);
        ++sd->retries;
    }

    sd->type = FUN_SD_V1_SDSC;
    if (version2) {
        r1 = fun_sd_command_(sd, 58, 0);
        if (r1 < 0 || r1) { fun_sd_release_(sd); return fun_sd_fail_(sd, r1 < 0 ? FUN_BLOCK_NO_MEDIA : FUN_BLOCK_IO); }
        sd->ocr = fun_sd_read32_(sd);
        fun_sd_release_(sd);
        if (!(sd->ocr & 0x80000000u)) return fun_sd_fail_(sd, FUN_BLOCK_IO); /* still busy */
        sd->type = (sd->ocr & 0x40000000u) ? FUN_SD_V2_SDHC : FUN_SD_V2_SDSC;
    }
    if (sd->transport.speed) sd->transport.speed(sd->transport.context, 1);

    if (sd->type != FUN_SD_V2_SDHC) {
        r1 = fun_sd_command_(sd, 16, FUN_BLOCK_SIZE);
        fun_sd_release_(sd);
        if (r1) return fun_sd_fail_(sd, r1 < 0 ? FUN_BLOCK_NO_MEDIA : FUN_BLOCK_IO);
    }
    for (unsigned which = 0; which < 2; ++which) {
        uint8_t *reg = which ? sd->cid : sd->csd;
        r1 = fun_sd_command_(sd, which ? 10 : 9, 0);
        if (r1) return fun_sd_fail_(sd, r1 < 0 ? FUN_BLOCK_NO_MEDIA : FUN_BLOCK_IO);
        int error = fun_sd_read_data_(sd, reg, 16);
        if (error) return fun_sd_fail_(sd, error);
        fun_sd_release_(sd);
    }
    unsigned structure = fun_sd_bits_(sd->csd, 127, 126);
    if ((sd->type == FUN_SD_V2_SDHC) != (structure == 1)) return fun_sd_fail_(sd, FUN_BLOCK_IO);
    sd->blocks = fun_sd_csd_blocks(sd->csd);
    if (!sd->blocks) return fun_sd_fail_(sd, FUN_SD_UNSUPPORTED);
    device->block_count = sd->blocks;
    sd->ready = 1;
    return 0;
}

/* ---- Software SPI transport over fun_bus.h ------------------------------ */
#ifdef FUN_BUS_H
typedef struct {
    fun_spi bus;              /* mode must be 0 */
    uint32_t slow_half_us;    /* identification clock, >= 2 (<= 250 kHz) */
    uint32_t fast_half_us;    /* transfer clock, >= 1 */
} fun_sd_soft;

static inline uint8_t fun_sd_soft_exchange_(void *c, uint8_t out)
{
    return fun_spi_transfer(&((fun_sd_soft *)c)->bus, out);
}
static inline void fun_sd_soft_select_(void *c, int asserted)
{
    fun_digital_write(((fun_sd_soft *)c)->bus.select, asserted ? 0 : 1);
}
static inline void fun_sd_soft_speed_(void *c, int fast)
{
    fun_sd_soft *s = (fun_sd_soft *)c;
    s->bus.half_period_us = fast ? s->fast_half_us : s->slow_half_us;
}

/* MISO needs a pull-up (10-100 kOhm) so a removed card reads 0xFF. */
static inline int fun_sd_soft_transport(fun_sd_transport *out, fun_sd_soft *s)
{
    if (!out || !s || s->bus.mode || s->slow_half_us < 2u || !s->fast_half_us) return FUN_BLOCK_INVALID;
    s->bus.half_period_us = s->slow_half_us;
    if (fun_spi_init(&s->bus)) return FUN_BLOCK_INVALID;
    out->context = s; out->exchange = fun_sd_soft_exchange_;
    out->select = fun_sd_soft_select_; out->speed = fun_sd_soft_speed_;
    out->receive = 0; out->send = 0;
    return 0;
}
#endif
#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: MIT */
#ifndef FUN_SDR_IQ_H
#define FUN_SDR_IQ_H
#include <stdint.h>

/* Signed 10-bit DAC inputs. Q occupies bits 19:10, I occupies 9:0.
 * Reject overflow, including samples sign-extended into the unused bits. */
static inline int fun_sdr_pack(int i, int q, uint32_t *word)
{
    if (!word || i < -512 || i > 511 || q < -512 || q > 511) return -1;
    *word = ((uint32_t)i & 1023u) | (((uint32_t)q & 1023u) << 10);
    return 0;
}

/* Sign-extend packed 10-bit I/Q word into [-512, 511].
 * Rejects NULL output pointers and nonzero unused upper bits. */
static inline int fun_sdr_unpack(uint32_t word, int *i, int *q)
{
    if (!i || !q || (word >> 20)) return -1;
    unsigned raw_i = word & 1023u;
    unsigned raw_q = (word >> 10) & 1023u;
    *i = (int)raw_i - (int)((raw_i & 512u) << 1);
    *q = (int)raw_q - (int)((raw_q & 512u) << 1);
    return 0;
}

/* Sign-extend a C5 4-bit I/Q capture byte (I[9:6] high nibble, Q[9:6] low nibble)
 * into [-8, 7]. */
static inline int fun_sdr_unpack_iq4(uint8_t byte, int8_t *i, int8_t *q)
{
    if (!i || !q) return -1;
    unsigned raw_i = (byte >> 4) & 15u;
    unsigned raw_q = byte & 15u;
    *i = (int8_t)((int)raw_i - (int)((raw_i & 8u) << 1));
    *q = (int8_t)((int)raw_q - (int)((raw_q & 8u) << 1));
    return 0;
}

/* Quarter-wave Q15 sine table, 256 phases per turn. */
static inline int fun_sdr_sin(unsigned phase)
{
    static const int16_t quadrant[] = {
        0, 804, 1608, 2410, 3212, 4011, 4808, 5602,
        6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
        12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
        18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
        23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
        27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
        30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
        32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
        32767
    };
    unsigned x = phase & 63u;
    int value = quadrant[(phase & 64u) ? 64u - x : x];
    return (phase & 128u) ? -value : value;
}

/* A whole number of cycles avoids a phase step when the bank repeats.
 * cycles = 0 gives CW, negative cycles select the other sideband. */
static inline int fun_sdr_tone(uint32_t *out, unsigned count, int cycles, unsigned amplitude)
{
    if (!out || !count || count > 16384u || amplitude > 511u ||
        cycles < -(int)((count - 1u) / 2u) || cycles > (int)((count - 1u) / 2u))
        return -1;
    unsigned step = cycles < 0 ? (unsigned)((int)count + cycles) : (unsigned)cycles;
    for (unsigned n = 0, phase = 0; n < count; ++n) {
        unsigned angle = (phase * 256u + count / 2u) / count;
        int i = fun_sdr_sin(angle + 64u) * (int)amplitude / 32767;
        int q = fun_sdr_sin(angle) * (int)amplitude / 32767;
        fun_sdr_pack(i, q, out + n);
        phase += step;
        if (phase >= count) phase -= count;
    }
    return 0;
}
/* Two-stage CIC low-pass and decimator. Feed signed baseband values in
 * chronological order. Unsigned wrap is intentional. At R <= 128 the
 * peak gain R^2 times a signed 16-bit input fits in a signed word. */
typedef struct {
    uint32_t sum[2][2], delay[2][2];
    unsigned ratio, phase;
} fun_sdr_filter;

static inline int fun_sdr_filter_init(fun_sdr_filter *f, unsigned ratio)
{
    if (!f || !ratio || ratio > 128 || (ratio & (ratio - 1u))) return -1;
    for (unsigned n = 0; n < 2u; ++n) {
        f->sum[n][0] = 0u;
        f->sum[n][1] = 0u;
        f->delay[n][0] = 0u;
        f->delay[n][1] = 0u;
    }
    f->ratio = ratio;
    f->phase = 0u;
    return 0;
}

/* 1 = output pair ready, 0 = accumulating, -1 = invalid state. */
static inline int fun_sdr_filter_push(fun_sdr_filter *f, int16_t i, int16_t q,
                                      int16_t out[2])
{
    if (!f || !out || !f->ratio || f->ratio > 128) return -1;
    f->sum[0][0] += (uint32_t)i;
    f->sum[0][1] += (uint32_t)q;
    for (unsigned c = 0; c < 2; ++c) f->sum[1][c] += f->sum[0][c];
    if (++f->phase != f->ratio) return 0;
    f->phase = 0;
    for (unsigned c = 0; c < 2; ++c) {
        uint32_t v = f->sum[1][c];
        for (unsigned n = 0; n < 2; ++n) {
            uint32_t previous = f->delay[n][c];
            f->delay[n][c] = v;
            v -= previous;
        }
        int32_t signed_value = v & 0x80000000u ? -1 - (int32_t)~v : (int32_t)v;
        out[c] = (int16_t)(signed_value / (int32_t)(f->ratio * f->ratio));
    }
    return 1;
}
#endif

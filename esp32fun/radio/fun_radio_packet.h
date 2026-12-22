/* SPDX-License-Identifier: MIT */
#ifndef FUN_RADIO_PACKET_H
#define FUN_RADIO_PACKET_H
#include <stddef.h>
#include <stdint.h>

/* Wire codecs, not a radio controller. All buffers belong to the caller. */
enum {
    FUN_RADIO_INVALID = -1,
    FUN_RADIO_TRUNCATED = -2,
    FUN_RADIO_UNSUPPORTED = -3,
    FUN_RADIO_CAPACITY = -4,
    FUN_RADIO_CRC = -5
};

static inline uint16_t fun_radio_le16(const uint8_t *p)
{ return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8); }
static inline uint32_t fun_radio_le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void fun_radio_put16(uint8_t *p, uint16_t value)
{ p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8); }
static inline void fun_radio_put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}
static inline int fun_radio_equal(const uint8_t *a, const uint8_t *b, size_t count)
{
    for (size_t i = 0; i < count; ++i) if (a[i] != b[i]) return 0;
    return 1;
}
static inline void fun_radio_move(uint8_t *out, const uint8_t *in, size_t count)
{
    /* Defined for overlapping packet buffers. No libc/heap dependency. */
    if ((uintptr_t)out > (uintptr_t)in && (uintptr_t)out - (uintptr_t)in < count) {
        while (count) { --count; out[count] = in[count]; }
    } else {
        for (size_t i = 0; i < count; ++i) out[i] = in[i];
    }
}
#endif

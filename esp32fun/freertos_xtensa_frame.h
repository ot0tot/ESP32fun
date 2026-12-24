/* SPDX-License-Identifier: MIT */
#ifndef FUN_FREERTOS_XTENSA_FRAME_H
#define FUN_FREERTOS_XTENSA_FRAME_H
/* Header 0..63; all 64 physical ARs 64..319; target extra state 320 onward.
 * Offsets are bytes and shared verbatim by C and assembly. */
#define FUN_XT_PC 0
#define FUN_XT_PS 4
#define FUN_XT_WB 8
#define FUN_XT_WS 12
#define FUN_XT_LEVEL 16
#define FUN_XT_AR 64
#if defined(ESP32FUN_ESP32S3)
#define FUN_XT_FRAME_BYTES 736
#elif defined(ESP32FUN_ESP32)
#define FUN_XT_FRAME_BYTES 528
#else
#define FUN_XT_FRAME_BYTES 400
#endif
#ifndef FUN_RTOS_ISR_STACK_BYTES
#define FUN_RTOS_ISR_STACK_BYTES 8192
#endif
#if FUN_RTOS_ISR_STACK_BYTES < 1024 || FUN_RTOS_ISR_STACK_BYTES > 8192 || (FUN_RTOS_ISR_STACK_BYTES % 16)
#error "Xtensa ISR stack must be 16-byte aligned, 1024..8192 bytes"
#endif
#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#define FUN_XT_STATIC_ASSERT static_assert
#else
#define FUN_XT_STATIC_ASSERT _Static_assert
#endif
typedef struct {
    uint32_t header[16];
    uint32_t ar[64];
    uint32_t extra[(FUN_XT_FRAME_BYTES - 320) / 4];
} fun_xtensa_frame;
FUN_XT_STATIC_ASSERT(offsetof(fun_xtensa_frame, ar) == FUN_XT_AR, "AR frame offset");
FUN_XT_STATIC_ASSERT(sizeof(fun_xtensa_frame) == FUN_XT_FRAME_BYTES, "context frame size");
FUN_XT_STATIC_ASSERT(FUN_XT_FRAME_BYTES % 16 == 0, "context stack alignment");
#undef FUN_XT_STATIC_ASSERT
#endif
#endif

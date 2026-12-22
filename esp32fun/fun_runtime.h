/* SPDX-License-Identifier: MIT */
#ifndef FUN_RUNTIME_H
#define FUN_RUNTIME_H
#include <stddef.h>
#include <stdint.h>
#include "fun_features.h"
#ifdef __cplusplus
extern "C" {
#endif
enum {
    FUN_RUNTIME_OK = 0, FUN_RUNTIME_INVALID = -1, FUN_RUNTIME_BUSY = -2,
    FUN_RUNTIME_FULL = -3, FUN_RUNTIME_EMPTY = -4, FUN_RUNTIME_STATE = -5,
    FUN_RUNTIME_OVERFLOW = -6, FUN_RUNTIME_TIMEOUT = -7
};
/* A matched enter/leave pair must preserve the previous interrupt/lock state.
 * Callbacks may be omitted only when all accesses are serialized by the caller.
 * They must never sleep, allocate or call the console. */
typedef uintptr_t fun_critical_token;
typedef struct {
    fun_critical_token (*enter)(void *context);
    void (*leave)(void *context, fun_critical_token token);
    void *context;
} fun_critical_section;
#ifdef __cplusplus
}
#endif
#endif

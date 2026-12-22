/* SPDX-License-Identifier: MIT */
#ifndef FUN_WATCHDOG_NATIVE_TARGET_H
#define FUN_WATCHDOG_NATIVE_TARGET_H
#if defined(ESP32FUN_ESP32C5)
#include "watchdog_native_esp32c5.h"
#else
#include "watchdog_native_base.h"
#endif
#endif

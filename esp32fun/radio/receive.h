/* SPDX-License-Identifier: MIT */
#ifndef FUN_RECEIVE_H
#define FUN_RECEIVE_H
#include "esp32fun.h"
#include "fun_rf_rx_backend.h"
#if defined(ESP32FUN_ESP32C3)
#include "legacy/mac_rx.h"
#elif defined(ESP32FUN_ESP32S3)
#include "xtensa/mac_rx.h"
#elif defined(ESP32FUN_ESP32C5)
#include "modern/mac_rx_defaults.h"
#include "modern/mac_rx.h"
#elif defined(ESP32FUN_ESP32C6)
#include "modern/c6_mac_rx.h"
#elif defined(ESP32FUN_ESP32)
#include "esp32/mac.h"
#include "esp32/mac_init.h"
#include "esp32/rx_queue.h"
#endif
#endif

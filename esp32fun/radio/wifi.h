/* SPDX-License-Identifier: MIT */
#ifndef FUN_WIFI_H
#define FUN_WIFI_H
#include "esp32fun.h"
/* Portable protocol state and the single-owner MAC for this MCU. */
#include "fun_wifi_discovery.h"
#include "fun_wifi_station.h"
#include "fun_espnow.h"
#include "fun_ipv4.h"
#include "fun_dns.h"
#include "fun_tcp.h"
#if defined(ESP32FUN_ESP32C3)
#include "legacy/duplex.h"
#include "legacy/random.h"
#elif defined(ESP32FUN_ESP32S3)
#include "xtensa/duplex.h"
#include "xtensa/random.h"
#elif defined(ESP32FUN_ESP32)
#include "esp32/duplex.h"
#elif defined(ESP32FUN_ESP32C5)
#include "modern/c5_radio.h"
#else
#error "This target has no duplex Wi-Fi MAC adapter"
#endif
#endif

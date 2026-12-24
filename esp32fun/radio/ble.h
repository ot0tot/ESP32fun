/* SPDX-License-Identifier: MIT */
#ifndef FUN_BLE_H
#define FUN_BLE_H
#include "esp32fun.h"
#include "fun_ble_packet.h"
#include "fun_ble_ll.h"
#if defined(ESP32FUN_ESP32)
#include "ble_d4/rf.h"
#include "ble_d4/em.h"
#include "ble_d4/connection.h"
#elif defined(ESP32FUN_ESP32C3) || defined(ESP32FUN_ESP32S3)
#if defined(ESP32FUN_ESP32C3)
#include "legacy/rf_analog_start.h"
#include "legacy/clock80.h"
#include "legacy/pbus_init.h"
#include "legacy/rx_gain.h"
#else
#include "xtensa/phy_power.h"
#include "xtensa/analog.h"
#include "xtensa/rc_cal.h"
#include "xtensa/filter_init.h"
#include "xtensa/rfpll.h"
#include "xtensa/rf_analog_start.h"
#include "xtensa/pbus_init.h"
#include "xtensa/rx_gain.h"
#include "xtensa/clock80.h"
#endif
#include "ble_c3/hw_freq.h"
#include "ble_c3/core.h"
#include "ble_c3/metadata.h"
#include "ble_c3/tx_gain.h"
#include "ble_c3/peripheral.h"
#else
#error "This target has no BLE hardware adapter"
#endif
#endif

/* SPDX-License-Identifier: MIT
 * Translation unit that compiles the secondary-core worker startup/stop
 * backend when the multicore runtime feature is enabled. */
#include "esp32fun.h"
#define FUN_MULTICORE_IMPLEMENTATION
#include "fun_multicore.h"

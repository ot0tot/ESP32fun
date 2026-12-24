/* SPDX-License-Identifier: GPL-3.0-only */
#include "esp32fun.h"
#if defined(ESP32FUN_ESP32C5)
#include "radio/sdr/c5_dma.h"
static fun_sdr_c5_ring ring;
#else
#include "radio/sdr/snapshot.h"
static uint32_t words[1024];
#endif
static fun_rf_rx rf;
static fun_rf_rx_hw_ctx hw;

int main(void)
{
    fun_printf("Send r for one capture\n");
    for (;;) {
        uint8_t cmd;
        if (fun_getchar(&cmd) || cmd != 'r') continue;
#if defined(ESP32FUN_ESP32C5) && !FUN_SDR_C5_PADS_FREE
        fun_printf("C5 pad drive disabled\n");
        continue;
#endif
        int rc = fun_rf_rx_hw_init(&rf, &hw);
        if (!rc) rc = fun_rf_rx_set_freq_khz(&rf, 2437000u);
        if (!rc) rc = fun_rf_rx_set_manual_gain(&rf, 20u);
#if defined(ESP32FUN_ESP32C5)
        if (!rc) rc = fun_sdr_c5_capture(&rf, &ring, FUN_SDR_C5_PADS, 2);
#else
        if (!rc) rc = fun_sdr_snapshot(&rf, words, 1024);
#endif
        fun_rf_rx_deinit(&rf);
        if (rc) { fun_printf("capture error %d\n", rc); continue; }
#if defined(ESP32FUN_ESP32C5)
        fun_printf("IQ4 4096\n");
        for (unsigned b = 0; b < 4; ++b) {
            const volatile uint8_t *block = fun_sdr_c5_block(&ring, b);
            for (unsigned n = 0; n < FUN_SDR_C5_BLOCK; ++n)
                fun_printf("%02x%c", (unsigned)block[n], (n & 15u) == 15u ? '\n' : ' ');
        }
#else
        fun_printf("RAW32 1024\n");
        for (unsigned n = 0; n < 1024; ++n) fun_printf("%08x\n", (unsigned)words[n]);
#endif
        fun_printf("END\n");
    }
}

/* SPDX-License-Identifier: MIT */
/* Build with -D FUN_SDR_TX_ENABLE=1 only on an appropriate RF test fixture.
 * Even enabled, TX requires an explicit console command for every burst. */
#include "radio/sdr/tx.h"

static fun_rf_rx radio;
static fun_rf_rx_hw_ctx hardware;
#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32C6)
#define WORDS 64u
#else
#define WORDS 1024u
#endif
static uint32_t samples[WORDS];

int main(void)
{
    fun_printf("SDR TX: c carrier, t oscillator/tone, b phase reversal\n");
    fun_printf("i I step, q Q step, + positive IQ tone, - negative IQ tone\n");
    for (;;) {
        uint8_t c;
        if (fun_getchar(&c)) continue;
        if (c != 't' && c != 'c' && c != 'b' && c != 'i' && c != 'q' &&
            c != '+' && c != '-') continue;
        if (c == 'i' || c == 'q') {
            for (unsigned n = 0; n < WORDS; ++n) {
                int level = n < WORDS/2 ? 100 : -100;
                fun_sdr_pack(c == 'i' ? level : 0, c == 'q' ? level : 0, samples+n);
            }
        } else {
            int cycles = c == 'c' ? 0 : (c == '-' ? -8 : 8);
            if (fun_sdr_tone(samples, WORDS, cycles, 100)) continue;
        }
        if (c == 'b') {
            /* Reverse phase in the second half of the arbitrary IQ buffer. */
            for (unsigned n = WORDS/2; n < WORDS; ++n)
                samples[n] = samples[(n + WORDS/16) % (WORDS/2)];
        }
#if !defined(FUN_SDR_TX_ENABLE) || !FUN_SDR_TX_ENABLE
        fun_printf("TX disabled, first word %x\n", (unsigned)samples[0]);
        continue;
#endif
        int rc = fun_rf_rx_hw_init(&radio, &hardware);
        if (!rc) rc = fun_rf_rx_set_freq_khz(&radio, 2437000);
        if (!rc) {
#if defined(ESP32FUN_ESP32) || defined(ESP32FUN_ESP32C6)
            if (c == 't' || c == 'c') {
                rc = fun_sdr_oscillator(&radio, c == 'c' ? 0 : 8, 64, 5000);
            } else {
                unsigned rate = c == 'b' ? FUN_SDR_TX_RATE : 1000u;
                rc = fun_sdr_transmit(&radio, samples, WORDS, rate, 0);
            }
#else
            rc = fun_sdr_transmit(&radio, samples, WORDS, FUN_SDR_TX_RATE, 5000);
#endif
        }
        fun_rf_rx_deinit(&radio);
        fun_printf("play %d\n", rc);
        if (rc == FUN_SDR_RESTORE) for (;;) {}
    }
}

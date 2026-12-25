"""Host-compiled C unit tests for Wi-Fi WPA2, BLE, ESP-NOW, IPv4/DHCP, DNS, and TCP."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

C_TEST_SOURCE = r'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "radio/fun_wifi_station.h"
#include "radio/fun_wifi_security.h"
#include "radio/fun_ble_ll.h"
#include "radio/fun_ble_att.h"
#include "radio/fun_espnow.h"
#include "radio/fun_ipv4.h"
#include "radio/fun_dns.h"
#include "radio/fun_tcp.h"

/* Host stubs for hardware EM headers (ble_d4/em.h, ble_c3/em.h). */
static uint8_t fake_d4_em[0x2000];
static uint32_t fake_d4_writes[8];
static uint32_t fake_c3_regs[256];
static inline uint32_t fake_c3_read32(uintptr_t addr) {
    return fake_c3_regs[((addr - 0x60031000u) >> 2) & 255u];
}
static inline void fake_c3_write32(uintptr_t addr, uint32_t val) {
    fake_c3_regs[((addr - 0x60031000u) >> 2) & 255u] = val;
}
#define ESP32_RADIO_WRITE(addr, val) ((void)(fake_d4_writes[((addr) >> 4) & 7u] = (uint32_t)(val)))
#define ESP32_RADIO_READ(addr) (0u)
#define ESP32_RADIO_DELAY(us) ((void)(us))
#define esp32_radio_update(addr, mask, val) ((void)0)
#define FUN_BLE_D4_BASE 0x3ff71200u
#define FUN_BLE_D4_CNTL (FUN_BLE_D4_BASE + 0x00u)
#define FUN_BLE_D4_INTCNTL (FUN_BLE_D4_BASE + 0x0cu)
#define FUN_BLE_D4_EM ((uintptr_t)fake_d4_em)
#define FUN_BLE_D4_CORE_H
#define FUN_BLE_C3_READ32(addr) fake_c3_read32(addr)
#define FUN_BLE_C3_WRITE32(addr, val) fake_c3_write32(addr, val)
#define fun_ble_c3_update(addr, mask, val) fake_c3_write32((addr), (fake_c3_read32(addr) & ~(mask)) | ((val) & (mask)))
#define FUN_BLE_C3_PTI_H
typedef struct { uint32_t dummy; } fun_ble_c3_pti_state;
#define FUN_BLE_C3_HW_FREQ_H
#define FUN_BLE_C3_CORE_H
#define FUN_BLE_C3_METADATA_H
#define FUN_BLE_C3_TX_GAIN_H
#include "radio/ble_d4/em.h"
#include "radio/ble_d4/connection.h"
#include "radio/ble_c3/em.h"
typedef struct { fun_ble_c3_clock start; } fun_ble_c3_rx_metadata;
static inline int64_t fun_ble_c3_clock_elapsed(fun_ble_c3_clock a, fun_ble_c3_clock b) {
    uint32_t d = (a.halfslot - b.halfslot) & 0x0fffffffu;
    int32_t s = (int32_t)d;
    if (d & 0x08000000u) s -= 0x10000000;
    return (int64_t)s * 625 + (int)a.half_us - (int)b.half_us;
}
static inline int fun_ble_c3_rx_metadata_get(fun_ble_c3_em *m, unsigned idx,
    unsigned ctx, unsigned sync_us, fun_ble_c3_rx_metadata *out) {
    (void)m; (void)idx; (void)ctx; (void)sync_us; (void)out; return 0;
}
#include "radio/ble_c3/peripheral.h"

/* --- Helper: deterministic RNG for WPA2 tests --- */
static uint8_t test_rng_seed = 0x21;
static int test_rng(void *user, uint8_t *out, size_t n) {
    (void)user;
    for (size_t i = 0; i < n; ++i) out[i] = (uint8_t)(test_rng_seed + i + 1u);
    test_rng_seed = (uint8_t)(test_rng_seed + 0x37u);
    return 0;
}

/* --- Helper: RFC 3394 AES Key Wrap for building AP M3/G1 frames --- */
static int test_aes_wrap(const uint8_t kek[16], const uint8_t *plain, size_t n, uint8_t *out) {
    assert(n >= 16 && (n % 8) == 0 && n <= 64);
    uint8_t a[8], b[16];
    memset(a, 0xa6, 8);
    memcpy(out + 8, plain, n);
    unsigned blocks = (unsigned)(n / 8);
    for (unsigned j = 0; j < 6; ++j) {
        for (unsigned i = 1; i <= blocks; ++i) {
            uint64_t t = (uint64_t)blocks * j + i;
            memcpy(b, a, 8);
            memcpy(b + 8, out + 8 * i, 8);
            assert(fun_wifi_aes128_software(kek, b, b, 0) == 0);
            uint64_t av = fun_wifi_be64(b) ^ t;
            fun_wifi_put_be64(a, av);
            memcpy(out + 8 * i, b + 8, 8);
        }
    }
    memcpy(out, a, 8);
    return (int)(n + 8);
}

static size_t build_eapol_m1(uint8_t *out, uint64_t replay, const uint8_t anonce[32]) {
    memset(out, 0, 99);
    out[0] = 2; out[1] = 3;
    fun_wifi_put_be16(out + 2, 95);
    out[4] = 2;
    fun_wifi_put_be16(out + 5, 0x008au);
    fun_wifi_put_be16(out + 7, 16);
    fun_wifi_put_be64(out + 9, replay);
    memcpy(out + 17, anonce, 32);
    return 99;
}

static size_t build_eapol_m3(uint8_t *out, const uint8_t ptk[48], uint64_t replay,
                             const uint8_t anonce[32], const uint8_t gtk[16],
                             unsigned key_id, uint64_t rsc) {
    uint8_t plain[48];
    memcpy(plain, fun_wifi_wpa2_rsn_ie, 22);
    plain[22] = 221; plain[23] = 22;
    plain[24] = 0; plain[25] = 15; plain[26] = 172; plain[27] = 1;
    plain[28] = (uint8_t)(key_id & 3u); plain[29] = 0;
    memcpy(plain + 30, gtk, 16);
    plain[46] = 0xdd; plain[47] = 0;
    uint8_t wrapped[56];
    int wlen = test_aes_wrap(ptk + 16, plain, sizeof(plain), wrapped);
    memset(out, 0, 99 + (size_t)wlen);
    out[0] = 2; out[1] = 3;
    fun_wifi_put_be16(out + 2, (unsigned)(95 + wlen));
    out[4] = 2;
    fun_wifi_put_be16(out + 5, 0x13cau);
    fun_wifi_put_be16(out + 7, 16);
    fun_wifi_put_be64(out + 9, replay);
    memcpy(out + 17, anonce, 32);
    for (unsigned i = 0; i < 6; ++i) out[65 + i] = (uint8_t)(rsc >> (8u * i));
    fun_wifi_put_be16(out + 97, (unsigned)wlen);
    memcpy(out + 99, wrapped, (size_t)wlen);
    uint8_t mic[20];
    assert(fun_wifi_wpa2_mic(ptk, out, 99 + (size_t)wlen, mic) == 0);
    memcpy(out + 81, mic, 16);
    return 99 + (size_t)wlen;
}

static size_t build_eapol_g1(uint8_t *out, const uint8_t ptk[48], uint64_t replay,
                             const uint8_t gtk[16], unsigned key_id, uint64_t rsc) {
    uint8_t plain[24];
    plain[0] = 221; plain[1] = 22;
    plain[2] = 0; plain[3] = 15; plain[4] = 172; plain[5] = 1;
    plain[6] = (uint8_t)(key_id & 3u); plain[7] = 0;
    memcpy(plain + 8, gtk, 16);
    uint8_t wrapped[32];
    int wlen = test_aes_wrap(ptk + 16, plain, sizeof(plain), wrapped);
    memset(out, 0, 99 + (size_t)wlen);
    out[0] = 2; out[1] = 3;
    fun_wifi_put_be16(out + 2, (unsigned)(95 + wlen));
    out[4] = 2;
    fun_wifi_put_be16(out + 5, 0x1382u);
    fun_wifi_put_be16(out + 7, 16);
    fun_wifi_put_be64(out + 9, replay);
    for (unsigned i = 0; i < 6; ++i) out[65 + i] = (uint8_t)(rsc >> (8u * i));
    fun_wifi_put_be16(out + 97, (unsigned)wlen);
    memcpy(out + 99, wrapped, (size_t)wlen);
    uint8_t mic[20];
    assert(fun_wifi_wpa2_mic(ptk, out, 99 + (size_t)wlen, mic) == 0);
    memcpy(out + 81, mic, 16);
    return 99 + (size_t)wlen;
}

static size_t build_beacon(uint8_t *out, const uint8_t bssid[6], const char *ssid,
                           uint8_t channel, int include_rsn, int privacy) {
    const uint8_t bcast[6] = {255, 255, 255, 255, 255, 255};
    fun_wifi_header(out, 0x0080u, bcast, bssid, bssid, 10);
    memset(out + 24, 0, 12);
    fun_radio_put16(out + 32, 100);
    fun_radio_put16(out + 34, (uint16_t)(1u | (privacy ? 16u : 0u)));
    size_t n = 36;
    size_t slen = strlen(ssid);
    out[n++] = 0; out[n++] = (uint8_t)slen;
    memcpy(out + n, ssid, slen); n += slen;
    out[n++] = 1; out[n++] = 2; out[n++] = 0x82; out[n++] = 0x84;
    out[n++] = 3; out[n++] = 1; out[n++] = channel;
    if (include_rsn) {
        memcpy(out + n, fun_wifi_wpa2_rsn_ie, sizeof(fun_wifi_wpa2_rsn_ie));
        n += sizeof(fun_wifi_wpa2_rsn_ie);
    }
    return n;
}

static void setup_wpa2_station(fun_wifi_station *st, fun_wifi_wpa2 *sec,
                               const uint8_t sta_mac[6], const uint8_t ap_mac[6],
                               const uint8_t pmk[32], uint8_t ptk_out[48],
                               uint8_t gtk1[16]) {
    uint8_t bcn[256];
    size_t blen = build_beacon(bcn, ap_mac, "testap", 6, 1, 1);
    fun_wifi_bss bss;
    assert(fun_wifi_bss_parse(bcn, blen, 6, &bss) == 0);

    fun_wifi_station_config cfg;
    fun_wifi_station_config_defaults(&cfg);
    memcpy(cfg.address, sta_mac, 6);
    memcpy(cfg.ssid, "testap", 6);
    cfg.ssid_bytes = 6;
    cfg.rates[0] = 2; cfg.rates[1] = 4; cfg.rate_count = 2;
    cfg.security = FUN_WIFI_SECURITY_WPA2_PSK;
    assert(fun_wifi_station_init(st, &cfg) == 0);
    assert(fun_wifi_wpa2_init(sec, pmk, sta_mac, NULL, test_rng, NULL) == 0);
    assert(fun_wifi_station_bind_wpa2(st, sec) == 0);
    assert(fun_wifi_station_join(st, &bss, 0, 100) == 0);

    /* Auth TX/RX (with trailing vendor IE to verify relaxed Auth check) */
    uint8_t tx[512];
    fun_wifi_station_tx_info info;
    assert(fun_wifi_station_tx(st, 100, tx, sizeof(tx), &info) > 0);
    assert(fun_wifi_station_tx_done(st, info.token, 1, 101) == 0);
    uint8_t auth_rx[64];
    fun_wifi_header(auth_rx, 0x00b0u, sta_mac, ap_mac, ap_mac, 1);
    fun_radio_put16(auth_rx + 24, 0);
    fun_radio_put16(auth_rx + 26, 2);
    fun_radio_put16(auth_rx + 28, 0);
    auth_rx[30] = 221; auth_rx[31] = 3; auth_rx[32] = 0; auth_rx[33] = 1; auth_rx[34] = 2;
    assert(fun_wifi_station_rx(st, auth_rx, 35, 105) == 1);

    /* Assoc TX/RX (mixed WPA1+WPA2 IE + 802.11n/ac/ax BSS Membership Selectors) */
    assert(fun_wifi_station_tx(st, 110, tx, sizeof(tx), &info) > 0);
    assert(fun_wifi_station_tx_done(st, info.token, 1, 111) == 0);
    uint8_t assoc_rx[128];
    fun_wifi_header(assoc_rx, 0x0010u, sta_mac, ap_mac, ap_mac, 2);
    fun_radio_put16(assoc_rx + 24, 0x0011u); /* ESS + Privacy */
    fun_radio_put16(assoc_rx + 26, 0);
    fun_radio_put16(assoc_rx + 28, 0xc007u); /* AID 7 */
    size_t n = 30;
    assoc_rx[n++] = 1; assoc_rx[n++] = 5;
    assoc_rx[n++] = 0x82; assoc_rx[n++] = 0x84;
    assoc_rx[n++] = 0xfd; assoc_rx[n++] = 0xfe; assoc_rx[n++] = 0xff;
    /* WPA1 vendor IE */
    const uint8_t wpa1_ie[] = {
        221, 22, 0x00, 0x50, 0xf2, 1, 1, 0,
        0x00, 0x50, 0xf2, 4, 1, 0, 0x00, 0x50, 0xf2, 4,
        1, 0, 0x00, 0x50, 0xf2, 2
    };
    memcpy(assoc_rx + n, wpa1_ie, sizeof(wpa1_ie)); n += sizeof(wpa1_ie);
    memcpy(assoc_rx + n, fun_wifi_wpa2_rsn_ie, sizeof(fun_wifi_wpa2_rsn_ie)); n += sizeof(fun_wifi_wpa2_rsn_ie);
    assert(fun_wifi_station_rx(st, assoc_rx, n, 115) == 1);
    assert(st->state == FUN_WIFI_STATION_KEY_EXCHANGE);

    /* Initial 4-way handshake */
    uint8_t anonce[32];
    for (unsigned i = 0; i < 32; ++i) anonce[i] = (uint8_t)(0xa0u + i);
    uint8_t m1[256], frame[512];
    size_t m1_len = build_eapol_m1(m1, 1, anonce);
    int flen = fun_wifi_data_build(frame, sizeof(frame), 2, sta_mac, ap_mac, ap_mac, 3, 0x888e, m1, m1_len);
    assert(flen > 0);
    assert(fun_wifi_station_rx(st, frame, (size_t)flen, 120) == 1);

    int txlen = fun_wifi_station_tx(st, 121, tx, sizeof(tx), &info);
    assert(txlen > 0);
    assert(!(tx[1] & 0x40u)); /* Initial M2 plaintext */
    fun_wifi_msdu m2_msdu;
    assert(fun_wifi_data_parse(tx, (size_t)txlen, &m2_msdu) == 0);
    uint8_t snonce[32];
    memcpy(snonce, m2_msdu.payload + 17, 32);
    fun_wifi_wpa2_ptk(pmk, sta_mac, ap_mac, snonce, anonce, ptk_out);
    assert(fun_wifi_station_tx_done(st, info.token, 1, 122) == 0);

    uint8_t m3[256];
    size_t m3_len = build_eapol_m3(m3, ptk_out, 2, anonce, gtk1, 1, 10);
    flen = fun_wifi_data_build(frame, sizeof(frame), 2, sta_mac, ap_mac, ap_mac, 4, 0x888e, m3, m3_len);
    assert(flen > 0);
    assert(fun_wifi_station_rx(st, frame, (size_t)flen, 125) == 1);

    /* Before M4 tx_done, station is not yet ready */
    assert(fun_wifi_wpa2_ready(sec) == 0);
    txlen = fun_wifi_station_tx(st, 126, tx, sizeof(tx), &info);
    assert(txlen > 0);
    assert(!(tx[1] & 0x40u)); /* Initial M4 plaintext */
    assert(fun_wifi_station_tx_done(st, info.token, 1, 127) == 0);

    assert(fun_wifi_wpa2_ready(sec) == 1);
    assert(fun_wifi_station_ready(st) == 1);
    assert(st->state == FUN_WIFI_STATION_CONNECTED);
    assert(sec->gtk_valid == (1u << 1));
    assert(memcmp(sec->ptk, ptk_out, 48) == 0);
}

static void test_wpa2_security(void) {
    const uint8_t sta_mac[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    const uint8_t ap_mac[6] = {0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee};
    uint8_t pmk[32], ptk1[48], gtk1[16], gtk2[16];
    for (unsigned i = 0; i < 32; ++i) pmk[i] = (uint8_t)(0x10u + i);
    for (unsigned i = 0; i < 16; ++i) { gtk1[i] = (uint8_t)(0x60u + i); gtk2[i] = (uint8_t)(0x80u + i); }

    fun_wifi_station st;
    fun_wifi_wpa2 sec;
    setup_wpa2_station(&st, &sec, sta_mac, ap_mac, pmk, ptk1, gtk1);

    /* 1. Spoofed plaintext EAPOL M1 with replay=UINT64_MAX must be rejected */
    uint8_t evil_anonce[32], m1[256], frame[512], scratch[1600];
    memset(evil_anonce, 0xee, sizeof(evil_anonce));
    size_t m1_len = build_eapol_m1(m1, UINT64_MAX, evil_anonce);
    assert(fun_wifi_wpa2_receive(&sec, m1, m1_len, 200) < 0);
    assert(fun_wifi_wpa2_ready(&sec) == 1);
    assert(sec.replay == 2u);

    int flen = fun_wifi_data_build(frame, sizeof(frame), 2, sta_mac, ap_mac, ap_mac, 5, 0x888e, m1, m1_len);
    fun_wifi_msdu msdu;
    assert(fun_wifi_station_data_rx(&st, frame, (size_t)flen, scratch, sizeof(scratch), &msdu, 201) < 0);
    assert(fun_wifi_wpa2_ready(&sec) == 1);
    assert(st.state == FUN_WIFI_STATION_CONNECTED);
    assert(sec.replay == 2u);

    /* 2. Spoofed beacon without RSN IE must not tear down connected WPA2 station */
    uint8_t bcn[256];
    size_t blen = build_beacon(bcn, ap_mac, "testap", 6, 0, 0);
    assert(fun_wifi_station_rx(&st, bcn, blen, 250) == 0);
    assert(st.state == FUN_WIFI_STATION_CONNECTED);
    assert(fun_wifi_station_ready(&st) == 1);
    assert(st.last_beacon_ms == 127u); /* not refreshed by spoofed beacon */

    /* 3. Failed reassociate to incompatible open BSS preserves existing connection */
    fun_wifi_bss open_bss;
    assert(fun_wifi_bss_parse(bcn, blen, 6, &open_bss) == 0);
    uint16_t saved_aid = st.aid;
    assert(fun_wifi_station_join(&st, &open_bss, 1, 260) == FUN_WIFI_STATION_NOT_READY);
    assert(st.state == FUN_WIFI_STATION_CONNECTED);
    assert(st.aid == saved_aid);
    assert(fun_wifi_wpa2_ready(&sec) == 1);

    /* 4. rx_secure must not consume rx_pn for non-EAPOL protected data frames */
    uint64_t ap_tx_pn = 100;
    uint8_t data_plain[512], data_enc[512];
    const uint8_t ip_payload[4] = {1, 2, 3, 4};
    int dlen = fun_wifi_data_build(data_plain, sizeof(data_plain), 2, sta_mac, ap_mac, ap_mac, 6, 0x0800, ip_payload, sizeof(ip_payload));
    int elen = fun_wifi_ccmp_seal(&sec.crypto, ptk1 + 32, &ap_tx_pn, 0, data_plain, (size_t)dlen, data_enc, sizeof(data_enc));
    assert(elen > 0);
    uint64_t pn_before = sec.rx_pn[16];
    assert(fun_wifi_station_rx_secure(&st, data_enc, (size_t)elen, scratch, sizeof(scratch), 270) == 0);
    assert(sec.rx_pn[16] == pn_before);
    assert(fun_wifi_station_data_rx(&st, data_enc, (size_t)elen, scratch, sizeof(scratch), &msdu, 271) == 0);
    assert(msdu.ether_type == 0x0800 && msdu.bytes == 4 && memcmp(msdu.payload, ip_payload, 4) == 0);

    /* 5. GTK rotation invalidates and zeroes retired key_id=1 */
    const uint8_t bcast[6] = {255, 255, 255, 255, 255, 255};
    uint64_t gtk1_pn = 15, gtk2_pn = 20;
    uint8_t g1_plain[512], g1_enc[512], g2_enc[512];
    int glen = fun_wifi_data_build(g1_plain, sizeof(g1_plain), 2, bcast, ap_mac, ap_mac, 7, 0x0800, ip_payload, sizeof(ip_payload));
    int g1_elen = fun_wifi_ccmp_seal(&sec.crypto, gtk1, &gtk1_pn, 1, g1_plain, (size_t)glen, g1_enc, sizeof(g1_enc));
    assert(g1_elen > 0);
    assert(fun_wifi_wpa2_open(&sec, g1_enc, (size_t)g1_elen, scratch, sizeof(scratch)) > 0);

    /* Send encrypted Group Key M1 rotating to key_id=2 */
    uint8_t gk1[256], gk1_frame[512], gk1_enc[512];
    size_t gk1_len = build_eapol_g1(gk1, ptk1, 3, gtk2, 2, 20);
    int kflen = fun_wifi_data_build(gk1_frame, sizeof(gk1_frame), 2, sta_mac, ap_mac, ap_mac, 8, 0x888e, gk1, gk1_len);
    int kelen = fun_wifi_ccmp_seal(&sec.crypto, ptk1 + 32, &ap_tx_pn, 0, gk1_frame, (size_t)kflen, gk1_enc, sizeof(gk1_enc));
    assert(kelen > 0);
    assert(fun_wifi_station_data_rx(&st, gk1_enc, (size_t)kelen, scratch, sizeof(scratch), &msdu, 280) == FUN_RADIO_UNSUPPORTED);
    /* Complete G2 TX */
    uint8_t tx[512];
    fun_wifi_station_tx_info info;
    int txlen = fun_wifi_station_tx(&st, 281, tx, sizeof(tx), &info);
    assert(txlen > 0 && (tx[1] & 0x40u));
    assert(fun_wifi_station_tx_done(&st, info.token, 1, 282) == 0);

    /* Old GTK slot 1 must be cleared and rejected */
    assert(sec.gtk_valid == (1u << 2));
    uint8_t zero16[16] = {0};
    assert(memcmp(sec.gtk[1], zero16, 16) == 0);
    assert(fun_wifi_wpa2_open(&sec, g1_enc, (size_t)g1_elen, scratch, sizeof(scratch)) == FUN_WIFI_CRYPTO_NOT_READY);

    /* New GTK slot 2 must decrypt cleanly */
    int g2_elen = fun_wifi_ccmp_seal(&sec.crypto, gtk2, &gtk2_pn, 2, g1_plain, (size_t)glen, g2_enc, sizeof(g2_enc));
    assert(g2_elen > 0);
    assert(fun_wifi_wpa2_open(&sec, g2_enc, (size_t)g2_elen, scratch, sizeof(scratch)) > 0);

    /* 6. PTK rekey encrypts M2 and M4 under OLD PTK and installs NEW PTK only on M4 tx_done */
    uint8_t rekey_anonce[32], rk_m1[256], rk_frame[512], rk_enc[512], tx_dec[512];
    for (unsigned i = 0; i < 32; ++i) rekey_anonce[i] = (uint8_t)(0xd0u + i);
    size_t rkm1_len = build_eapol_m1(rk_m1, 4, rekey_anonce);
    kflen = fun_wifi_data_build(rk_frame, sizeof(rk_frame), 2, sta_mac, ap_mac, ap_mac, 9, 0x888e, rk_m1, rkm1_len);
    kelen = fun_wifi_ccmp_seal(&sec.crypto, ptk1 + 32, &ap_tx_pn, 0, rk_frame, (size_t)kflen, rk_enc, sizeof(rk_enc));
    assert(fun_wifi_station_data_rx(&st, rk_enc, (size_t)kelen, scratch, sizeof(scratch), &msdu, 300) == FUN_RADIO_UNSUPPORTED);
    assert(fun_wifi_wpa2_ready(&sec) == 1);
    assert(sec.replay == 3u); /* unauthenticated M1 must not advance replay */

    txlen = fun_wifi_station_tx(&st, 301, tx, sizeof(tx), &info);
    assert(txlen > 0);
    assert((tx[1] & 0x40u) != 0); /* Rekey M2 MUST be CCMP-protected under old PTK */
    uint64_t ap_rx_pn = 0;
    int declen = fun_wifi_ccmp_open(&sec.crypto, ptk1 + 32, &ap_rx_pn, 0, tx, (size_t)txlen, tx_dec, sizeof(tx_dec));
    assert(declen > 0);
    fun_wifi_msdu rkm2_msdu;
    assert(fun_wifi_data_parse(tx_dec, (size_t)declen, &rkm2_msdu) == 0);
    uint8_t snonce2[32], ptk2[48];
    memcpy(snonce2, rkm2_msdu.payload + 17, 32);
    fun_wifi_wpa2_ptk(pmk, sta_mac, ap_mac, snonce2, rekey_anonce, ptk2);
    assert(memcmp(ptk1, ptk2, 48) != 0);
    assert(fun_wifi_station_tx_done(&st, info.token, 1, 302) == 0);

    /* M1 retransmission with incremented replay counter + same ANonce MUST reuse SNonce */
    size_t rkm1_retry_len = build_eapol_m1(rk_m1, 5, rekey_anonce);
    kflen = fun_wifi_data_build(rk_frame, sizeof(rk_frame), 2, sta_mac, ap_mac, ap_mac, 10, 0x888e, rk_m1, rkm1_retry_len);
    kelen = fun_wifi_ccmp_seal(&sec.crypto, ptk1 + 32, &ap_tx_pn, 0, rk_frame, (size_t)kflen, rk_enc, sizeof(rk_enc));
    assert(fun_wifi_station_data_rx(&st, rk_enc, (size_t)kelen, scratch, sizeof(scratch), &msdu, 303) == FUN_RADIO_UNSUPPORTED);
    assert(sec.replay == 3u);
    assert(sec.candidate_replay == 5u);
    txlen = fun_wifi_station_tx(&st, 303, tx, sizeof(tx), &info);
    assert(txlen > 0);
    declen = fun_wifi_ccmp_open(&sec.crypto, ptk1 + 32, &ap_rx_pn, 0, tx, (size_t)txlen, tx_dec, sizeof(tx_dec));
    assert(declen > 0);
    assert(fun_wifi_data_parse(tx_dec, (size_t)declen, &rkm2_msdu) == 0);
    assert(memcmp(rkm2_msdu.payload + 17, snonce2, 32) == 0);
    assert(fun_wifi_be64(rkm2_msdu.payload + 9) == 5u);
    assert(fun_wifi_station_tx_done(&st, info.token, 1, 304) == 0);

    /* Replay of older M1 (replay=4 < candidate_replay=5) must be rejected */
    assert(fun_wifi_wpa2_receive_ex(&sec, rk_m1, build_eapol_m1(rk_m1, 4, rekey_anonce), 1, 304) == FUN_WIFI_CRYPTO_REPLAY);
    /* Replay of M1 at or below authenticated replay counter must be rejected */
    assert(fun_wifi_wpa2_receive_ex(&sec, rk_m1, build_eapol_m1(rk_m1, 3, rekey_anonce), 1, 304) == FUN_WIFI_CRYPTO_REPLAY);

    /* Rekey M3 (encrypted under old PTK, MIC under original ptk2) must succeed */
    uint8_t rk_m3[256];
    size_t rkm3_len = build_eapol_m3(rk_m3, ptk2, 6, rekey_anonce, gtk2, 2, 25);
    kflen = fun_wifi_data_build(rk_frame, sizeof(rk_frame), 2, sta_mac, ap_mac, ap_mac, 11, 0x888e, rk_m3, rkm3_len);
    kelen = fun_wifi_ccmp_seal(&sec.crypto, ptk1 + 32, &ap_tx_pn, 0, rk_frame, (size_t)kflen, rk_enc, sizeof(rk_enc));
    assert(fun_wifi_station_data_rx(&st, rk_enc, (size_t)kelen, scratch, sizeof(scratch), &msdu, 305) == FUN_RADIO_UNSUPPORTED);

    /* MUST still hold OLD ptk1 and non-zero tx_pn BEFORE M4 tx_done! */
    assert(memcmp(sec.ptk, ptk1, 48) == 0);
    assert(sec.tx_pn > 0);
    assert(sec.pending_install == 1 && sec.tx_kind == 4u);

    /* G1 arriving while M4 awaits tx_done must return NOT_READY and preserve queued M4 */
    uint8_t gtk3[16];
    for (unsigned i = 0; i < 16; ++i) gtk3[i] = (uint8_t)(0xa0u + i);
    uint8_t g1_collision[256];
    size_t g1_col_len = build_eapol_g1(g1_collision, ptk1, 7, gtk3, 3, 30);
    assert(fun_wifi_wpa2_receive_ex(&sec, g1_collision, g1_col_len, 1, 305) == FUN_WIFI_CRYPTO_NOT_READY);
    assert(sec.tx_kind == 4u && sec.pending_install == 1);
    assert(sec.gtk_valid == (1u << 2));
    assert(sec.replay == 6u);

    txlen = fun_wifi_station_tx(&st, 306, tx, sizeof(tx), &info);
    assert(txlen > 0);
    assert((tx[1] & 0x40u) != 0); /* Rekey M4 MUST be CCMP-protected under old PTK */
    declen = fun_wifi_ccmp_open(&sec.crypto, ptk1 + 32, &ap_rx_pn, 0, tx, (size_t)txlen, tx_dec, sizeof(tx_dec));
    assert(declen > 0);
    /* Still old PTK until tx_done completes */
    assert(memcmp(sec.ptk, ptk1, 48) == 0);
    assert(fun_wifi_station_tx_done(&st, info.token, 1, 307) == 0);

    /* NOW new PTK must be installed and tx_pn reset to 0 */
    assert(memcmp(sec.ptk, ptk2, 48) == 0);
    assert(sec.tx_pn == 0);
    assert(sec.pairwise_installs == 2u);

    /* 6b. rx_secure must return 0 for group-addressed CCMP 0x888e without burning gtk_rx_pn */
    uint8_t grp_eapol_plain[512], grp_eapol_enc[512], dummy_g1[256];
    gtk2_pn = 30; /* above rekey M3 RSC=25 */
    size_t dummy_g1_len = build_eapol_g1(dummy_g1, ptk2, 8, gtk3, 3, 30);
    int ge_len = fun_wifi_data_build(grp_eapol_plain, sizeof(grp_eapol_plain), 2, bcast, ap_mac, ap_mac, 12, 0x888e, dummy_g1, dummy_g1_len);
    int ge_elen = fun_wifi_ccmp_seal(&sec.crypto, gtk2, &gtk2_pn, 2, grp_eapol_plain, (size_t)ge_len, grp_eapol_enc, sizeof(grp_eapol_enc));
    assert(ge_elen > 0);
    uint64_t gtk_pn_before = sec.gtk_rx_pn[2][16];
    assert(fun_wifi_station_rx_secure(&st, grp_eapol_enc, (size_t)ge_elen, scratch, sizeof(scratch), 308) == 0);
    assert(sec.gtk_rx_pn[2][16] == gtk_pn_before);
    /* Unicast CCMP to another STA returns 0 without touching rx_pn */
    const uint8_t other_sta[6] = {0x02, 0x99, 0x88, 0x77, 0x66, 0x55};
    uint8_t other_plain[512], other_enc[512];
    int o_len = fun_wifi_data_build(other_plain, sizeof(other_plain), 2, other_sta, ap_mac, ap_mac, 13, 0x888e, dummy_g1, dummy_g1_len);
    int o_elen = fun_wifi_ccmp_seal(&sec.crypto, ptk2 + 32, &ap_tx_pn, 0, other_plain, (size_t)o_len, other_enc, sizeof(other_enc));
    assert(o_elen > 0);
    uint64_t rx_pn_before = sec.rx_pn[16];
    assert(fun_wifi_station_rx_secure(&st, other_enc, (size_t)o_elen, scratch, sizeof(scratch), 309) == 0);
    assert(sec.rx_pn[16] == rx_pn_before);
    /* Group frame must still open cleanly via wpa2_open (PN was not burned) */
    assert(fun_wifi_wpa2_open(&sec, grp_eapol_enc, (size_t)ge_elen, scratch, sizeof(scratch)) > 0);

    /* 7. fun_wifi_wpa2_deinit zeroes PMK and entire context */
    fun_wifi_wpa2_deinit(&sec);
    uint8_t zero32[32] = {0};
    assert(memcmp(sec.pmk, zero32, 32) == 0);
    assert(sec.initialized == 0);

    /* 8. rx_secure returns NOT_READY when security context is not established */
    assert(fun_wifi_wpa2_init(&sec, pmk, sta_mac, NULL, test_rng, NULL) == 0);
    assert(fun_wifi_station_rx_secure(&st, grp_eapol_enc, (size_t)ge_elen, scratch, sizeof(scratch), 310) == FUN_WIFI_CRYPTO_NOT_READY);
    fun_wifi_wpa2_deinit(&sec);
}

static void build_connect_ind(uint8_t ind[36], uint8_t hdr0, const uint8_t peer[6],
                              const uint8_t own[6], uint32_t aa, uint16_t interval,
                              uint16_t woff, uint8_t wsize, uint16_t timeout) {
    memset(ind, 0, 36);
    ind[0] = hdr0; ind[1] = 34;
    memcpy(ind + 2, peer, 6);
    memcpy(ind + 8, own, 6);
    fun_radio_put32(ind + 14, aa);
    ind[18] = 0x55; ind[19] = 0x55; ind[20] = 0x55;
    ind[21] = wsize;
    fun_radio_put16(ind + 22, woff);
    fun_radio_put16(ind + 24, interval);
    fun_radio_put16(ind + 26, 0);
    fun_radio_put16(ind + 28, timeout);
    ind[30] = 0xff; ind[31] = 0xff; ind[32] = 0xff; ind[33] = 0xff; ind[34] = 0x1f;
    ind[35] = 7u; /* hop=7, sca=0 */
}

static void test_ble(void) {
    const uint8_t own[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0xc0};
    const uint8_t peer[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xc1};
    const uint32_t aa = 0x50655dabu;

    /* 1. BLE LL CRC-fail in ESTABLISHING stays ESTABLISHING and doesn't shift anchor */
    fun_ble_ll ll;
    assert(fun_ble_ll_init(&ll, own, 1, 50, 0x1234) == 0);
    assert(fun_ble_ll_advertise(&ll, (const uint8_t *)"\x02\x01\x06", 3, NULL, 0, 100000u, 0) == 0);
    uint8_t adv[48];
    fun_ble_ll_job job;
    int advlen = fun_ble_ll_adv_prepare(&ll, 0, 0, adv, sizeof(adv), &job);
    assert(advlen > 0);
    assert(fun_ble_ll_tx_complete(&ll, &job, 0, 1) == 0);

    uint8_t ind[36];
    build_connect_ind(ind, 0xc5, peer, own, aa, 20, 2, 2, 100);
    uint64_t ind_end = ll.adv_end_us + 150u + fun_ble_ll_airtime_us(36);
    assert(fun_ble_ll_adv_receive(&ll, ind, 36, job.channel, ll.adv_end_us + 150u,
                                  ind_end, 1, adv, sizeof(adv), &job) == 0);
    assert(ll.state == FUN_BLE_LL_ESTABLISHING);

    fun_ble_ll_window win;
    assert(fun_ble_ll_window_next(&ll, ll.anchor_min_us, &win) == 0);
    uint64_t bad_start = win.open_us + 10;
    uint8_t empty[2] = {0x01, 0x00};
    assert(fun_ble_ll_receive(&ll, aa, win.channel, bad_start, bad_start + fun_ble_ll_airtime_us(2),
                              empty, 2, 0) == FUN_RADIO_CRC);
    assert(ll.state == FUN_BLE_LL_ESTABLISHING);

    /* Good packet transitions to CONNECTED */
    assert(fun_ble_ll_window_next(&ll, ll.anchor_min_us, &win) == 0);
    uint64_t good_start = win.open_us + 200;
    assert(fun_ble_ll_receive(&ll, aa, win.channel, good_start, good_start + fun_ble_ll_airtime_us(2),
                              empty, 2, 1) == 0);
    assert(ll.state == FUN_BLE_LL_CONNECTED);
    assert(ll.tx_sn == 0 && ll.rx_sn == 1);

    /* Finish reply so next event opens cleanly */
    uint8_t out_pdu[32];
    int txlen = fun_ble_ll_tx_prepare(&ll, ll.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen > 0);
    assert(fun_ble_ll_tx_complete(&ll, &job, ll.reply_us, 1) == 0);

    /* CRC failure in CONNECTED must NOT shift anchor to noise timestamp */
    uint64_t expected_min = ll.anchor_min_us;
    uint64_t expected_sync = ll.sync_us;
    assert(fun_ble_ll_window_next(&ll, expected_min, &win) == 0);
    uint64_t shifted = win.open_us;
    assert(shifted != expected_min);
    assert(fun_ble_ll_receive(&ll, aa, win.channel, shifted, shifted + fun_ble_ll_airtime_us(2),
                              empty, 2, 0) == FUN_RADIO_CRC);
    assert(ll.sync_us == expected_sync);
    assert(ll.anchor_min_us == expected_min + (uint64_t)ll.parameters.interval * 1250u);

    /* 2. WinOffset validated against NEW interval per BT Core Spec Vol 6 Part B 2.4.2.1 / 5.1.1 */
    uint8_t upd[12] = {0};
    upd[0] = 0; /* LL_CONNECTION_UPDATE_IND */
    upd[1] = 2; /* WinSize */
    fun_radio_put16(upd + 2, 15); /* > new_interval (10), even though <= old_interval (20) */
    fun_radio_put16(upd + 4, 10);
    fun_radio_put16(upd + 6, 0);
    fun_radio_put16(upd + 8, 100);
    fun_radio_put16(upd + 10, (uint16_t)(ll.event + 6));
    uint8_t qbefore = ll.queue_count;
    assert(fun_ble_ll_control(&ll, upd, 12) == FUN_RADIO_INVALID);
    assert(ll.queue_count == qbefore); /* must NOT enqueue LL_UNKNOWN_RSP */

    fun_radio_put16(upd + 2, 25); /* <= new_interval (30), even though > old_interval (20) */
    fun_radio_put16(upd + 4, 30);
    assert(fun_ble_ll_control(&ll, upd, 12) == 0);
    assert(ll.have_update == 1);

    /* Update instant must NOT reset last_valid_us without RX */
    uint64_t old_last_valid = ll.last_valid_us;
    ll.event = (uint16_t)(ll.update_instant - 1u);
    fun_ble_ll_close_event(&ll);
    assert(ll.last_valid_us == old_last_valid);

    /* Malformed mandatory opcodes 1 and 2 must NOT enqueue LL_UNKNOWN_RSP */
    qbefore = ll.queue_count;
    uint8_t bad_map[2] = {1, 0};
    uint8_t bad_term[2] = {2, 0};
    assert(fun_ble_ll_control(&ll, bad_map, 2) == FUN_RADIO_INVALID);
    assert(fun_ble_ll_control(&ll, bad_term, 2) == FUN_RADIO_INVALID);
    assert(ll.queue_count == qbefore);

    /* Control PDUs rejected in TERMINATING */
    ll.state = FUN_BLE_LL_TERMINATING;
    uint8_t ver[6] = {0x0c, 0, 0, 0, 0, 0};
    assert(fun_ble_ll_control(&ll, ver, 6) == FUN_BLE_LL_STATE);

    /* 2b. Local fun_ble_ll_terminate() must transmit LL_TERMINATE_IND, retransmit on NACK, and disconnect on ACK */
    fun_ble_ll ll_t;
    assert(fun_ble_ll_init(&ll_t, own, 1, 50, 0x1234) == 0);
    assert(fun_ble_ll_advertise(&ll_t, (const uint8_t *)"\x02\x01\x06", 3, NULL, 0, 100000u, 0) == 0);
    advlen = fun_ble_ll_adv_prepare(&ll_t, 0, 0, adv, sizeof(adv), &job);
    assert(advlen > 0 && fun_ble_ll_tx_complete(&ll_t, &job, 0, 1) == 0);
    build_connect_ind(ind, 0xc5, peer, own, aa, 20, 2, 2, 100);
    ind_end = ll_t.adv_end_us + 150u + fun_ble_ll_airtime_us(36);
    assert(fun_ble_ll_adv_receive(&ll_t, ind, 36, job.channel, ll_t.adv_end_us + 150u,
                                  ind_end, 1, adv, sizeof(adv), &job) == 0);
    assert(fun_ble_ll_window_next(&ll_t, ll_t.anchor_min_us, &win) == 0);
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, win.open_us + 50,
                              win.open_us + 50 + fun_ble_ll_airtime_us(2), empty, 2, 1) == 0);
    assert(ll_t.state == FUN_BLE_LL_CONNECTED);
    txlen = fun_ble_ll_tx_prepare(&ll_t, ll_t.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen > 0 && fun_ble_ll_tx_complete(&ll_t, &job, ll_t.reply_us, 1) == 0);

    assert(fun_ble_ll_terminate(&ll_t, 0x13u) == 0);
    assert(ll_t.state == FUN_BLE_LL_TERMINATING);
    /* First peer packet does not ACK the previous empty PDU -> retransmit empty PDU (MD=1 keeps event open) */
    assert(fun_ble_ll_window_next(&ll_t, ll_t.anchor_min_us, &win) == 0);
    uint64_t t_rx = (win.open_us + win.last_start_us) / 2u;
    uint8_t peer_nack[2] = {0x09, 0x00}; /* NESN=0 (does not ack tx_sn=0) */
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, t_rx, t_rx + fun_ble_ll_airtime_us(2),
                              peer_nack, 2, 1) == 0);
    assert(ll_t.reply_pending == 1);
    txlen = fun_ble_ll_tx_prepare(&ll_t, ll_t.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen == 2 && (out_pdu[0] & 3u) == 1u && (out_pdu[0] & 0x10u)); /* MD=1 */
    assert(fun_ble_ll_tx_complete(&ll_t, &job, ll_t.reply_us, 1) == 0);
    /* Peer ACKs previous empty PDU inside same event -> dequeues and transmits LL_TERMINATE_IND */
    assert(fun_ble_ll_window_next(&ll_t, ll_t.next_rx_us, &win) == 0);
    t_rx = (win.open_us + win.last_start_us) / 2u;
    uint8_t peer_ack_prev[2] = {(uint8_t)(0x09u | (((ll_t.tx_sn ^ 1u) & 1u) << 2)), 0x00};
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, t_rx, t_rx + fun_ble_ll_airtime_us(2),
                              peer_ack_prev, 2, 1) == 0);
    assert(ll_t.reply_pending == 1);
    txlen = fun_ble_ll_tx_prepare(&ll_t, ll_t.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen == 4 && (out_pdu[0] & 3u) == 3u && out_pdu[1] == 2u && out_pdu[2] == 2u && out_pdu[3] == 0x13u);
    assert(fun_ble_ll_tx_complete(&ll_t, &job, ll_t.reply_us, 1) == 0);
    /* Peer NACKs LL_TERMINATE_IND -> must retransmit in next event */
    assert(fun_ble_ll_window_next(&ll_t, ll_t.anchor_min_us, &win) == 0);
    t_rx = (win.open_us + win.last_start_us) / 2u;
    peer_nack[0] = (uint8_t)(0x01u | ((ll_t.tx_sn & 1u) << 2)); /* NESN == tx_sn */
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, t_rx, t_rx + fun_ble_ll_airtime_us(2),
                              peer_nack, 2, 1) == 0);
    assert(ll_t.state == FUN_BLE_LL_TERMINATING && ll_t.reply_pending == 1);
    txlen = fun_ble_ll_tx_prepare(&ll_t, ll_t.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen == 4 && out_pdu[2] == 2u && out_pdu[3] == 0x13u);
    assert(fun_ble_ll_tx_complete(&ll_t, &job, ll_t.reply_us, 1) == 0);
    /* Peer ACKs LL_TERMINATE_IND -> disconnects cleanly */
    assert(fun_ble_ll_window_next(&ll_t, ll_t.anchor_min_us, &win) == 0);
    t_rx = (win.open_us + win.last_start_us) / 2u;
    uint8_t peer_ack[2] = {(uint8_t)(0x01u | (((ll_t.tx_sn ^ 1u) & 1u) << 2)), 0x00};
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, t_rx, t_rx + fun_ble_ll_airtime_us(2),
                              peer_ack, 2, 1) == 0);
    assert(ll_t.state == FUN_BLE_LL_IDLE && ll_t.close_reason == 0x13u);

    /* 2c. Remote LL_TERMINATE_IND ACK retry after TX deadline miss */
    assert(fun_ble_ll_init(&ll_t, own, 1, 50, 0x1234) == 0);
    assert(fun_ble_ll_advertise(&ll_t, (const uint8_t *)"\x02\x01\x06", 3, NULL, 0, 100000u, 0) == 0);
    advlen = fun_ble_ll_adv_prepare(&ll_t, 0, 0, adv, sizeof(adv), &job);
    assert(advlen > 0 && fun_ble_ll_tx_complete(&ll_t, &job, 0, 1) == 0);
    ind_end = ll_t.adv_end_us + 150u + fun_ble_ll_airtime_us(36);
    assert(fun_ble_ll_adv_receive(&ll_t, ind, 36, job.channel, ll_t.adv_end_us + 150u,
                                  ind_end, 1, adv, sizeof(adv), &job) == 0);
    assert(fun_ble_ll_window_next(&ll_t, ll_t.anchor_min_us, &win) == 0);
    uint8_t peer_term[4] = {0x03, 0x02, 0x02, 0x16};
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, win.open_us + 50,
                              win.open_us + 50 + fun_ble_ll_airtime_us(4), peer_term, 4, 1) == 0);
    assert(ll_t.state == FUN_BLE_LL_TERMINATING && ll_t.remote_terminate == 1);
    txlen = fun_ble_ll_tx_prepare(&ll_t, ll_t.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen == 2);
    assert(fun_ble_ll_tx_complete(&ll_t, &job, ll_t.reply_us, 0) == FUN_BLE_LL_DEADLINE);
    assert(ll_t.state == FUN_BLE_LL_TERMINATING);
    assert(fun_ble_ll_window_next(&ll_t, ll_t.anchor_min_us, &win) == 0);
    assert(fun_ble_ll_receive(&ll_t, aa, win.channel, win.open_us + 50,
                              win.open_us + 50 + fun_ble_ll_airtime_us(4), peer_term, 4, 1) == 0);
    assert(ll_t.reply_pending == 1);
    txlen = fun_ble_ll_tx_prepare(&ll_t, ll_t.reply_us, out_pdu, sizeof(out_pdu), &job);
    assert(txlen == 2);
    assert(fun_ble_ll_tx_complete(&ll_t, &job, ll_t.reply_us, 1) == 0);
    assert(ll_t.state == FUN_BLE_LL_IDLE && ll_t.close_reason == 0x16u);

    /* 3. ATT 0x06 response format has no length byte at out[1] (check both services);
     *    contrast with 2-match Read By Group Type (0x10) which carries length at out[1]. */
    fun_ble_att_server att;
    fun_ble_att_init(&att);
    uint8_t att_req[9] = {0x06, 0x01, 0x00, 0x09, 0x00, 0x00, 0x28, 0x00, 0x18};
    uint8_t att_out[FUN_BLE_ATT_MTU];
    int att_len = fun_ble_att_process(&att, att_req, sizeof(att_req), att_out, sizeof(att_out));
    assert(att_len == 5);
    assert(att_out[0] == 0x07 && att_out[1] == 1 && att_out[2] == 0 && att_out[3] == 5 && att_out[4] == 0);
    uint8_t att_req2[9] = {0x06, 0x01, 0x00, 0x09, 0x00, 0x00, 0x28, 0x01, 0x18};
    att_len = fun_ble_att_process(&att, att_req2, sizeof(att_req2), att_out, sizeof(att_out));
    assert(att_len == 5);
    assert(att_out[0] == 0x07 && att_out[1] == 6 && att_out[2] == 0 && att_out[3] == 6 && att_out[4] == 0);
    uint8_t grp_req[7] = {0x10, 0x01, 0x00, 0x09, 0x00, 0x00, 0x28};
    att_len = fun_ble_att_process(&att, grp_req, sizeof(grp_req), att_out, sizeof(att_out));
    assert(att_len == 14 && att_out[0] == 0x11 && att_out[1] == 6);
    assert(att_out[2] == 1 && att_out[4] == 5 && att_out[6] == 0x00 && att_out[7] == 0x18);
    assert(att_out[8] == 6 && att_out[10] == 6 && att_out[12] == 0x01 && att_out[13] == 0x18);

    /* 4. D4 EM bounds and NULL checks */
    uint8_t big[40] = {0};
    memset(fake_d4_em, 0x5a, sizeof(fake_d4_em));
    assert(fun_ble_d4_adv_prepare(big, 32, big, 0, 7) < 0);
    assert(fun_ble_d4_adv_prepare(big, 0, big, 32, 7) < 0);
    assert(fun_ble_d4_adv_prepare(NULL, 5, big, 0, 7) < 0);
    assert(fun_ble_d4_adv_prepare(big, 0, NULL, 5, 7) < 0);
    assert(fun_ble_d4_adv_prepare(NULL, 0, NULL, 0, 7) == 0);
    assert(fun_ble_d4_adv_prepare(big, 31, big, 31, 7) == 0);

    /* 5. D4 connect_parse accepts both RxAdd=0 and RxAdd=1 */
    fun_ble_ll_parameters dp;
    build_connect_ind(ind, 0x05, peer, own, aa, 20, 0, 2, 100);
    assert(fun_ble_d4_connect_parse(ind, 36, own, &dp) == 0);
    build_connect_ind(ind, 0x45, peer, own, aa, 20, 0, 2, 100);
    assert(fun_ble_d4_connect_parse(ind, 36, own, &dp) == 0);
    build_connect_ind(ind, 0x85, peer, own, aa, 20, 0, 2, 100);
    assert(fun_ble_d4_connect_parse(ind, 36, own, &dp) == 0);
    build_connect_ind(ind, 0x15, peer, own, aa, 20, 0, 2, 100);
    assert(fun_ble_d4_connect_parse(ind, 36, own, &dp) < 0);

    /* D4 RX window widening clamped to 16-bit */
    fun_ble_d4_connection d4c;
    uint16_t cs[45];
    fun_ble_d4_time t0 = {10, 0};
    dp.interval = 3200; dp.timeout = 3200; dp.sca = 0;
    assert(fun_ble_d4_connection_start_ex(&d4c, &dp, t0, own, 0, cs) == 0);
    d4c.misses = 6;
    d4c.synced = 0;
    d4c.p.window_size = 40; /* force wide > 0xffffu to exercise 16-bit clamp */
    assert(fun_ble_d4_connection_complete(&d4c, 0, t0) == 0);
    assert(d4c.width == 0xffffu);
    dp.window_size = 2;

    /* 6. C3 EM ceiling rejects >= 0x3fce0000 */
    uint32_t encoded = 0;
    assert(fun_ble_c3_em_encode(0, 0x3fce0000u, &encoded) < 0);
    assert(fun_ble_c3_em_encode(0, 0x3fcdfef0u, &encoded) < 0);
    assert(fun_ble_c3_em_encode(0, 0x3fcdfc00u, &encoded) == 0);
    fun_ble_c3_core c3core = {0};
    fun_ble_c3_em c3em = {0};
    assert(fun_ble_c3_em_map(&c3core, &c3em, 0x3fce0000u) < 0);
    assert(fun_ble_c3_em_map(&c3core, &c3em, 0x3fcdd000u) == 0);

    /* 7. C3 RX window widening clamped to 14-bit (0x3fff) */
    fun_ble_c3_peripheral c3p;
    fun_ble_c3_clock ck0 = {10, 0};
    assert(fun_ble_c3_peripheral_start(&c3p, &c3em, &dp, ck0, own, 1, FUN_BLE_C3_RX) == 0);
    c3p.anchor = (fun_ble_c3_clock){100000, 0}; /* huge elapsed time */
    assert(fun_ble_c3_peripheral_complete(&c3p, &c3em, 0) == FUN_BLE_C3_PERIPHERAL_RUN);
    assert(c3p.half == 0x3fffu);
}

static void test_espnow_eviction(void) {
    const uint8_t local[6] = {0x02, 0x01, 0x02, 0x03, 0x04, 0x05};
    const uint8_t src[6] = {0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0x01};
    fun_espnow_peer peers[2];
    fun_espnow_tx_slot tx[2];
    fun_espnow_rx_packet rx[8];
    fun_espnow_replay replay[4];
    fun_espnow_config cfg = {
        .local_address = local, .channel = 6, .require_registered_rx = 0,
        .initial_sequence = 0, .duplicate_window_us = 1000000u,
        .peers = peers, .peer_capacity = 2,
        .tx = tx, .tx_capacity = 2,
        .rx = rx, .rx_capacity = 8,
        .replay = replay, .replay_capacity = 4,
    };
    fun_espnow ctx;
    assert(fun_espnow_init(&ctx, &cfg) == 0);

    /* Flood replay cache with 4 spoofed distinct (seq, rand) frames */
    uint8_t frame[300];
    fun_espnow_rx_packet pkt;
    for (unsigned i = 0; i < 4; ++i) {
        int flen = fun_espnow_v1_build(frame, sizeof(frame), local, src, i, 1000u + i,
                                       (const uint8_t *)"x", 1);
        assert(flen > 0);
        assert(fun_espnow_receive(&ctx, frame, (size_t)flen, 6, 1, 1000u + i) == 0);
        assert(fun_espnow_receive_pop(&ctx, &pkt) == 0);
    }
    /* Legitimate frame must evict oldest entry instead of returning CAPACITY */
    int flen = fun_espnow_v1_build(frame, sizeof(frame), local, src, 99, 9999u,
                                   (const uint8_t *)"ok", 2);
    assert(flen > 0);
    assert(fun_espnow_receive(&ctx, frame, (size_t)flen, 6, 1, 2000u) == 0);
    /* Immediate duplicate of legitimate frame must still be rejected */
    assert(fun_espnow_receive(&ctx, frame, (size_t)flen, 6, 1, 2001u) == FUN_ESPNOW_DUPLICATE);
    assert(fun_espnow_receive_pop(&ctx, &pkt) == 0);
    assert(pkt.bytes == 2 && memcmp(pkt.payload, "ok", 2) == 0);
}

static unsigned build_arp_frame(uint8_t *out, uint16_t op, const uint8_t dst_mac[6],
                                const uint8_t src_mac[6], uint32_t src_ip,
                                const uint8_t tgt_mac[6], uint32_t tgt_ip) {
    fun_ipv4_ethernet(out, dst_mac, src_mac, 0x0806);
    fun_ipv4_put16(out + 14, 1); fun_ipv4_put16(out + 16, 0x0800);
    out[18] = 6; out[19] = 4; fun_ipv4_put16(out + 20, op);
    memcpy(out + 22, src_mac, 6); fun_ipv4_put32(out + 28, src_ip);
    memcpy(out + 32, tgt_mac, 6); fun_ipv4_put32(out + 38, tgt_ip);
    memset(out + 42, 0, 18);
    return 60;
}

static unsigned build_udp_frame(uint8_t *out, const uint8_t dst_mac[6], const uint8_t src_mac[6],
                                uint32_t src_ip, uint32_t dst_ip,
                                uint16_t sport, uint16_t dport,
                                const uint8_t *payload, unsigned plen) {
    fun_ipv4_ethernet(out, dst_mac, src_mac, 0x0800);
    uint8_t *ip = out + 14;
    ip[0] = 0x45; ip[1] = 0;
    fun_ipv4_put16(ip + 2, (uint16_t)(28 + plen));
    fun_ipv4_put16(ip + 4, 1); fun_ipv4_put16(ip + 6, 0x4000);
    ip[8] = 64; ip[9] = 17; fun_ipv4_put16(ip + 10, 0);
    fun_ipv4_put32(ip + 12, src_ip); fun_ipv4_put32(ip + 16, dst_ip);
    fun_ipv4_put16(ip + 10, fun_ipv4_checksum(ip, 20));
    uint8_t *udp = ip + 20;
    fun_ipv4_put16(udp, sport); fun_ipv4_put16(udp + 2, dport);
    fun_ipv4_put16(udp + 4, (uint16_t)(8 + plen)); fun_ipv4_put16(udp + 6, 0);
    memcpy(udp + 8, payload, plen);
    uint16_t sum = fun_ipv4_udp_checksum(src_ip, dst_ip, udp, 8 + plen);
    fun_ipv4_put16(udp + 6, sum ? sum : 65535u);
    return 42 + plen;
}

static unsigned build_tcp_frame(uint8_t *out, const uint8_t dst_mac[6], const uint8_t src_mac[6],
                                uint32_t src_ip, uint32_t dst_ip,
                                uint16_t sport, uint16_t dport,
                                uint32_t seq, uint32_t ack, uint8_t flags, uint16_t window,
                                const uint8_t *payload, unsigned plen) {
    fun_ipv4_ethernet(out, dst_mac, src_mac, 0x0800);
    uint8_t *ip = out + 14;
    ip[0] = 0x45; ip[1] = 0;
    fun_ipv4_put16(ip + 2, (uint16_t)(40 + plen));
    fun_ipv4_put16(ip + 4, 2); fun_ipv4_put16(ip + 6, 0x4000);
    ip[8] = 64; ip[9] = 6; fun_ipv4_put16(ip + 10, 0);
    fun_ipv4_put32(ip + 12, src_ip); fun_ipv4_put32(ip + 16, dst_ip);
    fun_ipv4_put16(ip + 10, fun_ipv4_checksum(ip, 20));
    uint8_t *tcp = ip + 20;
    memset(tcp, 0, 20);
    fun_ipv4_put16(tcp, sport); fun_ipv4_put16(tcp + 2, dport);
    fun_ipv4_put32(tcp + 4, seq); fun_ipv4_put32(tcp + 8, ack);
    tcp[12] = 0x50; tcp[13] = flags;
    fun_ipv4_put16(tcp + 14, window);
    if (plen) memcpy(tcp + 20, payload, plen);
    fun_ipv4_put16(tcp + 16, fun_tcp_checksum(src_ip, dst_ip, tcp, 20 + plen));
    return 54 + plen;
}

static void test_ipv4_dhcp_dns(void) {
    const uint8_t local_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    const uint8_t gw_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0xfe};
    const uint8_t evil_mac[6] = {0x02, 0xde, 0xad, 0xbe, 0xef, 0x01};
    const uint32_t own_ip = 0xc0a80102u, mask = 0xffffff00u, gw_ip = 0xc0a80101u;
    const uint32_t dns_ip = 0x08080808u;

    fun_ipv4_neighbor neighbors[2];
    fun_ipv4_tx_frame tx[4];
    fun_ipv4_udp_packet rx[4];
    uint16_t ports[4];
    fun_ipv4_config cfg = {
        .local_mac = local_mac, .address = own_ip, .netmask = mask, .gateway = gw_ip,
        .arp_lifetime_us = 60000000u, .arp_retry_us = 1000000u,
        .allow_udp_zero_checksum = 0,
        .neighbors = neighbors, .neighbor_capacity = 2,
        .tx = tx, .tx_capacity = 4, .rx = rx, .rx_capacity = 4,
        .ports = ports, .port_capacity = 4,
    };
    fun_ipv4 ip;
    assert(fun_ipv4_init(&ip, &cfg) == 0);

    /* Resolve gateway legitimately */
    uint8_t resolved[6];
    assert(fun_ipv4_route(&ip, dns_ip, 1000, 5000000, resolved) == FUN_IPV4_ARP_PENDING);
    fun_ipv4_tx_view view;
    assert(fun_ipv4_tx_acquire(&ip, 1000, &view) == 0);
    assert(fun_ipv4_tx_release(&ip) == 0);
    uint8_t arp[60];
    unsigned alen = build_arp_frame(arp, 2, local_mac, gw_mac, gw_ip, local_mac, own_ip);
    assert(fun_ipv4_receive(&ip, arp, alen, 1, 2000) == 0);
    assert(fun_ipv4_route(&ip, dns_ip, 2001, 5000000, resolved) == 0);
    assert(memcmp(resolved, gw_mac, 6) == 0);

    /* Unsolicited ARP reply MUST NOT overwrite ARP_RESOLVED gateway */
    alen = build_arp_frame(arp, 2, local_mac, evil_mac, gw_ip, local_mac, own_ip);
    assert(fun_ipv4_receive(&ip, arp, alen, 1, 3000) == 0);
    assert(fun_ipv4_route(&ip, dns_ip, 3001, 5000000, resolved) == 0);
    assert(memcmp(resolved, gw_mac, 6) == 0);

    /* Spoofed ARP request flood evicts non-gateway neighbor, preserves gateway */
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t attacker[6] = {0x02, 0x00, 0x00, 0x00, 0x10, (uint8_t)(i + 1)};
        alen = build_arp_frame(arp, 1, local_mac, attacker, 0xc0a80110u + i, local_mac, own_ip);
        assert(fun_ipv4_receive(&ip, arp, alen, 1, 4000 + i) == 0);
        if (fun_ipv4_tx_acquire(&ip, 4000 + i, &view) == 0) assert(fun_ipv4_tx_release(&ip) == 0);
    }
    assert(fun_ipv4_route(&ip, dns_ip, 5000, 9000000, resolved) == 0);
    assert(memcmp(resolved, gw_mac, 6) == 0);

    /* Broadcast DNS reply MUST be rejected */
    fun_dns dns = {0};
    assert(fun_dns_start(&dns, &ip, "example.com", dns_ip, 40000, 0x4242, 6000, 10000000) == 0);
    uint8_t resp[64] = {0};
    fun_ipv4_put16(resp, 0x4242);
    fun_ipv4_put16(resp + 2, 0x8180);
    fun_ipv4_put16(resp + 4, 1);
    fun_ipv4_put16(resp + 6, 1);
    const char *q = "\x07" "example\x03" "com\x00";
    memcpy(resp + 12, q, 13);
    fun_ipv4_put16(resp + 25, 1); fun_ipv4_put16(resp + 27, 1);
    fun_ipv4_put16(resp + 29, 0xc00cu); /* pointer to name */
    fun_ipv4_put16(resp + 31, 1); fun_ipv4_put16(resp + 33, 1);
    fun_ipv4_put32(resp + 35, 60); fun_ipv4_put16(resp + 39, 4);
    fun_ipv4_put32(resp + 41, 0x01020304u);

    fun_ipv4_udp_packet dpkt = {0};
    dpkt.source = dns_ip; dpkt.destination = UINT32_MAX;
    dpkt.source_port = 53; dpkt.destination_port = 40000;
    dpkt.bytes = 45; dpkt.checksum_verified = 1;
    memcpy(dpkt.payload, resp, 45);
    assert(fun_dns_receive(&dns, &dpkt, 7000) == FUN_IPV4_FILTERED);
    assert(dns.state == FUN_DNS_WAIT);

    dpkt.destination = own_ip;
    assert(fun_dns_receive(&dns, &dpkt, 7001) == 0);
    assert(dns.state == FUN_DNS_DONE && dns.address == 0x01020304u);
    fun_dns_stop(&dns);

    /* DHCPNAK from wrong server in REBINDING must be rejected; xid non-sequential */
    uint8_t udp_buf[400];
    assert(fun_ipv4_dhcp_start(&ip, 0x12345678u, 10000, 60000000u) == 0);
    fun_ipv4_configure(&ip, own_ip, mask, gw_ip);
    ip.dhcp.state = FUN_IPV4_DHCP_REBINDING;
    ip.dhcp.server = 0xc0a80101u;
    ip.dhcp.xid = 0x12345678u;
    ip.dhcp.deadline_us = 60000000u;
    uint8_t nak[260] = {0};
    nak[0] = 2; nak[1] = 1; nak[2] = 6;
    fun_ipv4_put32(nak + 4, 0x12345678u);
    memcpy(nak + 28, local_mac, 6);
    fun_ipv4_put32(nak + 236, 0x63825363u);
    nak[240] = 53; nak[241] = 1; nak[242] = 6; /* DHCPNAK */
    nak[243] = 54; nak[244] = 4; fun_ipv4_put32(nak + 245, 0xc0a80199u); /* rogue server */
    nak[249] = 255;
    unsigned ulen = build_udp_frame(udp_buf, local_mac, evil_mac, 0xc0a80199u, own_ip, 67, 68, nak, 250);
    assert(fun_ipv4_receive(&ip, udp_buf, ulen, 1, 20000) == FUN_IPV4_FILTERED);
    assert(ip.dhcp.state == FUN_IPV4_DHCP_REBINDING);

    /* Real server NAK triggers non-sequential XID */
    fun_ipv4_put32(nak + 245, 0xc0a80101u);
    ulen = build_udp_frame(udp_buf, local_mac, gw_mac, 0xc0a80101u, own_ip, 67, 68, nak, 250);
    assert(fun_ipv4_receive(&ip, udp_buf, ulen, 1, 21000) == 0);
    assert(ip.dhcp.state == FUN_IPV4_DHCP_SELECTING);
    assert(ip.dhcp.xid != 0x12345678u && ip.dhcp.xid != 0x12345679u);

    /* Evicting an active ARP_WAITING slot must resolve the NEW target IP */
    fun_ipv4_neighbor ev_neighbors[1];
    fun_ipv4_tx_frame ev_tx[2];
    fun_ipv4_config ev_cfg = {
        .local_mac = local_mac, .address = own_ip, .netmask = mask, .gateway = 0,
        .arp_lifetime_us = 60000000u, .arp_retry_us = 1000000u,
        .neighbors = ev_neighbors, .neighbor_capacity = 1,
        .tx = ev_tx, .tx_capacity = 2, .rx = NULL, .rx_capacity = 0,
        .ports = NULL, .port_capacity = 0,
    };
    fun_ipv4 ev_ip;
    assert(fun_ipv4_init(&ev_ip, &ev_cfg) == 0);
    assert(fun_ipv4_route(&ev_ip, 0xc0a80110u, 1000, 10000000u, resolved) == FUN_IPV4_ARP_PENDING);
    assert(fun_ipv4_tx_acquire(&ev_ip, 1000, &view) == 0);
    assert(fun_ipv4_be32(view.frame + 38) == 0xc0a80110u);
    assert(fun_ipv4_tx_release(&ev_ip) == 0);
    assert(fun_ipv4_route(&ev_ip, 0xc0a80120u, 2000, 12000000u, resolved) == FUN_IPV4_ARP_PENDING);
    assert(ev_neighbors[0].address == 0xc0a80120u);
    assert(ev_neighbors[0].attempts == 1u);
    assert(ev_neighbors[0].expires_us == 12000000u);
    assert(fun_ipv4_tx_acquire(&ev_ip, 2000, &view) == 0);
    assert(fun_ipv4_be32(view.frame + 38) == 0xc0a80120u);
    assert(fun_ipv4_tx_release(&ev_ip) == 0);

    /* fun_ipv4_dhcp_seed() entropy must survive fun_ipv4_dhcp_start() */
    fun_ipv4 ip_a, ip_b;
    fun_ipv4_neighbor na[1], nb[1];
    fun_ipv4_tx_frame txa[1], txb[1];
    fun_ipv4_config ca = {
        .local_mac = local_mac, .arp_lifetime_us = 60000000u, .arp_retry_us = 1000000u,
        .neighbors = na, .neighbor_capacity = 1, .tx = txa, .tx_capacity = 1,
    };
    fun_ipv4_config cb = ca;
    cb.neighbors = nb; cb.tx = txb;
    assert(fun_ipv4_init(&ip_a, &ca) == 0 && fun_ipv4_init(&ip_b, &cb) == 0);
    fun_ipv4_dhcp_seed(&ip_a, 0x11223344u);
    fun_ipv4_dhcp_seed(&ip_b, 0x55667788u);
    assert(fun_ipv4_dhcp_start(&ip_a, 0x12345678u, 1000, 60000000u) == 0);
    assert(fun_ipv4_dhcp_start(&ip_b, 0x12345678u, 1000, 60000000u) == 0);
    assert(ip_a.dhcp.random_state != ip_b.dhcp.random_state);
}

static void test_tcp(void) {
    const uint8_t local_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    const uint8_t peer_mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};
    const uint32_t own_ip = 0xc0a80102u, peer_ip = 0xc0a80103u;
    fun_ipv4_neighbor neighbors[2];
    fun_ipv4_tx_frame tx[4];
    fun_ipv4_udp_packet rx[2];
    uint16_t ports[2];
    fun_ipv4_config ipcfg = {
        .local_mac = local_mac, .address = own_ip, .netmask = 0xffffff00u, .gateway = 0,
        .arp_lifetime_us = 60000000u, .arp_retry_us = 1000000u,
        .neighbors = neighbors, .neighbor_capacity = 2,
        .tx = tx, .tx_capacity = 4, .rx = rx, .rx_capacity = 2,
        .ports = ports, .port_capacity = 2,
    };
    fun_ipv4 ip;
    assert(fun_ipv4_init(&ip, &ipcfg) == 0);
    neighbors[0].address = peer_ip; neighbors[0].state = FUN_IPV4_ARP_RESOLVED;
    memcpy(neighbors[0].mac, peer_mac, 6); neighbors[0].expires_us = UINT64_MAX;

    uint8_t tcp_tx[256], tcp_rx[256];
    fun_tcp_config tcfg = { .ip = &ip, .tx = tcp_tx, .rx = tcp_rx,
                            .tx_capacity = 256, .rx_capacity = 256, .max_attempts = 3 };
    fun_tcp tcp;
    assert(fun_tcp_init(&tcp, &tcfg) == 0);
    assert(fun_tcp_connect(&tcp, peer_ip, 40000, 80, 1000, 1000, 300000000u) == 0);
    assert(fun_tcp_poll(&tcp, 1000) == 0);
    fun_ipv4_tx_view v;
    assert(fun_ipv4_tx_acquire(&ip, 1000, &v) == 0 && fun_ipv4_tx_release(&ip) == 0);

    uint8_t pkt[256];
    unsigned len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                                   5000, 1001, FUN_TCP_SYN | FUN_TCP_ACK, 1000, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 2000) == 0);
    assert(tcp.state == FUN_TCP_ESTABLISHED);

    /* 1. ACK arriving between fun_tcp_write() and fun_tcp_poll() must be rejected */
    const uint8_t msg[10] = {'0','1','2','3','4','5','6','7','8','9'};
    assert(fun_tcp_write(&tcp, msg, 10, 3000) == 10);
    assert(tcp.sent == 0 && tcp.attempts == 0);
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5001, 1005, FUN_TCP_ACK, 500, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 3500) == FUN_RADIO_INVALID);
    assert(tcp.snd_una == 1001u && tcp.tx_bytes == 10u && tcp.outstanding == 1u && tcp.peer_window == 1000u);
    /* Duplicate ACK (ack == snd_una) carrying window update is still accepted */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5001, 1001, FUN_TCP_ACK, 900, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 3600) == 0);
    assert(tcp.peer_window == 900u);

    /* Emit segment, retransmit to max_attempts, then test partial ACK + Karn's algorithm */
    assert(fun_tcp_poll(&tcp, 3700) == 0);
    assert(tcp.sent == 1 && tcp.attempts == 1 && tcp.rtt_ambiguous == 0);
    assert(fun_ipv4_tx_acquire(&ip, 3700, &v) == 0 && fun_ipv4_tx_release(&ip) == 0);
    uint64_t saved_srtt = tcp.srtt_us, saved_rttvar = tcp.rttvar_us;
    uint64_t saved_first_sent = tcp.first_sent_us;
    assert(fun_tcp_poll(&tcp, 2000000u) == 0); /* retransmit #1 */
    assert(tcp.sent == 1 && tcp.attempts == 2 && tcp.rtt_ambiguous == 1);
    assert(fun_ipv4_tx_acquire(&ip, 2000000u, &v) == 0 && fun_ipv4_tx_release(&ip) == 0);
    assert(fun_tcp_poll(&tcp, 5000000u) == 0); /* retransmit #2 == max_attempts */
    assert(tcp.sent == 1 && tcp.attempts == 3 && tcp.rtt_ambiguous == 1);
    assert(fun_ipv4_tx_acquire(&ip, 5000000u, &v) == 0 && fun_ipv4_tx_release(&ip) == 0);

    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5001, 1005, FUN_TCP_ACK, 1000, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 5001000u) == 0);
    assert(tcp.attempts == 0 && tcp.sent == 1 && tcp.rtt_ambiguous == 1);
    assert(tcp.rto_us == 1000000u);
    assert(fun_tcp_poll(&tcp, 7000000u) == 0);
    assert(tcp.state == FUN_TCP_ESTABLISHED && tcp.sent == 1 && tcp.attempts == 1);
    assert(tcp.rtt_ambiguous == 1 && tcp.first_sent_us == saved_first_sent);
    assert(fun_ipv4_tx_acquire(&ip, 7000000u, &v) == 0 && fun_ipv4_tx_release(&ip) == 0);

    /* Consecutive partial ACKs before next poll work cleanly and do NOT update RTT */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5001, 1008, FUN_TCP_ACK, 1000, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 7001000u) == 0);
    assert(tcp.snd_una == 1008u && tcp.tx_bytes == 3u && tcp.rtt_ambiguous == 1);
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5001, 1011, FUN_TCP_ACK, 1000, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 7002000u) == 0);
    assert(tcp.outstanding == 0 && tcp.sent == 0 && tcp.rtt_ambiguous == 0);
    assert(tcp.srtt_us == saved_srtt && tcp.rttvar_us == saved_rttvar);

    /* 2. Overlapping retransmit (seq < rcv_nxt) is trimmed and ACKed */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5001, 1011, FUN_TCP_ACK, 1000, (const uint8_t *)"ABCDE", 5);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 7003000u) == 0);
    assert(tcp.rcv_nxt == 5006u);
    /* Retransmit starting 2 bytes earlier with 3 new bytes "FGH" */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5004, 1011, FUN_TCP_ACK, 1000, (const uint8_t *)"DEFGH", 5);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 7004000u) == 0);
    assert(tcp.rcv_nxt == 5009u && tcp.ack_pending == 1);
    uint8_t readbuf[16];
    int rlen = fun_tcp_read(&tcp, readbuf, sizeof(readbuf));
    assert(rlen == 8 && memcmp(readbuf, "ABCDEFGH", 8) == 0);

    /* 3. fun_tcp_close clears persist_requested and stops persist probes */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5009, 1011, FUN_TCP_ACK, 0, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 7005000u) == 0);
    assert(fun_tcp_write(&tcp, (const uint8_t *)"x", 1, 7006000u) == FUN_IPV4_BUSY);
    assert(tcp.persist_requested == 1);
    assert(fun_tcp_close(&tcp, 7007000u) == 0);
    assert(tcp.state == FUN_TCP_FIN_WAIT1 && tcp.persist_requested == 0);
    assert(fun_tcp_poll(&tcp, 7007000u) == 0);
    assert(fun_ipv4_tx_acquire(&ip, 7007000u, &v) == 0 && fun_ipv4_tx_release(&ip) == 0);
    /* ACK FIN -> FIN_WAIT2, advance past persist_us; NO persist probe may emit */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5009, 1012, FUN_TCP_ACK, 0, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 7008000u) == 0);
    assert(tcp.state == FUN_TCP_FIN_WAIT2);
    tcp.ack_pending = 0;
    assert(fun_tcp_poll(&tcp, 10000000u) == 0);
    assert(fun_ipv4_tx_acquire(&ip, 10000000u, &v) == FUN_IPV4_EMPTY);

    /* 4. RST ignored in TIME_WAIT */
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5009, 1012, FUN_TCP_FIN | FUN_TCP_ACK, 0, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 10001000u) == 0);
    assert(tcp.state == FUN_TCP_TIME_WAIT);
    len = build_tcp_frame(pkt, local_mac, peer_mac, peer_ip, own_ip, 80, 40000,
                          5010, 1012, FUN_TCP_RST, 0, NULL, 0);
    assert(fun_tcp_receive(&tcp, pkt, len, 1, 10002000u) == 0);
    assert(tcp.state == FUN_TCP_TIME_WAIT);
}

int main(void) {
    test_wpa2_security();
    test_ble();
    test_espnow_eviction();
    test_ipv4_dhcp_dns();
    test_tcp();
    puts("ALL_RADIO_PROTOCOL_TESTS_PASSED");
    return 0;
}
'''


class RadioProtocolTests(unittest.TestCase):
    def test_host_protocol_suite(self):
        compiler = os.environ.get('CC') or shutil.which('gcc')
        if not compiler:
            self.skipTest('host gcc required')
        with tempfile.TemporaryDirectory() as folder:
            src = Path(folder) / 'radio_tests.c'
            exe = Path(folder) / ('radio_tests.exe' if os.name == 'nt' else 'radio_tests')
            src.write_text(C_TEST_SOURCE, encoding='utf-8', newline='\n')
            compile_cmd = [
                compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-I', str(ROOT / 'esp32fun'), str(src), '-o', str(exe),
            ]
            result = subprocess.run(compile_cmd, capture_output=True, text=True)
            if result.returncode != 0:
                self.fail(f'compile failed:\n{result.stdout}\n{result.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            if run.returncode != 0:
                self.fail(f'test executable failed ({run.returncode}):\n{run.stdout}\n{run.stderr}')
            self.assertIn('ALL_RADIO_PROTOCOL_TESTS_PASSED', run.stdout)


if __name__ == '__main__':
    unittest.main()

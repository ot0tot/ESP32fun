# Radio libraries

For raw IQ capture or waveform playback, see the [experimental SDR drivers](sdr.md).

Include one hardware driver from [esp32fun/radio](../esp32fun/radio/).
Use the portable headers directly if you already have a packet source.
The drivers use memory-mapped registers and caller-owned storage. They build
without ESP-IDF, a vendor radio archive or an operating system.

| Target | Wi-Fi station and ESP-NOW | BLE peripheral | Receive-only frontend | CSI |
|---|---|---|---|---|
| ESP32, tested on PICO-D4 | Duplex MAC | BLE 1M | Yes | Build checked |
| ESP32-C3 | Duplex MAC | BLE 1M | Yes | HT20 captured |
| ESP32-S3 | Duplex MAC | BLE 1M | Yes | Build checked |
| ESP32-C5 | MAC adapter, caller owns PHY startup | No backend | Yes | HT20 captured |
| ESP32-C6 | Receive only | No backend | Yes | Legacy training field |

These are chip interfaces. The packet and connection tests used separate
applications. The table distinguishes those earlier board checks from the
build checks on these headers. The C5 table covers 2.4 GHz. The D4 and C5
have shown lower receive margins with some peers. Account for packet loss,
timeouts and link recovery in the application.

## Tune the receiver

Use this as `main.c` in a project. It tunes the frontend to channel 6 for
100 ms and then releases it. It sends no packets.

```c
#include "radio/receive.h"

static fun_rf_rx receiver;
static fun_rf_rx_hw_ctx hardware;

int main(void)
{
    int result = fun_rf_rx_hw_init(&receiver, &hardware);
    if (result) return result;
    result = fun_rf_rx_set_freq_khz(&receiver, 2437000u);
    if (!result) Delay_Us(100000);
    fun_rf_rx_deinit(&receiver);
    return result;
}
```

Build with `python tools/esp32fun.py build --chip esp32c3 --project PATH`.
Keep the hardware context in internal SRAM. Give one owner exclusive access
to the radio and its clocks. Stop the current owner before switching modes.
Use `fun_rf_rx_set_manual_gain` or `fun_rf_rx_set_agc` for gain control.
Retuning alone produces neither packets nor continuous raw IQ. Receiving
frames also requires MAC filters, a descriptor ring and buffer management.

## Wi-Fi and ESP-NOW

`radio/wifi.h` selects the chip's duplex driver and includes the portable
protocols. The C3, S3, classic ESP32 and C5 prefixes are `fun_c3_radio_`,
`fun_s3_radio_`, `fun_d4_radio_` and `fun_c5_radio_`. Keep hardware ownership
in a single translation unit. Use a zero-initialized radio object. On C5,
first configure the PHY clocks, synthesizer and gain, then supply the MAC
arena, delay function, current channel and optional tuning callback specified
in [c5_radio.h](../esp32fun/radio/modern/c5_radio.h).

1. Call the chip's `init` with a channel and a unique unicast MAC address.
   Poll `receive` and call `release` once for each borrowed packet. Copy any
   data you need to keep before releasing the buffer.
2. Use [fun_wifi_discovery.h](../esp32fun/radio/fun_wifi_discovery.h) for
   passive discovery. Choose the SSID, BSSID, channel and security policy.
   For WPA2-PSK/CCMP, provide a PMK and a cryptographic random source.
3. Call `fun_wifi_station_init`, then `fun_wifi_station_join`. Drive
   `fun_wifi_station_poll` with a monotonic clock. Feed validated MPDUs without
   FCS to the receive path. Preserve the token from `fun_wifi_station_tx`
   until the MAC completes the send. Return the outcome with
   `fun_wifi_station_tx_done`. The application schedules retries and retunes.
4. Once the controlled port opens, use the station data helpers to exchange
   Ethernet frames with `fun_ipv4.h`. It handles ARP, DHCP, ICMP and UDP.
   `fun_dns.h` supplies an A-record client and `fun_tcp.h` a bounded TCP client.
   On disconnect clear the IP state with `fun_ipv4_link_reset`.
5. Stop the MAC and release the PHY when finished. On C5 these are separate
   operations. Check the reported fault before reusing DMA buffers.

For ESP-NOW v1, supply peer and queue storage to `fun_espnow_init`. Add a
peer, queue up to 250 bytes with `fun_espnow_send`, take a frame with
`fun_espnow_tx_next` and return its token to `fun_espnow_tx_complete`.
Use `FUN_ESPNOW_MAC_SENT` when ACK status is unavailable. Broadcast has
no receiver ACK. For delivery guarantees, include an application sequence
number and require a reply from the recipient.

These libraries omit encrypted ESP-NOW, WPA3, SoftAP and TLS. Network
credentials, peer addresses, packet scheduling and reconnect policy belong
to the application.

## BLE

`radio/ble.h` exposes the BLE 1M peripheral building blocks. The C3 and
S3 share the `ble_c3` event engine. Classic ESP32 uses `ble_d4`. Provide
the RF setup, exchange memory and timed event loop. Use `fun_ble_packet.h`
for advertising PDUs and `fun_ble_ll.h` for link control. The ATT server
in `fun_ble_att.h` exposes a readable and writable 32-bit characteristic
with MTU 23. The link is unencrypted. There is no central role, pairing or
bond storage.

## Channel state information

`radio/csi.h` supplies register configuration, native record parsing and
the portable CSI queue. Provide register I/O callbacks and backing storage,
then call `fun_wifi_csi_init`, `fun_wifi_csi_configure` and
`fun_wifi_csi_start`. The MAC receive path must submit matching metadata
and native bytes with `fun_wifi_csi_submit` before it recycles the descriptor.
Drain with `fun_wifi_csi_pop`, inspect samples with `fun_wifi_csi_sample`
and call `fun_wifi_csi_stop` before changing radio ownership.
`fun_wifi_csi_wire.h` defines the serialized record format. Motion detection
and host analysis are separate applications.

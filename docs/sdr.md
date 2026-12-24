# SDR capture and playback

These experimental C headers use the [source-only RF frontend](radio.md).
They build without ESP-IDF, an RTOS or a vendor radio archive. No RF
measurement has been made with these new images.

| Target | Receive path | Transmit path |
| --- | --- | --- |
| ESP32 (PICO-D4) | Finite ADC trigger with count check | Oscillator, experimental CPU-paced analog I/Q trim |
| ESP32-C3 | Finite ADC trigger | SRAM DAC, one shot or repeated triggers |
| ESP32-S3 | Bounded snapshot from a running SRAM writer | SRAM DAC, one shot or repeated triggers |
| ESP32-C6 | Bounded snapshot from a running SRAM writer | Oscillator, experimental CPU-paced digital I/Q offsets |
| ESP32-C5 ECO2 | MODEM_DIAG through the GPIO matrix, PARLIO and GDMA | One-shot and cyclic SRAM playback |

All five have a source RF frontend. There is no frontend here for S2, C2,
H2 or P4. The playback paths are independent of the packet MAC drivers.
A successful command checks register behavior. Use an independent receiver
to establish whether the waveform reaches the antenna.

### Memory layout

The build tool selects the SDR layout for both examples. **Pass `--sdr`
(or `SDR=1` with Make) for your own SDR projects.** `--sdr` requires the
`direct` memory profile. Classic ESP32 data and stack move to
0x3ffc0000–0x3ffc5fff to leave 0x3ffe8000–0x3fff7fff free for capture.
S3 code moves to 0x403b0000, which aliases data bank 1 at 0x3fcc0000.
Reserve bank 0 for capture and bank 2 for playback. Never grant S3 bank 3.
Leave trace memory unused. The standard image checker accepts these
relocations only when called with `sdr=True`. Other builds retain their
original linker layout.

## Receive a snapshot

Build [sdr_rx](../examples/sdr_rx/main.c) for the selected chip. For example,

```sh
python tools/esp32fun.py build --chip esp32c3 --project examples/sdr_rx -D FUN_CONSOLE_USB=1
```

Send `r` to the console. Each command initializes the receiver, tunes to
2437 MHz, selects gain index 20, captures one buffer and releases the radio
before printing anything. A successful block starts with `RAW32 1024` or
`IQ4 4096` and ends with `END`. The first format prints one native 32-bit
register word per line in hexadecimal. Preserve those words until the chip's
lane ordering, sign and sample rate have been measured. The C5 prints 16
hex bytes per line with the high nibble from I and the low nibble from Q.

Classic ESP32, C3, S3 and C6 use `radio/sdr/snapshot.h`. Give `fun_sdr_snapshot` an aligned
output array in ordinary SRAM. Its count is in words, from 1 to 8192, subject
to available application RAM. Discard the whole buffer on error. The driver
checks ownership and unwritten markers. It does not prove continuity between
commands or detect every possible wrap during a CPU stall.

### C5 wiring

**Leave GPIO1, 0, 25, 7, 23, 24, 8 and 9 disconnected.** Capture actively
drives these pads and feeds each signal back as an input. On the XIAO C5
these are D0–D5, D8 and D9. GPIO11 and GPIO12 stay free for UART0. The old
diagnostic used GPIO11 and GPIO12 for its last two lanes. This version moves
those lanes to GPIO8 and GPIO9 so a UART adapter cannot drive a sampled pad.

The example leaves pad drive disabled until explicitly enabled at build time.

```sh
python tools/esp32fun.py build --chip esp32c5 --project examples/sdr_rx -D FUN_SDR_C5_PADS_FREE=1
```

Reserve PARLIO RX, DMA channel 0, the eight pads and the radio for the
whole call. Allocate a static `fun_sdr_c5_ring`. The driver requests PLL240
divided by six and uses eight 1024-byte cyclic descriptors. The requested
40 MS/s is a clock setting. After the requested number of turns the driver
stops DMA and exposes four blocks in chronological order through
`fun_sdr_c5_block`. Read them before the next capture. No live ring pointer
is exported by that accessor. A descriptor skip, timeout, DMA error or
unchanged block invalidates the result. Polling cannot exclude missed
whole revolutions. This is a bounded capture, with no claim of continuous
lossless export.

## Play a waveform

The [transmit example](../examples/sdr_tx/main.c) builds with RF output
disabled. In that build the console commands generate the buffer and print
its first word. Enable RF on an appropriate test fixture with

```sh
python tools/esp32fun.py build --chip esp32c5 --project examples/sdr_tx -D FUN_SDR_TX_ENABLE=1
```

Change `--chip` to select another board. The example waits for a character
before tuning to 2437 MHz. It deinitializes the frontend after each burst.

| Character | C3, S3 and C5 | Classic ESP32 and C6 |
| --- | --- | --- |
| `c` | Constant I, zero Q | Oscillator step zero |
| `t` | Eight cycles in 1024 words, nominal +625 kHz | Oscillator step field 8, level field 64 |
| `b` | Same samples as `t` with a phase reversal halfway through | One 64-word buffer with eight cycles and a phase reversal |
| `i`, `q` | Step one axis from +100 to −100, hold the other at zero | Same step at 1000 samples/s |
| `+`, `-` | Positive or negative eight-cycle I/Q tone | Positive or negative eight-cycle tone at 1000 samples/s |

For arbitrary samples, include `radio/sdr/tx.h`. With an initialized and
tuned `fun_rf_rx`, transmit one buffer as follows.

```c
uint32_t words[64];
int rc = fun_sdr_tone(words, 64, -4, 100);
if (!rc) rc = fun_sdr_transmit(&radio, words, 64, FUN_SDR_TX_RATE, 0);
```

Use `fun_sdr_pack(i, q, &words[n])` to supply your own signed samples, and
`fun_sdr_unpack(word, &i, &q)` or `fun_sdr_unpack_iq4(byte, &i4, &q4)` from
`radio/sdr/iq.h` to decode packed 10-bit words or C5 4-bit capture bytes.
The fourth argument is the requested rate in complex samples per second.
The last argument is zero for one pass, or a replay interval in microseconds
up to 500000. Use aligned internal RAM for the input, outside the modem
banks. Keep exclusive ownership of the frontend and clocks. Do not run RX,
packet radio or another radio task concurrently. Always deinitialize the
frontend. On `FUN_SDR_RESTORE`, power down before further tests.

### C3 and S3 SRAM playback

The driver checks the entire buffer before keying, grants the modem the
bank at 0x3fcb0000 (C3) or 0x3fcd0000 (S3), then polls DONE for each pass.
The count is 1–16384. Request 40000000 or 80000000 samples/s. The example
requests 5 ms at the higher rate. Repeated triggers have gaps and finish
the last pass before stopping. A CPU stall can extend the burst.

### Classic ESP32 and C6 software playback

The RF test references do not establish high-rate SRAM playback on either
chip. These experiments change DC correction values while TX is keyed.
C6 updates both ten-bit fields in one write to 0x600a0444. Classic ESP32
converts each sample to offset binary, drops the low bit and writes the
two analog trim pairs sequentially. Expect skew between I and Q on ESP32.
The analog transfer function, settling time and usable modulation depth
remain unknown.

Request 1000–10000 samples/s on classic ESP32 or 1000–100000 on C6.
These are **software limits**, not measured throughput. Rates must give
whole microseconds per sample. Use 1–16384 samples, at most 500 ms for
one pass, and a whole number of sample periods for timed replay. A missed
deadline returns `FUN_SDR_TIMEOUT`. The example's `b` command schedules
6.4 ms on ESP32 or 640 µs on C6. Start at a lower rate if deadlines slip.

The `c` and `t` commands use `fun_sdr_oscillator` for 5 ms independently of
the software sample clock. The ten-bit step and eight-bit nonzero level
are raw fields. Measure frequency and power on each board.

### C5 SRAM playback

The common API uses the existing filter setting. The example requests
5 ms at 80 MS/s with hardware cyclic replay.

Use `radio/sdr/c5_tx.h` for other waveforms. The caller owns the frontend,
DAC, PBUS and dedicated 64 KiB SRAM bank at 0x40830000. Never run a packet
driver, capture, second radio task or interrupt that touches them concurrently.
Use the default C5 memory profile and keep the stack below 0x40820000.

1. Initialize with `fun_rf_rx_hw_init` and call `fun_rf_rx_set_freq_khz`.
   Check both return values. The frontend accepts 2400000–2484000 kHz.
2. Pack I and Q in the range −512 to 511 with `fun_sdr_pack`. Alternatively,
   use `fun_sdr_tone` with a signed number of cycles and peak amplitude.
   The nominal baseband offset is cycles × sample rate / word count.
3. Pass a `fun_sdr_playback` configuration and array to `fun_sdr_c5_play`.
   For long buffers, `fun_sdr_c5_play_from` calls a generator once per word
   before keying TX. Its callback must leave the radio alone. The bank holds
   1–16384 packed words. All words are checked and read back before playback.
4. Set `rate_msps` to 40 or 80. Set `repeat_us` to zero for one shot or
   1–500000 for timed cyclic replay. One shot polls DONE for up to 2000
   delay iterations. Cyclic mode checks RUN and HOLD instead. The delay is
   software timed. A CPU stall can extend it. There is no hardware cutoff.
5. Call `fun_rf_rx_deinit` after the operation. Zero means the driver observed
   the expected control handshakes. On `FUN_SDR_RESTORE`, stop testing and
   power down the board. The driver could not confirm cleanup.

The initial TX path uses a fixed low-band PBUS gain recipe and neutral DC
trim. It omits the vendor detector and per-device transmitter calibration.
Digital amplitude is a sample code. Output power, carrier leakage, sideband
orientation, occupied bandwidth and image rejection require measurement.

## Bandwidth and gain

Use the radio frontend for frequency, manual receive gain and AGC. Its
current hardware bandwidth setting is 20 MHz. A 40 or 80 MS/s sample clock
does not establish RF bandwidth. The C5 transmit filter accepts
`FUN_SDR_FILTER_KEEP`, `FUN_SDR_FILTER_DEFAULT` or `FUN_SDR_FILTER_CUSTOM`
with a raw 0–255 coefficient. Several codes select the same register value.
The hardware mapping has no calibrated conversion to hertz.

For narrower digital bandwidth, `radio/sdr/iq.h` includes a two-stage CIC
low-pass filter. Initialize `fun_sdr_filter` with `fun_sdr_filter_init` and
a power-of-two ratio R from 1 to 128. Feed signed I and Q pairs into
`fun_sdr_filter_push`. It returns 1 for an output pair, 0 while accumulating
and −1 for invalid inputs. The output rate is the input rate divided by R.
Reset the filter across capture gaps. Budget for passband droop and aliasing
before using it for narrowband demodulation.

## Bench qualification

- Start with RF disabled. Confirm a cold start, idle console and clean
  shutdown. Repeat malformed input, stuck status and interrupted setup
  checks on the host with `python -m unittest discover -s tests -p test_sdr.py`.
- For each receiver, compare a terminated or quiet baseline with a known
  offset tone. Measure sign, lane order, sample rate and gain response.
  Check for stale banks, missing samples, overruns and failed second runs.
- For every TX backend use an independent receiver and an appropriate attenuated test
  path. Check off-state leakage before and after CW, both signs of a tone,
  the phase reversal and an independently generated IQ buffer. Measure the
  burst duration and off-state after a cold boot. On C3/S3 measure the
  gap between triggers at each rate. On C5 verify cyclic shutdown.
- On classic ESP32 and C6 test the oscillator first. Then send separate
  I-only and Q-only steps at 1000 samples/s. Measure settling and phase
  before trying a rotating vector. Reject a result that shows only a
  carrier or an unchanged leakage tone. Increase the rate only after
  checking timing and modulation on the external receiver.
- Earlier vendor-assisted measurements are reference data. The host filter
  test checks an ordered digest of all 258 archived C5 filter readbacks.
  That check covers register programming, not RF performance.

## Sources

[Source notices](../THIRD_PARTY_NOTICES.md) and the
[manifest](upstream-files.json) track the capture adaptations separately
from the transmitter. The C5 PBUS, DAC and filter logic uses register facts
from the [pinned C5 PHY reference](radio-sources.json). The RX-only adapters
carry GPL-3.0-only notices. They are excluded from the transmit example and
from the packet radio headers.

The other TX paths use the RF test, PHY and ROM register references pinned
in the manifest. The [S3 playback measurements](https://github.com/jochenhammes/esp32-sdr-trx/blob/6de35a5138c8f6d7bf6af2b6c8dd0c99342e72f0/docs/research/IQ-TX-PHASE-A.md)
describe the bank grant and clearing the tone override after keying.
Those results belong to that implementation.

# Third-party attribution

Copied and adapted files retain their original copyright and license headers.
Pinned paths, revisions, source hashes and required notices are recorded in
[the provenance manifest](docs/upstream-files.json). Full Apache-2.0 terms
are in [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt); MIT terms are
carried in the source headers and [LICENSE](LICENSE).

## SDR

The optional receive headers in `esp32fun/radio/sdr/` retain their original
notices. `snapshot.h` adapts [ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr)
through the classic ESP32, C3, S3 and C6 capture experiments. `c5_dma.h` adapts the
[Twotoz/C5VRX](https://github.com/Twotoz/C5VRX) diagnostic routing and retains
Espressif's Apache-2.0 divider notice. The receive adaptations and example
carry [GPL-3.0-only](licenses/GPL-3.0-only.txt). The transmit example includes
neither receiver adaptation. The TX control headers retain the Espressif
Apache-2.0 notice. See the SDR section of [the manifest](docs/upstream-files.json)
for source revisions and hashes of the intermediate ESP32fun files and RF references.

## Radio

The [radio headers](esp32fun/radio/) include Espressif adaptations under
Apache-2.0. The individual copyright and license headers are retained.
The [source inventory](docs/upstream-files.json) identifies the files and
input hashes. [Radio references](docs/radio-sources.json) record the source
revisions and library hashes used for register and packet formats.
No Espressif radio archive is distributed or linked.

The [open-MAC project](https://github.com/esp32-open-mac/esp32-open-mac/tree/20ce43d595be914b4d3f553b28352bc07e003fa1)
(MIT, copyright 2023 The esp32-open-mac project) served as a reference.

## Drivers and examples

| File | Source | License |
|---|---|---|
| `examples/breathe/main.c` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/breathe/breathe.c) | MIT |
| `examples/random_numbers/main.c` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/random_numbers/random_numbers.c) | MIT |
| `examples/i2c_oled/main.c` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/i2c_oled/i2c_oled.c) | MIT |
| `examples/i2c_oled/ssd1306.h` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/extralibs/ssd1306.h) | MIT |
| `examples/i2c_oled/font_8x8.h` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/extralibs/font_8x8.h) | MIT |
| `examples/i2c_oled/bomb.h` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/i2c_oled/bomb.h) | MIT |
| `examples/spi_max7219/main.c` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/spi_max7219/spi_max7219.c) | MIT |
| `examples/spi_max7219/max7219_spi_driver.h` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/spi_max7219/max7219_spi_driver.h) | MIT |
| `examples/spi_max7219/max7219_spi_driver_extended.h` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/spi_max7219/max7219_spi_driver_extended.h) | MIT |
| `examples/dma_spi/main.c` | [cnlohr/ch32fun](https://github.com/cnlohr/ch32fun/blob/6b247c7c10f1a96c1f0117edc47a695e9b0ab538/examples/dma_spi/dma_spi.c) | MIT |
| `esp32fun/fun_adc_dma.h` | [espressif/esp-idf](https://github.com/espressif/esp-idf/blob/c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74/components/hal/esp32c3/include/hal/adc_ll.h) | Apache-2.0 |
| `esp32fun/fun_usb_console.h` | [espressif/esp-idf](https://github.com/espressif/esp-idf/blob/c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74/components/esp_rom/patches/esp_rom_sys.c) | Apache-2.0 |
| `esp32fun/fun_i2c_hw.h` | [espressif/esp-idf](https://github.com/espressif/esp-idf/blob/c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74/components/hal/esp32/include/hal/i2c_ll.h) | Apache-2.0 |

The runtime uses Espressif register and ROM-address facts without linking
ESP-IDF libraries. The ADC, hardware-I2C and native USB-console adaptations retain their
individual Espressif Apache-2.0 notices. That license covers those adaptations;
it does not replace the root MIT license for original ESP32fun code. Other example adaptations retain
their individual upstream notices, including the ADBeta LFSR license.

## LittleFS

The optional filesystem includes unchanged LittleFS v2.11.3 sources at
`6cb4e86540eca0d9ba62500a298385c9d863c8be`, copyright 2022 The littlefs authors
and 2017 Arm Limited. It uses BSD-3-Clause. Original source headers and the full
[license](esp32fun/third_party/littlefs/LICENSE.md) are retained. File hashes and
the upstream revision are recorded in
[littlefs-upstream.json](docs/runtime/littlefs-upstream.json).
The ESP32fun adapter and static-buffer configuration are separate files.

## FatFs

The optional FAT support (`esp32fun/fun_fat.h`) compiles unchanged FatFs R0.15
sources (`ff.c`, `ff.h`, `diskio.h`), copyright 2022 ChaN, taken from
`components/fatfs/src` of ESP-IDF v5.3.1 at
`c8fc5f643b7a7b0d3b182d3df610844e3dc9bd74`. FatFs uses a one-clause BSD-style
license; the original headers and the [license text](esp32fun/third_party/fatfs/LICENSE.txt)
are retained, and file hashes are recorded in `docs/upstream-files.json`. The
`ffconf.h` configuration and the block-device glue are ESP32fun files.

## FreeRTOS kernel

The optional `freertos` feature compiles unchanged FreeRTOS kernel V11.1.0
sources at `dbf70559b27d39c1fdb68dfb9a32140b6a6777a0`, copyright Amazon.com,
Inc. or its affiliates. The kernel uses the MIT license; the original headers
and the full [license](esp32fun/third_party/freertos/LICENSE.md) are retained,
and file hashes are recorded in
[freertos-upstream.json](docs/runtime/freertos-upstream.json). The
configuration, port layer and ESP32fun glue are separate files.

## Monocypher

Signed boot and update verification compile unchanged Monocypher 4.0.3 sources
(`monocypher.c`, `monocypher.h` and the optional Ed25519 files), copyright
2017-2023 Loup Vaillant, Michael Savage and Fabio Scotoni. Monocypher is dual-licensed BSD-2-Clause or
CC0-1.0; ESP32fun distributes it under BSD-2-Clause. The original headers and
the full [licence](esp32fun/third_party/monocypher/LICENCE.md) are retained,
and file hashes are recorded in
[monocypher-upstream.json](docs/runtime/monocypher-upstream.json).

/* SPDX-License-Identifier: MIT
 * Shared setup for the SD examples: software SPI on the board's SPI pins and
 * a 64-bit microsecond clock from the cycle counter (call sd_clock() at least
 * once per counter wrap; every SD wait does). */
#ifndef FUN_SD_BOARD_H
#define FUN_SD_BOARD_H
#include "esp32fun.h"
#include "fun_board.h"
#include "fun_bus.h"
#include "fun_sd_spi.h"

#ifndef SD_FAST_HALF_US
#define SD_FAST_HALF_US 1  /* about 250-400 kHz bit-banged, CPU dependent */
#endif
#ifndef SD_START_DELAY_MS
#define SD_START_DELAY_MS 0u /* optional host-console attachment delay */
#endif

static uint32_t sd_last_cycle;
static uint64_t sd_total_cycles;
static unsigned sd_mhz;
static uint64_t sd_clock(void *unused)
{
    (void)unused; uint32_t current = fun_cycle_count();
    sd_total_cycles += (uint32_t)(current - sd_last_cycle); sd_last_cycle = current;
    return sd_total_cycles / sd_mhz;
}

/* Transport: software SPI by default; -DSD_TRANSPORT_GPSPI=1 uses the GPSPI2
 * hardware SPI master (fun_sd_gpspi.h) on the same pins, identification at
 * 400 kHz and transfers at SD_GPSPI_FAST_HZ. */
#if defined(SD_HOST_SDMMC) && SD_HOST_SDMMC
/* Native SD mode on the SDMMC host (fun_sdmmc.h, ESP32-P4 slot 0): bus width
 * SD_SDMMC_WIDTH (1 or 4), transfer clock SD_SDMMC_HZ (<= 20 MHz). */
#include "fun_sdmmc.h"
#ifndef SD_SDMMC_WIDTH
#define SD_SDMMC_WIDTH 4
#endif
#ifndef SD_SDMMC_HZ
#define SD_SDMMC_HZ 20000000u
#endif
#if SD_SDMMC_WIDTH == 4
#define SD_TRANSPORT_NAME "sdmmc-4bit"
#else
#define SD_TRANSPORT_NAME "sdmmc-1bit"
#endif
#define fun_sd_init fun_sdmmc_init
#elif defined(SD_TRANSPORT_GPSPI) && SD_TRANSPORT_GPSPI
#include "fun_sd_gpspi.h"
#ifndef SD_GPSPI_FAST_HZ
#define SD_GPSPI_FAST_HZ 20000000u
#endif
#define SD_TRANSPORT_NAME "gpspi2"
static fun_sd_gpspi sd_hw = { { 0, 0, 0, 0, 0, 0 }, 0, 400000u, SD_GPSPI_FAST_HZ };
#else
#define SD_TRANSPORT_NAME "software-spi"
static fun_sd_soft sd_soft = { { SPI_CLOCK, SPI_MOSI, SPI_MISO, SPI_SELECT, 2, 0 }, 2, SD_FAST_HALF_US };
#endif
#if defined(SD_HOST_SDMMC) && SD_HOST_SDMMC
static fun_sdmmc sd_card = { .want_width = SD_SDMMC_WIDTH, .fast_hz = SD_SDMMC_HZ };
#else
static fun_sd sd_card;
#endif
static fun_block_device sd_device;

/* Board power for the card slot (optional):
 *  SD_POWER_PIN / SD_POWER_ON_LEVEL: a GPIO-switched card VDD, held on before
 *    identification. Waveshare ESP32-P4-NANO: GPIO45 drives the AO3401 P-FET,
 *    low = on (docs.waveshare.com/ESP32-P4-NANO-WIFI6-DB, GPIO table).
 *  SD_P4_IO_LDO4: ESP32-P4 only. Turns on internal LDO channel 4 (VO4) as a
 *    3.3 V rail bypass, which can supply the GPIO39-44 SD pad domain
 *    (IDF v5.5.6 hal/esp32p4/include/hal/ldo_ll.h: unit 3 -> PMU.ext_ldo[4];
 *    register/hw_ver3/soc/pmu_reg.h: PMU_EXT_LDO_P1_0P2A_REG = PMU + 0x1d8,
 *    FORCE_TIEH_SEL bit 7, XPD bit 8, TIEH_SEL bits 9-11, TIEH bit 14;
 *    _ANA_REG + 0x1dc EN_VDET bit 26; DR_REG_PMU_BASE 0x50115000). Same
 *    offsets in hw_ver1 and hw_ver3. */
#ifndef SD_POWER_ON_LEVEL
#define SD_POWER_ON_LEVEL 0
#endif
static void sd_board_power(void)
{
#if defined(SD_HOST_SDMMC) && SD_HOST_SDMMC && defined(SD_POWER_PIN)
    fun_pin_mode(SD_POWER_PIN, FUN_OUTPUT);
    fun_digital_write(SD_POWER_PIN, !SD_POWER_ON_LEVEL);  /* card off: leaves SPI mode */
    Delay_Us(200000);
#endif
#if defined(SD_P4_IO_LDO4) && SD_P4_IO_LDO4
#ifndef ESP32FUN_ESP32P4
#error "SD_P4_IO_LDO4 is an ESP32-P4 setting"
#endif
    volatile uint32_t *ldo = (volatile uint32_t *)0x501151d8u, *ana = (volatile uint32_t *)0x501151dcu;
    *ldo = (*ldo & ~(7u << 9)) | (1u << 7) | (1u << 14); /* software owner, tieh_sel 0, 3.3 V rail */
    *ana |= 1u << 26;                                        /* ripple suppression, as IDF enables */
    *ldo |= 1u << 8;                                         /* xpd: on */
#endif
#ifdef SD_POWER_PIN
    fun_pin_mode(SD_POWER_PIN, FUN_OUTPUT);
    fun_digital_write(SD_POWER_PIN, SD_POWER_ON_LEVEL);
#endif
#if (defined(SD_P4_IO_LDO4) && SD_P4_IO_LDO4) || defined(SD_POWER_PIN)
    Delay_Us(20000); /* rail and card power-up ramp before the first clocks */
#endif
}

static int sd_setup(void)
{
    sd_board_power();
    Delay_Ms(SD_START_DELAY_MS);
    sd_mhz = fun_cpu_mhz();
    if (!sd_mhz) return -1;
    sd_last_cycle = fun_cycle_count();
#if defined(SD_HOST_SDMMC) && SD_HOST_SDMMC
    /* nothing to route: fun_sdmmc_init() sets up the host and pins */
#elif defined(SD_TRANSPORT_GPSPI) && SD_TRANSPORT_GPSPI
    if (fun_sd_gpspi_transport(&sd_card.transport, &sd_hw, SPI_CLOCK, SPI_MOSI, SPI_MISO, SPI_SELECT)) return -1;
#else
    if (fun_sd_soft_transport(&sd_card.transport, &sd_soft)) return -1;
#endif
#if !(defined(SD_HOST_SDMMC) && SD_HOST_SDMMC)
    /* A removed card must read 0xFF: pull MISO up (use 10k externally too). */
    if (fun_pin_mode(SPI_MISO, FUN_INPUT_PULLUP)) return -1;
#endif
    sd_card.now = sd_clock;
    return 0;
}

__attribute__((unused)) static const char *sd_type_name(unsigned type)
{
    return type == FUN_SD_V1_SDSC ? "SDv1-SDSC" : type == FUN_SD_V2_SDSC ? "SDv2-SDSC" :
           type == FUN_SD_V2_SDHC ? "SDHC/SDXC" : "none";
}

__attribute__((unused)) static void sd_print_identity(void)
{
    const uint8_t *c = sd_card.cid;
    fun_printf("SD CARD type=%s blocks=%u mib=%u ocr=%08x mid=%02x oem=%c%c name=%c%c%c%c%c rev=%02x serial=%02x%02x%02x%02x\n",
               sd_type_name(sd_card.type), (unsigned)sd_card.blocks, (unsigned)(sd_card.blocks / 2048u),
               (unsigned)sd_card.ocr, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12]);
}
#endif

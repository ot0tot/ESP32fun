/* SPDX-License-Identifier: MIT
 * ESP32-P4 (silicon v3.x) GPSPI2 facts for fun_gpspi.h. Numeric values from
 * ESP-IDF v5.5.6 (components/soc/esp32p4/register/hw_ver3/soc unless noted);
 * file:line next to each. No IDF header or library is used.
 */
#ifndef FUN_GPSPI_ESP32P4_H
#define FUN_GPSPI_ESP32P4_H
#ifndef ESP32FUN_ESP32P4
#error "gpspi_esp32p4.h is for the ESP32-P4"
#endif
/* reg_base.h:10,97: DR_REG_HPPERIPH1_BASE 0x500C0000 + 0x10000 (also
 * soc/esp32p4/ld/esp32p4.peripherals.ld:52 GPSPI2 = 0x500D0000). */
#define FUN_GPSPI_BASE 0x500d0000u
/* hp_sys_clkrst_reg.h (base 0x500E6000, reg_base.h:120). Bus clocks:
 * SOC_CLK_CTRL1 +0x18 bit 0 GPSPI2_SYS_CLK_EN (:376-383); SOC_CLK_CTRL2
 * +0x1C bit 19 GPSPI2_APB_CLK_EN (:605,740-745). Reset: HP_RST_EN2 +0xC8
 * bit 7 RST_EN_SPI2 (:3552,3602-3608). Functional clock PERI_CLK_CTRL116
 * +0x80 (:2118): CLK_SRC_SEL [2:0] (0 XTAL, 1 RC_FAST, 4 SPLL;
 * hal/esp32p4/include/hal/spi_ll.h:181-200), HS_CLK_EN bit 3, HS_CLK_DIV_NUM
 * [11:4], MST_CLK_DIV_NUM [19:12], MST_CLK_EN bit 20 (:2119-2153). IDF's
 * esp_perip_clk_init switches the GPSPI2 clocks off at power-on
 * (esp_system/port/soc/esp32p4/clk.c:269,341-344), so init turns them on. */
#define FUN_GPSPI_SYS_CLK 0x500e6018u
#define FUN_GPSPI_SYS_CLK_BIT (1u << 0)
#define FUN_GPSPI_APB_CLK 0x500e601cu
#define FUN_GPSPI_APB_CLK_BIT (1u << 19)
#define FUN_GPSPI_RESET 0x500e60c8u
#define FUN_GPSPI_RESET_BIT (1u << 7)
#define FUN_GPSPI_FUNC_CLK 0x500e6080u
#define FUN_GPSPI_FUNC_CLK_MASK 0x001fffffu /* src [2:0], hs_en 3, hs_div [11:4], mst_div [19:12], mst_en 20 */
/* XTAL source, both dividers 1: the module clock is the 40 MHz crystal. IDF
 * itself feeds XTAL/2 with mst_div 2 (esp_driver_spi/src/gpspi/spi_master.c:
 * 159,418-433,702); /1 stays within the 160/80 MHz limits (spi_ll.h:213). */
#define FUN_GPSPI_FUNC_CLK_XTAL ((1u << 3) | (1u << 20))
#define FUN_GPSPI_SOURCE_HZ 40000000u
/* GPIO matrix (soc/esp32p4/include/soc/gpio_sig_map.h:113-131): SPI2 clock
 * out 53, Q (MISO) in 54, D (MOSI) out 55. Input select:
 * GPIO_FUNCm_IN_SEL_CFG = GPIO base 0x500E0000 + 0x158 + 4m, IN_SEL [5:0],
 * SIG_IN_SEL bit 7 (gpio_reg.h:3716-3738). Output select uses the target's
 * FUN_GPIO_OUTPUT_SELECT (0x558 + 4n, OEN_SEL bit 10, gpio_reg.h:9710-9735). */
#define FUN_GPSPI_SIGNAL_CLOCK 53u
#define FUN_GPSPI_SIGNAL_MISO 54u
#define FUN_GPSPI_SIGNAL_MOSI 55u
#define FUN_GPSPI_INPUT_SELECT(signal) FUN_REG(0x500e0158u + 4u * (signal))
#define FUN_GPSPI_INPUT_THROUGH_MATRIX (1u << 7)
/* CLOCK bit 30 clk_edge_sel exists on v3 silicon only, no macro in
 * spi_reg.h (hw_ver3 spi_struct.h:631-638): 1 = standard sampling edge.
 * spi_ll.h:766-767 sets it for CHIP_SUPPORT_MIN_REV >= 300. */
#define FUN_GPSPI_CLOCK_EXTRA (1u << 30)
#endif

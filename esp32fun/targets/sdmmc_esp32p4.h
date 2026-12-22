/* SPDX-License-Identifier: MIT
 * ESP32-P4 (silicon v3.x) SDMMC host facts for fun_sdmmc.h, slot 0.
 * Values from ESP-IDF v5.5.6 (components/soc/esp32p4/register/hw_ver3/soc
 * unless noted; hw_ver1 is identical for these registers); file:line next to
 * each. No IDF header or library is used.
 */
#ifndef FUN_SDMMC_ESP32P4_H
#define FUN_SDMMC_ESP32P4_H
#ifndef ESP32FUN_ESP32P4
#error "sdmmc_esp32p4.h is for the ESP32-P4"
#endif
/* reg_base.h:9,44: HPPERIPH0 0x50000000 + 0x83000 (peripherals.ld:41). */
#define FUN_SDMMC_BASE 0x50083000u
/* Bus clock: HP_SYS_CLKRST_SOC_CLK_CTRL1 0x500E6018 bit 14 reg_sdmmc_sys_clk_en
 * (hp_sys_clkrst_reg.h:376,481; hal sdmmc_ll.h:110-113). */
#define FUN_SDMMC_SYS_CLK 0x500e6018u
#define FUN_SDMMC_SYS_CLK_BIT (1u << 14)
/* Reset: LP_CLKRST_HP_SDMMC_EMAC_RST_CTRL 0x5011104C bit 28 rst_en_sdmmc
 * (lp_clkrst_reg.h:992,999; pulsed 1 then 0, sdmmc_ll.h:124-128). */
#define FUN_SDMMC_RESET 0x5011104cu
#define FUN_SDMMC_RESET_BIT (1u << 28)
/* PLL_F160M gate: HP_SYS_CLKRST_REF_CLK_CTRL2 0x500E602C bit 0 reg_ref_160m_clk_en,
 * default 1 (hp_sys_clkrst_reg.h:989-996); divider REF_CLK_CTRL0 0x500E6024
 * [31:24] default 2 = SPLL 480 MHz / 3 (:874,896-902; clk_tree_defs.h:155,158).
 * SPLL gate LP_CLKRST_HP_CLK_CTRL 0x50111040 bit 27, default 1 (lp_clkrst_reg.h:662,831). */
#define FUN_SDMMC_REF160_GATE 0x500e602cu
#define FUN_SDMMC_REF160_DIV 0x500e6024u
#define FUN_SDMMC_SPLL_GATE 0x50111040u
#define FUN_SDMMC_SOURCE_HZ 160000000u
/* PERI_CLK_CTRL01 0x500E6034: sdio_hs_mode b22, sdio_ls_clk_src_sel b23
 * (0 = PLL_F160M), sdio_ls_clk_en b24 (hp_sys_clkrst_reg.h:1160-1237;
 * sdmmc_ll.h:171-190). */
#define FUN_SDMMC_CLK_CTRL01 0x500e6034u
#define FUN_SDMMC_HS_MODE (1u << 22)
#define FUN_SDMMC_SRC_SEL (1u << 23)
#define FUN_SDMMC_LS_CLK_EN (1u << 24)
/* PERI_CLK_CTRL02 0x500E6038 (:1242-1319): cfg_update b8 (write trigger),
 * edge_l [12:9], edge_h [16:13], edge_n [20:17] (4 bits each, divider <= 16),
 * slf_edge_sel [22:21], drv_edge_sel [24:23], sam_edge_sel [26:25],
 * slf/drv/sam clk_en b27/b28/b29. Divider: h = div/2-1, n = l = div-1
 * (sdmmc_ll.h:200-217); phase drv = 1, sam = slf = 0 (sdmmc_ll.h:256-271). */
#define FUN_SDMMC_CLK_CTRL02 0x500e6038u
#define FUN_SDMMC_CFG_UPDATE (1u << 8)
#define FUN_SDMMC_EDGE_MASK (0xfffu << 9)
#define FUN_SDMMC_PHASE_MASK ((3u << 21) | (3u << 23) | (3u << 25) | (7u << 27))
#define FUN_SDMMC_PHASE_DEFAULT ((1u << 23) | (7u << 27))
/* Slot 0 pins, IO_MUX function 0 (soc/esp32p4/include/soc/sdmmc_pins.h:9-19;
 * sdmmc_ll.h:90-92): CLK 43, CMD 44, D0 39, D1 40, D2 41, D3 42. IO_MUX
 * 0x500E1004 + 4n: FUN_PD b7, FUN_PU b8, FUN_IE b9, FUN_DRV [11:10],
 * MCU_SEL [14:12] (io_mux_reg.h:12-70,202). IDF: pulldown off, IE on,
 * MCU_SEL 0, drive 3, pull-ups on CMD and D0-D3 (sdmmc_host.c:571-583,1254-1270). */
#define FUN_SDMMC_PIN_CLK 43u
#define FUN_SDMMC_PIN_CMD 44u
#define FUN_SDMMC_PIN_D0 39u
#define FUN_SDMMC_PIN_D1 40u
#define FUN_SDMMC_PIN_D2 41u
#define FUN_SDMMC_PIN_D3 42u
#define FUN_SDMMC_IOMUX(pin) FUN_REG(0x500e1004u + 4u * (pin))
#define FUN_SDMMC_IOMUX_PD (1u << 7)
#define FUN_SDMMC_IOMUX_PU (1u << 8)
#define FUN_SDMMC_IOMUX_IE (1u << 9)
#define FUN_SDMMC_IOMUX_DRV_MASK (3u << 10)
#define FUN_SDMMC_IOMUX_SEL_MASK (7u << 12)
/* Card-detect / write-protect / card-interrupt inputs go through the GPIO
 * matrix (sdmmc_periph.c:8-14; gpio_sig_map.h:234-242): signals 126, 130, 128.
 * IN_SEL 0x500E0158 + 4m: in_sel [5:0] (0x3E const 0, 0x3F const 1), inv b6,
 * sig_in_sel b7 (gpio_reg.h:3716; gpio_pins.h:13-14). IDF without CD/WP pins:
 * CD const 0 (present), WP const 1 inverted (not protected), INT const 1
 * (sdmmc_host.c:791-820). */
#define FUN_SDMMC_IN_SEL(signal) FUN_REG(0x500e0158u + 4u * (signal))
#define FUN_SDMMC_SIG_CD 126u
#define FUN_SDMMC_SIG_INT 128u
#define FUN_SDMMC_SIG_WP 130u
#endif

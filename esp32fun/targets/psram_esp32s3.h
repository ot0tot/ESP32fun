/* SPDX-License-Identifier: MIT
 * ESP32-S3 quad (SPI/QPI) PSRAM numeric facts for fun_psram.h.
 * Every value is taken from pinned ESP-IDF v5.3.1 sources; the file and line
 * are given next to each one. No IDF header or library is used.
 * Scope: embedded or external quad PSRAM on SPI0/SPI1 CS1 (e.g. ESP32-S3FH4R2,
 * "Embedded PSRAM 2MB (AP_3v3)"). Octal PSRAM (S3R8/R16V) is not covered.
 */
#ifndef FUN_PSRAM_ESP32S3_H
#define FUN_PSRAM_ESP32S3_H
#ifndef ESP32FUN_ESP32S3
#error "psram_esp32s3.h is for the ESP32-S3"
#endif

/* MSPI controllers. soc/esp32s3/include/soc/reg_base.h:7-8, soc.h:36
 * (REG_SPI_MEM_BASE(i) = DR_REG_SPI0_BASE - i * 0x1000). */
#define FUN_PSRAM_SPI_BASE(i) (0x60003000u - (unsigned)(i) * 0x1000u)
/* soc/esp32s3/include/soc/spi_mem_reg.h register offsets */
#define FUN_PSRAM_CTRL 0x08u           /* SPI_MEM_CTRL_REG, :143 */
#define FUN_PSRAM_CLOCK 0x14u          /* SPI_MEM_CLOCK_REG, :344 (SPI1 user commands) */
#define FUN_PSRAM_USER 0x18u           /* SPI_MEM_USER_REG, :372 */
#define FUN_PSRAM_USER1 0x1cu          /* SPI_MEM_USER1_REG, :468 */
#define FUN_PSRAM_USER2 0x20u          /* SPI_MEM_USER2_REG, :482 */
#define FUN_PSRAM_MISC 0x34u           /* SPI_MEM_MISC_REG, :535 */
#define FUN_PSRAM_CACHE_SCTRL 0x40u    /* SPI_MEM_CACHE_SCTRL_REG, :656 */
#define FUN_PSRAM_SRAM_DRD_CMD 0x48u   /* SPI_MEM_SRAM_DRD_CMD_REG, :827 */
#define FUN_PSRAM_SRAM_DWR_CMD 0x4cu   /* SPI_MEM_SRAM_DWR_CMD_REG, :842 */
#define FUN_PSRAM_SRAM_CLK 0x50u       /* SPI_MEM_SRAM_CLK_REG, :857 */
#define FUN_PSRAM_SMEM_AC 0xdcu        /* SPI_MEM_SPI_SMEM_AC_REG, :1727 */
#define FUN_PSRAM_CORE_CLK_SEL 0xecu   /* SPI_MEM_CORE_CLK_SEL_REG, :2043 */
/* Fields (same file) */
#define FUN_PSRAM_FCMD_QUAD (1u << 8)              /* SPI_MEM_FCMD_QUAD_M */
#define FUN_PSRAM_CS1_DIS (1u << 1)                /* SPI_MEM_CS1_DIS_M */
#define FUN_PSRAM_SCTRL_DIO (1u << 1)              /* SPI_MEM_USR_SRAM_DIO_M */
#define FUN_PSRAM_SCTRL_QIO (1u << 2)              /* SPI_MEM_USR_SRAM_QIO_M */
#define FUN_PSRAM_SCTRL_RD_DUMMY (1u << 4)         /* SPI_MEM_USR_RD_SRAM_DUMMY_M */
#define FUN_PSRAM_SCTRL_RCMD (1u << 5)             /* SPI_MEM_CACHE_SRAM_USR_RCMD_M */
#define FUN_PSRAM_SCTRL_ADDR_BITLEN_S 14u          /* SPI_MEM_SRAM_ADDR_BITLEN_S, _V 0x3f */
#define FUN_PSRAM_SCTRL_RDUMMY_S 6u                /* SPI_MEM_SRAM_RDUMMY_CYCLELEN_S, _V 0x3f */
#define FUN_PSRAM_SCTRL_WCMD (1u << 20)            /* SPI_MEM_CACHE_SRAM_USR_WCMD_M */
#define FUN_PSRAM_CMD_BITLEN_S 28u                 /* SPI_MEM_CACHE_SRAM_USR_{RD,WR}_CMD_BITLEN_S, _V 0xf */
#define FUN_PSRAM_AC_CS_SETUP (1u << 0)            /* SPI_MEM_SPI_SMEM_CS_SETUP_M */
#define FUN_PSRAM_AC_CS_HOLD (1u << 1)             /* SPI_MEM_SPI_SMEM_CS_HOLD_M */
#define FUN_PSRAM_AC_SETUP_TIME_S 2u               /* SPI_MEM_SPI_SMEM_CS_SETUP_TIME_S, _V 0x1f */
#define FUN_PSRAM_AC_HOLD_TIME_S 7u                /* SPI_MEM_SPI_SMEM_CS_HOLD_TIME_S, _V 0x1f */
#define FUN_PSRAM_SCLK_EQU_SYSCLK (1u << 31)       /* SPI_MEM_SCLK_EQU_SYSCLK */
#define FUN_PSRAM_SCLKCNT_N_S 16u                  /* SPI_MEM_SCLKCNT_{N,H,L}_S 16/8/0 */
#define FUN_PSRAM_SCLKCNT_H_S 8u
#define FUN_PSRAM_SCLKCNT_L_S 0u
#define FUN_PSRAM_CORE_CLK_MASK 3u                 /* SPI_MEM_CORE_CLK_SEL_V; 0 = 80 MHz
                                                      (hal/esp32s3/include/hal/mspi_timing_tuning_ll.h:148-165) */

/* PSRAM device commands and timing: esp_psram/esp32s3/esp_psram_impl_quad.c:27-47 */
#define FUN_PSRAM_CMD_FAST_READ_QUAD 0xebu
#define FUN_PSRAM_CMD_QUAD_WRITE 0x38u
#define FUN_PSRAM_CMD_ENTER_QMODE 0x35u
#define FUN_PSRAM_CMD_EXIT_QMODE 0xf5u
#define FUN_PSRAM_CMD_RESET_EN 0x66u
#define FUN_PSRAM_CMD_RESET 0x99u
#define FUN_PSRAM_CMD_READ_ID 0x9fu
#define FUN_PSRAM_FAST_READ_QUAD_DUMMY 6u           /* :40 */
#define FUN_PSRAM_ID_KGD 0x5du                      /* :47, KGD byte = (id >> 8) & 0xff */
/* Density: EID bits 47:45 = (((id >> 16) & 0xff) >> 5) & 7: 0 = 2 MB, 1 = 4 MB,
 * 2 = 8 MB (:51-63, :348-355); 0x26 in bits 47:40 is the 64 Mbit trial part. */

/* Pins. soc/esp32s3/include/soc/spi_pins.h: WP 28 (MSPI defaults);
 * io_mux_reg.h:116,315,317: GPIO26 = SPICS1, IO_MUX reg 0x6000906c, function 0;
 * MCU_SEL at bits 14:12 (io_mux_reg.h:64-65). */
#define FUN_PSRAM_CS1_GPIO 26u
#define FUN_PSRAM_CS1_IOMUX 0x6000906cu
#define FUN_PSRAM_WP_GPIO 28u
#define FUN_PSRAM_IOMUX_MCU_SEL (7u << 12)

/* Cache and MMU. soc/esp32s3/include/soc/reg_base.h:62 (EXTMEM 0x600c4000),
 * soc.h:24 (MMU table 0x600c5000), ext_mem_defs.h:46-50,66,69
 * (invalid BIT14, SPIRAM BIT15, vaddr mask 0x1ffffff, 512 entries, 64 KB pages). */
#define FUN_PSRAM_MMU_TABLE 0x600c5000u
#define FUN_PSRAM_MMU_ENTRIES 512u
#define FUN_PSRAM_MMU_INVALID (1u << 14)
#define FUN_PSRAM_MMU_SPIRAM (1u << 15)
#define FUN_PSRAM_PAGE 0x10000u
#define FUN_PSRAM_DBUS_BASE 0x3c000000u              /* SOC_EXTRAM_DATA_LOW, soc.h:186; ext_mem_defs.h:23 */
#define FUN_PSRAM_DCACHE_CTRL 0x600c4000u            /* EXTMEM_DCACHE_CTRL_REG, extmem_reg.h:23; EXTMEM_DCACHE_ENABLE bit 0, :39 */
#define FUN_PSRAM_DCACHE_CTRL1 0x600c4004u           /* EXTMEM_DCACHE_CTRL1_REG, extmem_reg.h:44 */
#define FUN_PSRAM_DCACHE_SHUT_CORE0 (1u << 0)        /* extmem_reg.h:53 */
#define FUN_PSRAM_DCACHE_SHUT_CORE1 (1u << 1)        /* extmem_reg.h:47 */
/* DCache size/ways/line as IDF's defaults (CONFIG_ESP32S3_DATA_CACHE_32KB,
 * 8 ways, 32 B lines), configured with the same ROM call as
 * esp_system/port/cpu_start.c:505-508. 32 KB of DCache occupies the top of
 * SRAM2, 0x3fcf8000-0x3fd00000 (esp_system/ld/esp32s3/memory.ld.in:18-26). */
#define FUN_PSRAM_DCACHE_BYTES 0x8000u
#define FUN_PSRAM_DCACHE_WAYS 8u
#define FUN_PSRAM_DCACHE_LINE 32u

/* ROM entry points: esp_rom/esp32s3/ld/esp32s3.rom.ld line numbers. */
#define FUN_PSRAM_ROM_SPI_CMD_CONFIG 0x4000087cu      /* :112 esp_rom_spi_cmd_config */
#define FUN_PSRAM_ROM_SPI_CMD_START 0x40000888u       /* :113 esp_rom_spi_cmd_start */
#define FUN_PSRAM_ROM_SPI_SET_OP_MODE 0x400008a0u     /* :115 esp_rom_spi_set_op_mode */
#define FUN_PSRAM_ROM_SELECT_QIO_PINS 0x40000a68u     /* :164 esp_rom_spiflash_select_qio_pins */
#define FUN_PSRAM_ROM_EFUSE_SPICONFIG 0x40001f74u     /* :591 ets_efuse_get_spiconfig */
#define FUN_PSRAM_ROM_EFUSE_WP_PAD 0x40001fa4u        /* :596 ets_efuse_get_wp_pad */
#define FUN_PSRAM_ROM_DCACHE_INVALIDATE_ALL 0x400016e0u /* :363 Cache_Invalidate_DCache_All */
#define FUN_PSRAM_ROM_WRITEBACK_ALL 0x400016f8u       /* :365 Cache_WriteBack_All */
#define FUN_PSRAM_ROM_DCACHE_DISABLE 0x40001884u      /* :398 Cache_Disable_DCache */
#define FUN_PSRAM_ROM_DCACHE_ENABLE 0x40001890u       /* :399 Cache_Enable_DCache */
#define FUN_PSRAM_ROM_DCACHE_SUSPEND 0x400018b4u      /* :402 rom_Cache_Suspend_DCache */
#define FUN_PSRAM_ROM_DCACHE_RESUME 0x400018c0u       /* :403 Cache_Resume_DCache */
#define FUN_PSRAM_ROM_CONFIG_DCACHE_MODE 0x40001a28u  /* :433 rom_config_data_cache_mode */
/* A RAM app gets no ROM cache/MMU init (esp_rom/esp32s3/esp_rom_caps.h:29
 * ESP_ROM_RAM_APP_NEEDS_MMU_INIT); IDF calls ROM_Boot_Cache_Init() from
 * mmu_hal_init() (hal/mmu_hal.c:18-26): DCache reset, MMU owners, MMU init,
 * DCache mode/enable, bus unmask. Then cpu_start.c:517-534 sets the I/D ROM
 * MMU split; for a RAM app irom = 0 and drom = CACHE_DROM_MMU_MAX_END
 * (0x400 bytes = 256 entries, soc/esp32s3/include/soc/ext_mem_defs.h:135). */
#define FUN_PSRAM_ROM_BOOT_CACHE_INIT 0x40001668u     /* :353 ROM_Boot_Cache_Init */
#define FUN_PSRAM_ROM_SET_IDROM_MMU_SIZE 0x40001914u  /* :410 Cache_Set_IDROM_MMU_Size */
#define FUN_PSRAM_DROM_MMU_MAX_END 0x400u
/* esp_rom_spiflash_read_mode_t (esp_rom/include/esp_rom_spiflash.h:20-33):
 * QIO = 0, SLOWRD = 5. ROM CS mask for CS1: ESP_ROM_OPIFLASH_SEL_CS1 = BIT(1)
 * (esp_rom/include/esp32s3/rom/opi_flash.h:66). */
#define FUN_PSRAM_ROM_MODE_QIO 0
#define FUN_PSRAM_ROM_MODE_SLOWRD 5
#define FUN_PSRAM_ROM_SEL_CS1 (1u << 1)
#endif

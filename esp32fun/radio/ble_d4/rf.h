/* SPDX-License-Identifier: MIT */
/* D4 BLE RF bring-up on the D4 Wi-Fi cold source, followed by the BT front-end, baseband and
 * coexistence writes of the native BT init path (now including the BT TX
 * interface word, fun_ble_d4_bt_tx_if):
 * - ROM r_rf_rw_le_init and libbtdm_app btdm_rf_bb_init_phase1 (radio
 *   interface 0x3ff51098..0x3ff510a0, BLE core 0x270/0x274/0x280);
 * The PLL is tuned directly with hardware channel updates left disabled, so
 * only the tuned frequency is usable until the frequency table is built. */
#ifndef FUN_BLE_D4_RF_H
#define FUN_BLE_D4_RF_H
#include "../esp32/start.h"
#include "core.h"
typedef struct { unsigned active,mhz; int result; } fun_ble_d4_rf;
static inline void fun_ble_d4_alias_update(uint32_t alias,uint32_t keep,uint32_t value)
{
    uint32_t a=alias-0x60000000u+0x3ff40000u;
    ESP32_RADIO_WRITE(a,(ESP32_RADIO_READ(a)&keep)|value);
}
/* BT TX interface 0x3ff5103c: bt_bb_init_cmplx calls librtc
 * BT_tx_if_init(290, 1000, 200, 1) (bits 30..21, 20..11 = 1000 - fetx,
 * 10..1, enable bits 31 and 0), and libphy phy_bt_ifs_set then sets bits
 * 20..11 to 980, or 1020 when 0x3ff450d0 bit 30 is set. The result equals
 * the native readback (0xa45ea191); without this word the D4
 * radiates no BLE packet. */
static inline void fun_ble_d4_bt_tx_if(void)
{
    unsigned ifs=(ESP32_RADIO_READ(0x3ff450d0u)&0x40000000u)?1020u:980u;
    esp32_radio_update(0x3ff5103cu,0x7fe00000u,290u<<21);
    esp32_radio_update(0x3ff5103cu,0x001ff800u,ifs<<11);
    esp32_radio_update(0x3ff5103cu,0x000007feu,200u<<1);
    esp32_radio_update(0x3ff5103cu,0x80000001u,0x80000001u);
}
/* librtc BT_init_rx_filters(56), called by bt_bb_init_cmplx right after
 * BT_tx_if_init. 0x3ff5105c, 0x3ff51020 and 0x3ff51084 then match the
 * native readback. */
static inline void fun_ble_d4_bt_rx_filters(unsigned offset)
{
    ESP32_RADIO_WRITE(0x3ff51028u,23u);
    esp32_radio_update(0x3ff5105cu,0x03e00000u,0x03400000u);
    esp32_radio_update(0x3ff5105cu,0x0000f800u,0x00009800u);
    esp32_radio_update(0x3ff51058u,0x0000fc00u,0x00005000u);
    esp32_radio_update(0x3ff51020u,0x3fu,(0u-offset)&0x3fu);
    esp32_radio_update(0x3ff5c07cu,0x00ff0000u,0x00a10000u);
    esp32_radio_update(0x3ff5c090u,0x3e000000u,0x32000000u);
    esp32_radio_update(0x3ff5c090u,0x01f00000u,0x00700000u);
    esp32_radio_update(0x3ff5c080u,0x0001ff00u,0x0001d400u);
    esp32_radio_update(0x3ff5c0d0u,0x000001ffu,0x1d4u);
    esp32_radio_update(0x3ff5c080u,0x007e0000u,0x00180000u);
    esp32_radio_update(0x3ff5104cu,0x00007c00u,0x00007800u);
    esp32_radio_update(0x3ff5c07cu,0x0f000000u,0x03000000u);
    esp32_radio_update(0x3ff5c080u,0x0000003eu,8u);
    esp32_radio_update(0x3ff5c07cu,0x30000000u,0);
    esp32_radio_update(0x3ff5c080u,0xe0000000u,0x60000000u);
    esp32_radio_update(0x3ff5c084u,0x001f8000u,0x00188000u);
    esp32_radio_update(0x3ff5c084u,0x00007e00u,0x00001e00u);
    esp32_radio_update(0x3ff5c084u,0x18000000u,0);
    esp32_radio_update(0x3ff5c084u,0x07c00000u,0x00800000u);
    esp32_radio_update(0x3ff5106cu,0x000f0000u,0x00060000u);
    fun_ble_d4_alias_update(0x60032124u,0xffffffffu,0x200u);
    esp32_radio_update(0x3ff51084u,0x00ff0000u,0x00fb0000u);
}
/* bt_bb_init_cmplx's analog writes through g_phyFuns i2c_writeReg_Mask:
 * block 0x67, host 1, {register, msb, lsb, value}. */
static inline int fun_ble_d4_bt_analog(void)
{
    static const uint8_t writes[8][4]={{15,2,0,1},{15,3,3,1},{6,6,0,110},{5,6,0,108},
        {15,4,4,0},{11,4,3,0},{8,6,0,12},{7,6,0,10}};
    for(unsigned i=0;i<8u;++i){
        uint8_t mask=(uint8_t)(((1u<<(writes[i][1]-writes[i][2]+1u))-1u)<<writes[i][2]);
        int r=esp32_analog_update(0x67u,1u,writes[i][0],mask,(uint8_t)(writes[i][3]<<writes[i][2]),10000u);
        if(r)return r;
    }
    return 0;
}
static inline int fun_ble_d4_bt_frontend(void)
{
    /* bt_bb_init_cmplx */
    esp32_radio_update(0x3ff51000u,0x3cu,0);
    ESP32_RADIO_WRITE(0x3ff51014u,0x18021u);
    esp32_radio_update(0x3ff51044u,0xffu,0xa0u);
    esp32_radio_update(0x3ff51040u,0x07e00000u,0);
    esp32_radio_update(0x3ff51040u,1u,1u);
    fun_ble_d4_bt_tx_if();
    fun_ble_d4_bt_rx_filters(56u);
    esp32_radio_update(0x3ff51040u,0x001ffffeu,0x199au);
    fun_ble_d4_alias_update(0x60032130u,0xffffff00u,0xe6u);
    fun_ble_d4_alias_update(0x60032130u,0xffff00ffu,0x8800u);
    fun_ble_d4_alias_update(0x600320f4u,0xffffc0ffu,0xa00u);
    fun_ble_d4_alias_update(0x600320f4u,0xffffffffu,0x3fu);
    fun_ble_d4_alias_update(0x600320f0u,0xfe00ffffu,0xdc0000u);
    fun_ble_d4_alias_update(0x600320f0u,0xfffffe00u,0xdcu);
    fun_ble_d4_alias_update(0x600320dcu,0xffff7fffu,0);
    int analog=fun_ble_d4_bt_analog();
    fun_ble_d4_alias_update(0x6000604cu,0xffff00ffu,0xc800u);
    /* r_rf_rw_bt_init (the native controller runs it before the LE part;
     * The controller reads back its radio-interface timing fields in 0x3ff51098) */
    esp32_radio_update(0x3ff51098u,1u,1u);
    esp32_radio_update(0x3ff51098u,0x0001fe00u,0x00010000u);
    esp32_radio_update(0x3ff51098u,0x000001feu,220u);
    esp32_radio_update(0x3ff51098u,0x1ffe0000u,0x00ac0000u);
    esp32_radio_update(0x3ff71080u,0x00ff0000u,0x00820000u);
    esp32_radio_update(0x3ff71080u,0x000000ffu,130u);
    esp32_radio_update(0x3ff71070u,1u<<22,0);
    esp32_radio_update(0x3ff71028u,0x1ffu,0x190u);
    esp32_radio_update(0x3ff71028u,0x3f000000u,0x2a000000u);
    esp32_radio_update(0x3ff71074u,0x001f0000u,0x00020000u);
    esp32_radio_update(0x3ff71274u,0x001f0000u,0x00020000u);
    esp32_radio_update(0x3ff71000u,0x7000u,0x7000u);
    esp32_radio_update(0x3ff71000u,0xfu,12u);
    /* r_rf_rw_le_init */
    esp32_radio_update(0x3ff51098u,1u,1u);
    esp32_radio_update(0x3ff5109cu,0x00ff0000u,0x00620000u);
    esp32_radio_update(0x3ff5109cu,0x0000ff00u,0x00005000u);
    esp32_radio_update(0x3ff5109cu,0x000000ffu,43u);
    esp32_radio_update(0x3ff71270u,1u<<22,0);
    esp32_radio_update(0x3ff71280u,0xffu,100u);
    esp32_radio_update(0x3ff71280u,0x00ff0000u,0x00640000u);
    esp32_radio_update(0x3ff71280u,0x7f000000u,0x14000000u);
    esp32_radio_update(0x3ff71074u,0x001f0000u,0x00020000u);
    esp32_radio_update(0x3ff71274u,0x001f0000u,0x00020000u);
    /* btdm_rf_bb_init_phase1: radio interface exchange-memory base */
    esp32_radio_update(0x3ff510a0u,0xffff8000u,FUN_BLE_D4_EM);
    esp32_radio_update(0x3ff5106cu,0x4000u,0);
    /* coex_bt_high_prio */
    esp32_radio_update(0x3ff5c080u,0xc0u,0);
    fun_ble_d4_alias_update(0x600310d0u,0xffffff0fu,0);
    fun_ble_d4_alias_update(0x60031300u,0xffffff0fu,0);
    fun_ble_d4_alias_update(0x60033d30u,0xffffffffu,1u);
    fun_ble_d4_alias_update(0x60033d30u,0xf0ffffffu,0x1000000u);
    fun_ble_d4_alias_update(0x60033d30u,0xff0fffffu,0x400000u);
    fun_ble_d4_alias_update(0x60033d38u,0xffff0000u,0xau);
    fun_ble_d4_alias_update(0x60033d40u,0xffffffc7u,0x10u);
    fun_ble_d4_alias_update(0x600041c4u,0xffffffffu,0x40u);
    fun_ble_d4_alias_update(0x600310d0u,0xffffffffu,1u);
    fun_ble_d4_alias_update(0x60031300u,0xffffffffu,1u);
    esp32_radio_update(0x3ff5d040u,0x80000000u,0);
    /* coexistence bit 1 in 0x3ff710d0/0x3ff71300
     * and the 0x3ff73d38 high half the Wi-Fi channel sequencer sets. */
    esp32_radio_update(0x3ff710d0u,2u,2u);
    esp32_radio_update(0x3ff71300u,2u,2u);
    esp32_radio_update(0x3ff73d38u,0xffff0000u,0x0c800000u);
    return analog;
}
/* The Wi-Fi source transmitter setup (cold transmitter_start: neutral,
 * uncalibrated PA 95 / BB 288 gain in gain RAM 110..117, PBUS work mode, RF
 * no longer forced off). wr_bt_tx_gain_mem places the BT entries eight
 * after the Wi-Fi base (0x3ff46000 bits 18..25), so 118..125 get the same
 * neutral entry. Not calibrated output power. */
static inline int fun_ble_d4_tx_enable(void)
{
    esp32_radio_force_off(1);
    const uint16_t dc[4]={256,256,256,256};
    int r=esp32_radio_tx_start(&tx_state,95,288,dc,0,-24);
    if(r)return r;
    uint32_t high=0,low=0;esp32_radio_tx_gain_pack(95,288,dc,0,&high,&low);
    for(unsigned i=118;i<126;++i)esp32_radio_gain_write(i,high,low);
    r=esp32_radio_pbus_work_mode(&pbus,10000);
    if(r)return r;
    esp32_radio_update(0x3ff460a0u,0x3c000u,0);
    esp32_radio_rx_watchdog_auto();esp32_radio_force_off(0);
    return 0;
}
/* Hardware frequency RAM for Bluetooth, as libphy get_rf_freq_init and
 * wr_rf_freq_mem fill it: 85 records, record i for 2400+i MHz, each three
 * words {cap | correction<<8, SDM, xtal DAC<<24 | BBPLL dcur<<16 | VGA<<8 |
 * LNA} (the channel_hw.h packing; Wi-Fi channel n uses record 12+5(n-1)),
 * with get_rfrx_dcap_bt's LNA/VGA codes: the record's own cap through
 * get_lna_vga_dcap_val (rfrx_cap.h), low nibbles 5 lower. Those equal the
 * native RAM read back record by record. The
 * BT core's EM table (0x40) selects even entries for TX and odd ones for RX,
 * so receive uses a different record than transmit and a single directly
 * tuned PLL cannot receive. The instruction list and enable are
 * the Wi-Fi channel_hw start on channel 1, which overwrites record 12 with
 * the same 2412 MHz values. */
static uint32_t fun_ble_d4_freq_words[85][3];
static int fun_ble_d4_freq_ram_write(unsigned record,const uint32_t words[3])
{
    for(unsigned j=0;j<3u;++j){
        esp32_radio_update(0x3ff4e0c4u,0xffu,record*3u+j);
        ESP32_RADIO_WRITE(0x3ff4e148u,words[j]);
        esp32_radio_update(0x3ff4e0c4u,0x200u,0x200u);
        esp32_radio_update(0x3ff4e0c4u,0x200u,0);
        if(ESP32_RADIO_READ(0x3ff4e0c0u)!=words[j])return -4;
    }
    return 0;
}
static inline uint8_t fun_ble_d4_bt_dcap(uint8_t code)
{
    int low=(int)(code&15u)-5;
    if(low<1)low=1;
    return (uint8_t)((code&0xf0u)|(unsigned)low);
}
static inline int fun_ble_d4_hw_freq_start(unsigned *failed)
{
    if(!(ESP32_RADIO_READ(0x3ff4e0c4u)&0x02000000u))return -3; /* precal leaves it disabled */
    int r=esp32_radio_rfrx_cap_start(&rx_cap,10000);
    for(unsigned i=0;i<85u && !r;++i){
        r=esp32_radio_rfpll_tune_mhz(&rfpll,2400u+i,FUN_ESP32_XTAL_MHZ,0,10000);
        esp32_radio_hw_channel_input in;uint8_t data[11];
        if(!r)r=esp32_radio_hw_channel_collect(1u,rfpll.sdm,&in,10000);
        uint8_t lna=0,vga=0;
        if(!r)r=esp32_radio_rfrx_cap_values(in.cap,&lna,&vga);
        if(!r){in.lna=fun_ble_d4_bt_dcap(lna);in.vga=fun_ble_d4_bt_dcap(vga);
            r=esp32_radio_hw_channel_pack(&in,fun_ble_d4_freq_words[i],data);}
        if(!r)r=fun_ble_d4_freq_ram_write(i,fun_ble_d4_freq_words[i]);
        if(r && failed)*failed=i;
    }
    if(!r)r=esp32_radio_rfpll_tune_mhz(&rfpll,2412u,FUN_ESP32_XTAL_MHZ,0,10000);
    if(!r)r=esp32_radio_hw_channel_collect_owned(&channel_collect,1u,rfpll.sdm,&channel_input,10000);
    /* The switch's PLL-control instruction (0x3ff4e0c8 bits 23..16) carries
     * bit 7 natively (0xb0); the source reads reg 98/1/0 with bit 7
     * clear (0x30). Without it the core's switches to 2480 MHz never lock:
     * channel 39 0/0, with it 27/27. */
    if(!r)channel_input.pll_control|=0x80u;
    if(!r)r=esp32_radio_hw_channel_start(&hw_channel,&channel_input,10000);
    return r;
}
static unsigned fun_ble_d4_hw_freq=1,fun_ble_d4_hw_freq_failed;
/* Power, PLL, CPU 80 MHz, precal, PBUS program, baseband and RFPLL at mhz.
 * Returns the first failing step's result; esp32_radio_shutdown() undoes any of it. */
static inline int fun_ble_d4_rf_start(fun_ble_d4_rf *s,unsigned mhz)
{
    if(s->active)return -3;
    esp32_phy_sleep_state filters={0};uint8_t regulator=0;
    int r=esp32_radio_power_on()?0:-1;
    if(!r)r=esp32_radio_bbpll_320(&bbpll,FUN_ESP32_XTAL_MHZ,10000);
    if(!r)r=esp32_radio_cpu80_start(&cpu,FUN_ESP32_XTAL_MHZ);
    if(!r){esp32_radio_reset_digital();r=esp32_radio_precal(10000,&regulator);}
    unsigned crystal=FUN_ESP32_XTAL_MHZ==40?0:FUN_ESP32_XTAL_MHZ==26?1:2;
    if(!r)r=esp32_radio_rc_calibrate(&filters,crystal,95,195,10000);
    if(!r)r=esp32_radio_bb_clock_start(&early_bb);
    if(!r)r=esp32_radio_pbus_start(&pbus,10000);
    if(!r)r=esp32_radio_pbus_neutral_off(&pbus,10000);
    if(!r)r=esp32_radio_pbus_program_start(&program);
    if(!r)r=esp32_radio_bb_start(&bb);
    if(!r)r=esp32_radio_rfpll_start(&rfpll,10000);
    if(!r && fun_ble_d4_hw_freq)r=fun_ble_d4_hw_freq_start(&fun_ble_d4_hw_freq_failed);
    if(!r && !fun_ble_d4_hw_freq)r=esp32_radio_rfpll_tune_mhz(&rfpll,mhz,FUN_ESP32_XTAL_MHZ,0,10000);
    if(!r)r=fun_ble_d4_tx_enable();
    s->active=1;s->mhz=mhz;s->result=r;
    return r;
}
static inline int fun_ble_d4_rf_tune(fun_ble_d4_rf *s,unsigned mhz)
{
    if(!s->active)return -2;
    int r=esp32_radio_rfpll_tune_mhz(&rfpll,mhz,FUN_ESP32_XTAL_MHZ,0,10000);
    if(!r)s->mhz=mhz;
    return r;
}
static inline int fun_ble_d4_rf_stop(fun_ble_d4_rf *s)
{
    if(!s->active)return 0;
    esp32_radio_update(0x3ff51098u,1u,0);
    esp32_radio_force_off(1);
    int r=esp32_radio_shutdown();s->active=0;return r;
}
#endif

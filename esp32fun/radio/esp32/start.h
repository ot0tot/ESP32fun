/* SPDX-License-Identifier: MIT */
#ifndef FUN_CLASSIC_RADIO_START_H
#define FUN_CLASSIC_RADIO_START_H
#include "esp32fun.h"
#include "fun_clock_esp32.h"
#include "power.h"
#include "bbpll.h"
#include "cpu_clock.h"
#include "precal.h"
#include "pbus_cold.h"
#include "rfpll_cold.h"
#include "gain_cold.h"
#include "bb_cold.h"
#include "pbus_program.h"
#include "gain_table.h"
#include "mac.h"
#include "mac_init.h"
#include "coexist.h"
#include "rx_controls.h"
#if ESP32_RADIO_DC_CALIBRATION
#include "rx_dc_cal.h"

static esp32_radio_rx_dc_result radio_dc_result;
#endif
#include "rfrx_cap.h"
#include "rx_request.h"
#include "channel_hw.h"
#include "bb_clock.h"
#include "bg_control.h"
#include "tx_cold.h"
#include "tx_queue.h"
static esp32_radio_bbpll_state bbpll;
static esp32_radio_cpu_state cpu;
static esp32_radio_pbus_state pbus;
static esp32_radio_rfpll_state rfpll;
static esp32_radio_bb_state bb;
static esp32_radio_pbus_program_state program;
static esp32_radio_coex_state coex;
static esp32_radio_rx_controls_state rx_controls;
static esp32_radio_rfrx_cap_state rx_cap;
static esp32_radio_rx_request_state rx_request;
static esp32_radio_hw_channel_collect_state channel_collect;
static esp32_radio_hw_channel_state hw_channel;
static esp32_radio_hw_channel_input channel_input;
static esp32_radio_bb_clock_state early_bb;
static esp32_radio_bg_control_state bg_control;
static esp32_radio_tx_state tx_state;
static unsigned mac_active;
static unsigned rx_outer_active;
static uint32_t bb_clock_saved,gain_control_saved;
static uint32_t gain_table[ESP32_RADIO_RX_GAIN_WORDS];
#ifndef ESP32_RADIO_RX_BUFFERS
#define ESP32_RADIO_RX_BUFFERS 4u
#endif
_Static_assert(ESP32_RADIO_RX_BUFFERS>=2u&&ESP32_RADIO_RX_BUFFERS<=32u,"RX queue bounds");
static esp32_mac_descriptor rx[ESP32_RADIO_RX_BUFFERS] __attribute__((aligned(4)));
#ifndef ESP32_RADIO_RX_BYTES
#define ESP32_RADIO_RX_BYTES 1664u
#endif
static struct {uint32_t before;uint8_t bytes[ESP32_RADIO_RX_BYTES];uint32_t after;} rx_data[ESP32_RADIO_RX_BUFFERS] __attribute__((aligned(4)));
static unsigned radio_channel;
#if ESP32_RADIO_DC_CALIBRATION
static inline int esp32_radio_calibrate_receiver(unsigned entries)
{
    esp32_mac_rx_stop();esp32_radio_force_off(1);
    uint32_t gate=ESP32_RADIO_READ(0x3ff450dcu),agc=ESP32_RADIO_READ(0x3ff5c030u);
    esp32_radio_update(0x3ff450dcu,0x08000000u,0);
    esp32_radio_update(0x3ff5c030u,0x100u,0x100u);
    esp32_radio_update(0x3ff460a0u,0xc000u,0xc000u);
    esp32_radio_update(0x3ff4609cu,0x08000000u,0);
    esp32_radio_update(0x3ff46094u,1u,1u);
    int result=esp32_radio_pbus_rx_on(&pbus,0,10000);
    if(!result){
        esp32_radio_force_off(0);
        result=esp32_radio_rx_dc_collect(&pbus,gain_table,ESP32_RADIO_RX_GAIN_WORDS,entries,2000,&radio_dc_result);
    }
    if(!result)result=esp32_radio_rx_dc_install(gain_table,ESP32_RADIO_RX_GAIN_WORDS,entries,&radio_dc_result);
    esp32_radio_force_off(1);
    esp32_radio_update(0x3ff450dcu,0x08000000u,gate);
    esp32_radio_update(0x3ff5c030u,0x100u,agc);

    return result;
}
#endif
static inline int esp32_radio_tx_enable(void)
{
    esp32_mac_rx_stop();esp32_radio_force_off(1);
    const uint16_t dc[4]={256,256,256,256};
    int r=esp32_radio_tx_start(&tx_state,95,288,dc,0,-24);

    if(r)return r;
    r=esp32_radio_pbus_work_mode(&pbus,10000);
    if(r)return r;
    esp32_radio_update(0x3ff460a0u,0x3c000u,0);
    esp32_radio_rx_watchdog_auto();esp32_radio_force_off(0);
    return 0;
}
static inline int esp32_radio_enable_rx(const uint8_t own[6])
{
    esp32_radio_rx_gain_result gains={0};
    int r=esp32_radio_wifi_rx_gain_generate(gain_table,ESP32_RADIO_RX_GAIN_WORDS,3,&gains);
    if(!r)r=esp32_radio_rx_gain_install_neutral(gain_table,gains.words,gains.entries,0);

    if(r)return r;
    bb_clock_saved=ESP32_RADIO_READ(0x3ff00024u);gain_control_saved=ESP32_RADIO_READ(0x3ff450dcu);
    rx_outer_active=1;
    r=esp32_radio_rx_gain_enable_wifi(gains.last_index);if(r)return r;
    for(unsigned n=0;n<ESP32_RADIO_RX_BUFFERS&&!r;++n){
        rx_data[n].before=0xc3d4a55au;rx_data[n].after=0x5aa5d4c3u;
        for(unsigned i=0;i<sizeof(rx_data[n].bytes);++i)rx_data[n].bytes[i]=0xa5u;
        r=esp32_mac_descriptor_setup(rx+n,(uint32_t)(uintptr_t)rx_data[n].bytes,sizeof(rx_data[n].bytes),
            sizeof(rx_data[n].bytes),n+1u<ESP32_RADIO_RX_BUFFERS?(uint32_t)(uintptr_t)(rx+n+1):0,0);
    }
    if(!r){mac_active=1;r=esp32_mac_init((uint32_t)(uintptr_t)rx,10000);}
    if(!r)r=esp32_mac_scanning_filter(0,own);
    if(!r)r=esp32_radio_rx_controls_start(&rx_controls,10000);
    if(!r)r=esp32_radio_rx_channel_reference(radio_channel);

    if(!r)r=esp32_radio_coex_priority(&coex);
    if(!r)r=esp32_radio_rx_request_start(&rx_request);

    if(!r)r=esp32_mac_rx_start((uint32_t)(uintptr_t)rx,10000);
    if(r){return r;}
    {
#if ESP32_RADIO_DC_CALIBRATION
        {
            radio_dc_result=(esp32_radio_rx_dc_result){0};r=esp32_radio_calibrate_receiver(gains.entries);
            if(r)return r;
            /* Discard frames from the pre-calibration seed phase. DMA has
             * been stopped throughout calibration; retain and check guards. */
            for(unsigned n=0;n<ESP32_RADIO_RX_BUFFERS&&!r;++n){
                if(rx_data[n].before!=0xc3d4a55au||rx_data[n].after!=0x5aa5d4c3u)return -4;
                r=esp32_mac_descriptor_setup(rx+n,(uint32_t)(uintptr_t)rx_data[n].bytes,
                    sizeof(rx_data[n].bytes),sizeof(rx_data[n].bytes),
                    n+1u<ESP32_RADIO_RX_BUFFERS?(uint32_t)(uintptr_t)(rx+n+1u):0,0);
            }
            if(r)return r;
        }
#endif
        r=esp32_radio_tx_enable();
        if(!r)r=esp32_mac_rx_start((uint32_t)(uintptr_t)rx,10000);
        return r;
    }
}
static inline int esp32_radio_shutdown(void)
{
    int first_err=0,r=0;
    if(mac_active){
        esp32_radio_force_off(1);r=esp32_mac_stop(10000);
        if(r&&!first_err)first_err=r;
        mac_active=0;
    }
    if(hw_channel.active){r=esp32_radio_hw_channel_restore(&hw_channel,10000);if(r&&!first_err)first_err=r;hw_channel.active=0;}
    if(channel_collect.active){r=esp32_radio_hw_channel_collect_recover(&channel_collect,10000);if(r&&!first_err)first_err=r;channel_collect.active=0;}
    esp32_radio_coex_restore(&coex);
    if(rx_request.active){r=esp32_radio_rx_request_restore(&rx_request);if(r&&!first_err)first_err=r;rx_request.active=0;}
    if(tx_state.active){r=esp32_radio_tx_restore(&tx_state);if(r&&!first_err)first_err=r;tx_state.active=0;}
    if(bg_control.active){r=esp32_radio_bg_control_restore(&bg_control);if(r&&!first_err)first_err=r;bg_control.active=0;}
    if(rx_controls.active){r=esp32_radio_rx_controls_restore(&rx_controls,10000);if(r&&!first_err)first_err=r;rx_controls.active=0;}
    if(rx_cap.active){r=esp32_radio_rfrx_cap_restore(&rx_cap,10000);if(r&&!first_err)first_err=r;rx_cap.active=0;}
    if(program.active){r=esp32_radio_pbus_program_restore(&program);if(r&&!first_err)first_err=r;program.active=0;}
    if(bb.active){r=esp32_radio_bb_restore(&bb);if(r&&!first_err)first_err=r;bb.active=0;}
    if(rfpll.active){r=esp32_radio_rfpll_restore(&rfpll,10000);if(r&&!first_err)first_err=r;rfpll.active=0;}
    if(pbus.active){r=esp32_radio_pbus_restore(&pbus,10000);if(r&&!first_err)first_err=r;pbus.active=0;}
    if(rx_outer_active){
        ESP32_RADIO_WRITE(0x3ff450dcu,gain_control_saved);
        ESP32_RADIO_WRITE(0x3ff00024u,bb_clock_saved);rx_outer_active=0;
    }
    if(early_bb.active){r=esp32_radio_bb_clock_restore(&early_bb);if(r&&!first_err)first_err=r;early_bb.active=0;}
    if(cpu.active){r=esp32_radio_cpu_restore(&cpu);if(r&&!first_err)first_err=r;cpu.active=0;}
    if(bbpll.saved){r=esp32_radio_bbpll_restore(&bbpll,10000);if(r&&!first_err)first_err=r;bbpll.saved=0;}
    esp32_radio_power_off();
    return first_err;
}
static inline int esp32_radio_start_duplex(const uint8_t own[6])
{
    if(rfpll.active||pbus.active||cpu.active||bbpll.saved||bb.active||program.active||rx_controls.active||rx_cap.active||rx_request.active||channel_collect.active||hw_channel.active||early_bb.active||bg_control.active||rx_outer_active||mac_active||tx_state.active){return -3;}
    esp32_phy_sleep_state filters={0};uint8_t regulator=0;
    int r=esp32_radio_power_on()?0:-1;
    if(!r)r=esp32_radio_bbpll_320(&bbpll,FUN_ESP32_XTAL_MHZ,10000);
    if(!r)r=esp32_radio_cpu80_start(&cpu,FUN_ESP32_XTAL_MHZ);
    if(!r){esp32_radio_reset_digital();r=esp32_radio_precal(10000,&regulator);}
    unsigned crystal=FUN_ESP32_XTAL_MHZ==40?0:FUN_ESP32_XTAL_MHZ==26?1:2;
    if(!r)r=esp32_radio_rc_calibrate(&filters,crystal,95,195,10000);

    if(!r){
        r=esp32_radio_bb_clock_start(&early_bb);

    }
    if(!r)r=esp32_radio_pbus_start(&pbus,10000);
    if(!r)r=esp32_radio_pbus_neutral_off(&pbus,10000);

    if(!r){
        r=esp32_radio_pbus_program_start(&program);


        if(!r)r=esp32_radio_bb_start(&bb);

    }
    if(!r)r=esp32_radio_rfpll_start(&rfpll,10000);
    static const unsigned channels[3]={1,6,14};
    for(unsigned i=0;i<3&&!r;++i){
        r=esp32_radio_rfpll_tune(&rfpll,channels[i],FUN_ESP32_XTAL_MHZ,0,10000);
        uint8_t actual[3]={0};int readback=0;
        if(!r)for(unsigned n=0;n<3&&!readback;++n)readback=esp32_analog_read(99,0,(uint8_t)(3+n),&actual[n],10000);
        if(!r&&readback)r=readback;
        for(unsigned n=0;n<3&&!r;++n)if(actual[n]!=rfpll.sdm[n])r=-4;

    }
    if(!r){
        r=esp32_radio_rfpll_tune(&rfpll,radio_channel,FUN_ESP32_XTAL_MHZ,0,10000);
        if(!r)r=esp32_radio_rfrx_cap_start(&rx_cap,10000);

        if(!r)r=esp32_radio_hw_channel_collect_owned(&channel_collect,radio_channel,rfpll.sdm,&channel_input,10000);
        if(!r)r=esp32_radio_hw_channel_start(&hw_channel,&channel_input,10000);

        if(!r)r=esp32_radio_bg_control_start(&bg_control);

        if(!r)r=esp32_radio_enable_rx(own);
    }
    if(!r)return 0; /* library owner keeps RF/MAC active */

    (void)esp32_radio_shutdown();
    return r;
}

#endif

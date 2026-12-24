/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * Source reconstruction of classic hardware-channel instruction/data setup:
 * bt_get_i2c_data, bt_i2c_write_set, wr_rf_freq_mem, write_wifi_chan_data,
 * bt_i2c_set_wifi_data, i2cmst_reg_init and phy_en_hw_set_freq.
 * Exact licensed inputs and assembly-loop corrections: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM radio controller, captured calibration or RAM replay. */
#ifndef ESP32_RADIO_CHANNEL_HW_H
#define ESP32_RADIO_CHANNEL_HW_H
#include "rfrx_cap.h"

typedef struct {
    uint8_t channel,cap,correction,sdm[3],xtal_dac,bbpll_dcur,lna,vga,pll_control;
} esp32_radio_hw_channel_input;
typedef struct {uint32_t address,mask;} esp32_radio_hw_channel_field;
static const esp32_radio_hw_channel_field esp32_radio_hw_channel_fields[]={
    {0x3ff4e0c4u,0x63ffffffu},
    {0x3ff4e0c8u,0x00ffffffu},{0x3ff4e118u,0xff000000u},
    {0x3ff4e0d0u,0xffffffffu},{0x3ff4e0d4u,0x00000fffu},
    {0x3ff4e0d8u,0xffffffffu},{0x3ff4e0dcu,0xffffffffu},
    {0x3ff4e0e0u,0xffffffffu},{0x3ff4e0e4u,0xffffffffu},
    {0x3ff4e0e8u,0xffffffffu},{0x3ff4e0ecu,0x0000ffffu},
    {0x3ff4e100u,0xffffffffu},{0x3ff4e104u,0x00000fffu},
    {0x3ff4e11cu,0xffffffffu},{0x3ff4e120u,0x00000fffu},
    {0x3ff4e128u,0x000007ffu},{0x3ff4e12cu,0x000007ffu},
    {0x3ff4e130u,0xffffffffu},{0x3ff4e134u,0xffffffffu},
    {0x3ff4e138u,0x00ffffffu},{0x3ff4e164u,0xffffffffu},
    {0x3ff73d38u,0xffff0000u},{0x3ff5c07cu,0x00ff0000u}
};
#define ESP32_RADIO_HW_CHANNEL_FIELDS (sizeof(esp32_radio_hw_channel_fields)/sizeof(esp32_radio_hw_channel_fields[0]))
typedef struct {
    uint32_t saved[ESP32_RADIO_HW_CHANNEL_FIELDS],words[3],failed_address;
    uint8_t active,ram_written,frequency_index,enabled;
} esp32_radio_hw_channel_state;
static inline unsigned esp32_radio_hw_channel_index(unsigned channel)
{return channel>=1u&&channel<=13u?12u+5u*(channel-1u):channel==14u?84u:256u;}
/* Raw PLL correction is the native (reg2 high nibble | reg6 low nibble |80).
 * SDM order is source rfpll_sdm's [integer, fractional high, fractional low]. */
static inline int esp32_radio_hw_channel_pack(const esp32_radio_hw_channel_input *in,
                                             uint32_t words[3],uint8_t data[11])
{
    if(!in||!words||!data||esp32_radio_hw_channel_index(in->channel)>84u||!(in->correction&0x80u))return -2;
    uint8_t l=0,v=0;
    if(esp32_radio_rfrx_cap_values(in->cap,&l,&v))return -2;
    words[0]=(uint32_t)in->cap|((uint32_t)in->correction<<8);
    words[1]=((uint32_t)in->sdm[0]<<16)|((uint32_t)in->sdm[1]<<8)|in->sdm[2];
    words[2]=((uint32_t)in->xtal_dac<<24)|((uint32_t)in->bbpll_dcur<<16)|((uint32_t)in->vga<<8)|in->lna;
    data[0]=0;data[1]=in->cap;data[2]=in->correction;data[3]=7;
    data[4]=in->sdm[0];data[5]=in->sdm[2];data[6]=in->sdm[1];data[7]=0x17;
    data[8]=(uint8_t)((in->pll_control&0x9fu)|0x20u);
    /* Native write_wifi_chan_data preserves LNA high nibble for BOTH codes. */
    data[9]=(uint8_t)((in->lna&0xf0u)|(l&15u));
    data[10]=(uint8_t)((data[9]&0xf0u)|(v&15u));
    return 0;
}
/* Collect only live source-owned inputs after the FINAL tune and cap stage.
 * Caller excludes other analog users and owns recovery on analog timeout,
 * exactly as for esp32_analog_read; this helper never enables HW sequencing. */
static inline int esp32_radio_hw_channel_collect(unsigned channel,const uint8_t sdm[3],
    esp32_radio_hw_channel_input *out,unsigned polls)
{
    if(!out||!sdm||polls<2u||esp32_radio_hw_channel_index(channel)>84u)return -2;
    esp32_radio_hw_channel_input v={0};v.channel=(uint8_t)channel;
    uint8_t a=0,b=0;int r=esp32_analog_read(98,1,5,&v.cap,polls);
    if(!r)r=esp32_analog_read(98,1,2,&a,polls);
    if(!r)r=esp32_analog_read(98,1,6,&b,polls);
    v.correction=(uint8_t)((a&0xf0u)|(b&15u)|0x80u);
    if(!r)r=esp32_analog_read(98,1,0,&v.pll_control,polls);
    if(!r)r=esp32_analog_read(104,3,0,&v.xtal_dac,polls);
    if(!r)r=esp32_analog_read(102,4,5,&v.bbpll_dcur,polls);
    if(!r)r=esp32_analog_read(100,0,4,&v.lna,polls);
    if(!r)r=esp32_analog_read(100,0,7,&v.vga,polls);
    if(r)return r;
    for(unsigned i=0;i<3;++i)v.sdm[i]=sdm[i];
    *out=v;return 0;
}
typedef struct {uint32_t saved_enable;uint8_t active;} esp32_radio_hw_channel_collect_state;
/* Optional owning wrapper, recommended for firmware orchestration. A failed
 * read can leave ANY of hosts0/1/3/4 busy; recover this state before restoring
 * Rcap (which owns only hosts0/1) or disabling outer analog power. */
static inline int esp32_radio_hw_channel_collect_owned(esp32_radio_hw_channel_collect_state *s,
    unsigned channel,const uint8_t sdm[3],esp32_radio_hw_channel_input *out,unsigned polls)
{
    if(!s||s->active||!out||!sdm||polls<2u||esp32_radio_hw_channel_index(channel)>84u)return -2;
    s->saved_enable=ESP32_RADIO_READ(ESP32_ANALOG_ENABLE);s->active=1;
    int r=esp32_radio_hw_channel_collect(channel,sdm,out,polls);
    if(!r)s->active=0;
    return r;
}
static inline int esp32_radio_hw_channel_collect_recover(esp32_radio_hw_channel_collect_state *s,unsigned polls)
{
    if(!s||!s->active||!polls)return -2;
    for(unsigned host=0;host<5;++host){
        unsigned budget=polls;
        if(esp32_radio_wait_clear(ESP32_ANALOG_COMMAND+4u*host,ESP32_ANALOG_BUSY,&budget))return -1;
    }
    ESP32_RADIO_WRITE(ESP32_ANALOG_ENABLE,s->saved_enable);
    if(ESP32_RADIO_READ(ESP32_ANALOG_ENABLE)!=s->saved_enable)return -4;
    s->active=0;return 0;
}
static inline int esp32_radio_hw_channel_set(esp32_radio_hw_channel_state *s,uint32_t a,uint32_t m,uint32_t v)
{
    esp32_radio_update(a,m,v);
    if((ESP32_RADIO_READ(a)&m)!=(v&m)){s->failed_address=a;return -4;}
    return 0;
}
/* Cold exclusive owner: CPU/APB80, stable final source PLL, RF forced off,
 * no MAC DMA, hardware channel updates already disabled by source precal.
 * Programs one fully derived channel (1..14), not an all-channel calibration.
 * RAM content is NOT restored: stop/restore controls, then cold power down
 * before lending the radio to another owner. ram_written records that fact. */
static inline int esp32_radio_hw_channel_start(esp32_radio_hw_channel_state *s,
    const esp32_radio_hw_channel_input *in,unsigned polls)
{
    uint32_t words[3];uint8_t data[11];
    if(!s||s->active||!polls||esp32_radio_hw_channel_pack(in,words,data))return -2;
    if(!(ESP32_RADIO_READ(0x3ff4e0c4u)&0x02000000u))return -3;
    if(esp32_radio_wait_clear(0x3ff4e168u,0x80000000u,&polls))return -1;
    if(ESP32_RADIO_READ(0x3ff4e0c4u)&0x300u)return -3;
    for(unsigned i=0;i<ESP32_RADIO_HW_CHANNEL_FIELDS;++i)s->saved[i]=ESP32_RADIO_READ(esp32_radio_hw_channel_fields[i].address);
    s->active=1;s->ram_written=s->enabled=0;s->failed_address=0;
    s->frequency_index=(uint8_t)esp32_radio_hw_channel_index(in->channel);
    for(unsigned i=0;i<3;++i)s->words[i]=words[i];
#define FXHW_SET(a,m,v) do{int fxhw_r=esp32_radio_hw_channel_set(s,(a),(m),(v));if(fxhw_r)return fxhw_r;}while(0)
    /* Native setup first describes all11 instructions. i2cmst_reg_init below
     * then selects count9; the final two analog fields are still populated. */
    FXHW_SET(0x3ff4e0c4u,0x7c00u,11u<<10);
    FXHW_SET(0x3ff4e164u,0xffffffffu,1u);
    static const uint8_t hosts[11]={0,1,1,0,0,0,0,0,1,0,0};
    static const uint8_t blocks[11]={99,98,98,99,99,99,99,99,98,100,100};
    static const uint8_t regs[11]={0,1,2,0,3,5,4,0,0,4,7};
    static const uint8_t slots[11]={15,16,17,0,22,20,21,1,2,24,25};
    for(unsigned i=0;i<11;++i){
        uint32_t shift=(i&7u)*4u;
        FXHW_SET(0x3ff4e100u+(i/8u)*4u,15u<<shift,(uint32_t)hosts[i]<<shift);
        shift=(i&1u)*16u;
        FXHW_SET(0x3ff4e0d8u+(i/2u)*4u,0xffffu<<shift,((uint32_t)blocks[i]|((uint32_t)regs[i]<<8))<<shift);
        shift=(i&7u)*4u;
        FXHW_SET(0x3ff4e0d0u+(i/8u)*4u,15u<<shift,(uint32_t)(slots[i]&15u)<<shift);
        FXHW_SET(0x3ff4e11cu+(i/8u)*4u,15u<<shift,(uint32_t)(slots[i]&15u)<<shift);
        FXHW_SET(0x3ff4e128u,1u<<i,(uint32_t)(slots[i]>>4)<<i);
        FXHW_SET(0x3ff4e12cu,1u<<i,(uint32_t)(slots[i]>>4)<<i);
    }
    FXHW_SET(0x3ff4e0c8u,0x00ffffffu,7u|(0x17u<<8)|((uint32_t)data[8]<<16));
    FXHW_SET(0x3ff4e118u,0xff000000u,0);
    for(unsigned i=0;i<3;++i){
        unsigned index=(unsigned)s->frequency_index*3u+i;
        /* Verify selected address BEFORE the write strobe. */
        FXHW_SET(0x3ff4e0c4u,255u,index);
        ESP32_RADIO_WRITE(0x3ff4e148u,words[i]);s->ram_written=1;
        esp32_radio_update(0x3ff4e0c4u,0x200u,0x200u);
        FXHW_SET(0x3ff4e0c4u,0x200u,0);
        if(ESP32_RADIO_READ(0x3ff4e0c0u)!=words[i]){s->failed_address=0x3ff4e0c0u;return -4;}
    }
    for(unsigned i=0;i<11;++i){
        unsigned shift=(i&3u)*8u;
        FXHW_SET(0x3ff4e130u+(i/4u)*4u,255u<<shift,(uint32_t)data[i]<<shift);
    }
    FXHW_SET(0x3ff73d38u,0xffff0000u,0x0c800000u);
    /* Exact i2cmst_reg_init timing/gate sequence and final count9. */
    FXHW_SET(0x3ff4e0c4u,0x000f0000u,0x00020000u);
    FXHW_SET(0x3ff4e0c4u,0x00f00000u,0x00400000u);
    FXHW_SET(0x3ff4e0c4u,0x01000000u,0x01000000u);
    FXHW_SET(0x3ff4e0c4u,0x40000000u,0x40000000u);
    FXHW_SET(0x3ff4e0c4u,0x20000000u,0);
    FXHW_SET(0x3ff4e0c4u,0x7c00u,9u<<10);
    FXHW_SET(0x3ff4e0c4u,255u,(unsigned)s->frequency_index<<1);
    FXHW_SET(0x3ff5c07cu,0x00ff0000u,0x009c0000u);
    FXHW_SET(0x3ff4e0c4u,0x02000000u,0);s->enabled=1;
    if(esp32_radio_wait_clear(0x3ff4e168u,0x80000000u,&polls))return -1;
#undef FXHW_SET
    return 0;
}
/* Caller has stopped MAC DMA and forced RF off. Disable hardware ownership
 * FIRST and bound completion, then restore only owned control fields. The
 * old RAM words are intentionally not replayed. Outer owner must power off. */
static inline int esp32_radio_hw_channel_restore(esp32_radio_hw_channel_state *s,unsigned polls)
{
    if(!s||!s->active||!polls)return -2;
    if(esp32_radio_hw_channel_set(s,0x3ff4e0c4u,0x02000000u,0x02000000u))return -4;
    if(esp32_radio_wait_clear(0x3ff4e168u,0x80000000u,&polls))return -1;
    s->enabled=0;
    for(unsigned n=ESP32_RADIO_HW_CHANNEL_FIELDS;n;--n){
        const esp32_radio_hw_channel_field *f=esp32_radio_hw_channel_fields+n-1u;
        if(esp32_radio_hw_channel_set(s,f->address,f->mask,s->saved[n-1u]))return -4;
    }
    s->active=0;s->failed_address=0;return 0;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 * Bounded reconstruction of native CSI length/MPDU layouts; docs/radio-sources.json.
 * Full license: repository licenses/Apache-2.0.txt. No SDK struct ABI needed. */
#ifndef FUN_RADIO_CSI_NATIVE_H
#define FUN_RADIO_CSI_NATIVE_H
#include "../fun_wifi_csi.h"

static inline uint16_t fun_csi_le16(const uint8_t *p)
{ return (uint16_t)((unsigned)p[0]|((unsigned)p[1]<<8)); }
static inline uint32_t fun_csi_le32(const uint8_t *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

typedef struct {
    unsigned csi_offset,csi_bytes,status_offset,frame_offset,frame_bytes;
    uint8_t state,estimate_valid;
} fun_csi_native_view;

/* Native RX base excludes per-MPDU status: ESP32 24+4, S2 32+4,
 * S3/C3 44+4, C5 56+8 (+SIGB), C6 84+8. CSI precedes per-MPDU status.
 * No search for a plausible MAC header, no payload-only CSI inference. */
static inline int fun_csi_native_view_parse(unsigned target,const uint8_t *raw,unsigned used,fun_csi_native_view *view)
{
    if(!raw || !view || used>16384u)return FUN_CSI_INVALID;
    unsigned base=0,word=0,status_bytes=4,csi=0;
    switch(target){
        case FUN_CSI_ESP32:base=24;word=20;break;
        case FUN_CSI_S2:base=32;word=24;break;
        case FUN_CSI_S3:case FUN_CSI_C3:base=44;word=28;break;
        case FUN_CSI_C5:base=56;word=38;status_bytes=8;break;
        case FUN_CSI_C6:base=84;word=33;status_bytes=8;break;
        default:return FUN_CSI_UNSUPPORTED;
    }
    if(used<base+status_bytes)return FUN_CSI_FORMAT;
    uint8_t estimate_valid=1;
    if(status_bytes==8){
        csi=fun_csi_le16(raw+word)&1023u;estimate_valid=(raw[word+1u]>>2)&1u;
        if(target==FUN_CSI_C5 && (raw[43]&128u)){
            unsigned sigb=(raw[43]&127u)+((raw[42]>>5)!=0u);
            base+=(sigb+3u)&~3u;
        }
    }else csi=(fun_csi_le32(raw+word)>>8)&1023u;
    unsigned status=base+((csi+3u)&~3u);
    if(status>used || status_bytes>used-status)return FUN_CSI_FORMAT;
    unsigned air=fun_csi_le16(raw+status)&(status_bytes==8?16383u:4095u);
    if(air<14u)return FUN_CSI_FORMAT;
    unsigned body=air-4u,offset=status+status_bytes;
    /* Existing source station modes strip FCS. A diagnostic with preserved
     * FCS may supply four additional bytes; no FCS validity is inferred here. */
    unsigned padded=(body+3u)&~3u;
    if(used-offset!=padded && used-offset!=padded+4u)return FUN_CSI_FORMAT;
    *view=(fun_csi_native_view){base,csi,status,offset,body,raw[status+(status_bytes==8?4u:3u)],estimate_valid};
    return csi?0:FUN_CSI_EMPTY;
}

static inline int fun_csi_add_part(fun_wifi_csi_metadata *m,unsigned offset,unsigned tones,
                                 unsigned profile,unsigned stream,unsigned format,unsigned layout,int first)
{
    if(m->part_count>=FUN_WIFI_CSI_MAX_PARTS || tones>512)return FUN_CSI_FORMAT;
    unsigned bytes=tones*fun_wifi_csi_stride(format);
    if(offset>m->native_bytes || bytes>m->native_bytes-offset)return FUN_CSI_FORMAT;
    fun_wifi_csi_part *p=m->parts+m->part_count++;
    *p=(fun_wifi_csi_part){(uint16_t)offset,(uint16_t)bytes,(uint16_t)tones,(int16_t)first,
                         (uint8_t)profile,(uint8_t)stream,(uint8_t)format,(uint8_t)layout};
    m->profiles|=profile;return 0;
}

/* Split the documented classic LLTF/HT/STBC concatenation. DMA alignment
 * padding is preserved in native[] but never exposed as an extra tone. */
static inline int fun_csi_classic_parts(fun_wifi_csi_metadata *m,const fun_wifi_csi_config *c,
                                      unsigned stbc,unsigned secondary)
{
    unsigned offset=0;
    if(c->profiles&FUN_CSI_LLTF){
        unsigned layout=secondary?FUN_CSI_COMPACT:FUN_CSI_CLASSIC;
        int first=m->bandwidth_mhz==20?-32:secondary==1?-64:0;
        int rc=fun_csi_add_part(m,offset,64,FUN_CSI_LLTF,0,FUN_CSI_QI8,layout,first);if(rc)return rc;
        offset+=128;
    }
    if(m->phy!=0){
        unsigned profiles[2]={FUN_CSI_HT,FUN_CSI_STBC_HT};
        unsigned tones=m->bandwidth_mhz==40?(stbc?121u:128u):(secondary&&stbc?(secondary==1?62u:63u):64u);
        for(unsigned n=0;n<2;++n)if((c->profiles&profiles[n]) && (!n || stbc)){
            unsigned layout=secondary&&m->bandwidth_mhz==20?FUN_CSI_COMPACT:FUN_CSI_CLASSIC;
            int first=secondary==1?32-(int)tones:-32;
            int rc=fun_csi_add_part(m,offset,tones,profiles[n],n,FUN_CSI_QI8,layout,first);if(rc)return rc;
            offset+=tones*2u;
        }
    }
    return m->part_count && ((offset+3u)&~3u)==((m->native_bytes+3u)&~3u)?0:FUN_CSI_FORMAT;
}

static inline int fun_csi_modern_parts(fun_wifi_csi_metadata *m,const fun_wifi_csi_config *c)
{
    /* C5 native compact LLTF/HT fields are centered: measured DC is at
     * indices26/28, not index0. Hot 8/12-bit captures with the RF calibration
     * held fixed independently confirm the ordering. C6 full-bin overrides
     * below remain CLASSIC; do not infer one target's order from another. */
    unsigned profile=0,tones=0,format=FUN_CSI_QI8,layout=FUN_CSI_COMPACT;int first=0;
    /* cur_bb_format: 11b=0, 11g/a=1, HT=2, VHT=3, HE SU=4, MU=5,
     * ERSU=6, TB=7. A force-LLTF profile supersedes training selection. */
    if(m->phy==0)return FUN_CSI_FILTERED;
    if(m->phy==1 || c->profiles==FUN_CSI_LLTF){profile=FUN_CSI_LLTF;tones=53;first=-26;
        /* Measured C5 SDK/native length is 106 bytes in both modes. In
         * 12-bit mode: 26 I,Q pairs in 16-bit LE containers plus two trailing
         * bytes. Espressif esp-idf#18982 clarifies the sparse even tones.
         * Never reinterpret this as 53 densely packed 24-bit pairs. */
        if(m->target==FUN_CSI_C5 && c->lltf_bits==12){
            format=FUN_CSI_IQ12_WORD_LE;tones=26;layout=FUN_CSI_EVEN_NO_DC;
        }
    }else if(m->phy==2 || m->phy==3){
        profile=m->phy==2?FUN_CSI_HT:FUN_CSI_VHT;
        tones=m->bandwidth_mhz==40?117:57;first=-(int)(tones/2);
    }else{
        profile=(m->phy==5 || m->phy==7)?FUN_CSI_HE_MU:FUN_CSI_HE_SU;
        tones=245;first=-122;
        if(profile==FUN_CSI_HE_SU && !(c->profiles&FUN_CSI_HE_SU)){
            if(c->profiles==FUN_CSI_HE_DCM)profile=FUN_CSI_HE_DCM;
            else if(c->profiles==FUN_CSI_HE_BF)profile=FUN_CSI_HE_BF;
        }
        if(profile==FUN_CSI_HE_MU){
            /* RU allocation/SIGB is not interchangeable with a full SU band.
             * Preserve all delivered values; do not fabricate RU tone indices. */
            tones=m->native_bytes/2u;layout=FUN_CSI_UNMAPPED;first=0;
        }
    }
    unsigned stride=fun_wifi_csi_stride(format);
    /* The C6 v5.3.1 callback physically supplies full 64-bin LLTF (128
     * bytes), whereas C5 supplies compact 53-bin LLTF. Preserve both
     * documented DMA representations; never truncate guards into tones. */
    if(m->target==FUN_CSI_C6 && format==FUN_CSI_QI8 &&
       (profile==FUN_CSI_LLTF || profile==FUN_CSI_HT)){
        unsigned full=profile==FUN_CSI_LLTF?64u:m->bandwidth_mhz==40?128u:64u;
        if(m->native_bytes==full*2u || (profile==FUN_CSI_HT && m->native_bytes==full*4u)){
            tones=full;layout=FUN_CSI_CLASSIC;first=-(int)(full/2u);
        }
    }
    unsigned length=tones*stride;
    if(!(c->profiles&profile))return FUN_CSI_FILTERED;
    int rc=fun_csi_add_part(m,0,tones,profile,(profile>=FUN_CSI_HE_SU && c->he_stbc==2)?255u:0u,format,layout,first);if(rc)return rc;
    if(m->target==FUN_CSI_C5 && profile==FUN_CSI_LLTF && c->lltf_bits==12)
        return m->native_bytes==106u || m->native_bytes==108u?0:FUN_CSI_FORMAT;
    if((profile==FUN_CSI_HT || profile==FUN_CSI_VHT) && m->native_bytes==length*2u)
        return fun_csi_add_part(m,length,tones,profile,1,format,layout,first);
    return m->native_bytes==length || ((m->native_bytes+3u)&~3u)==((length+3u)&~3u)?0:FUN_CSI_FORMAT;
}

static inline int fun_csi_native_metadata(unsigned target,const fun_wifi_csi_config *c,const uint8_t *raw,unsigned used,
                                        uint32_t epoch,unsigned first_word_invalid,fun_csi_native_view *view,fun_wifi_csi_metadata *m)
{
    if(!c || !m || first_word_invalid>1)return FUN_CSI_INVALID;
    int rc=fun_csi_native_view_parse(target,raw,used,view);if(rc)return rc;
    memset(m,0,sizeof(*m));m->version=FUN_WIFI_CSI_VERSION;m->target=(uint8_t)target;m->epoch=epoch;
    m->native_bytes=(uint16_t)view->csi_bytes;m->rx_state=view->state;m->rssi=(int8_t)raw[0];
    m->timestamp_us=fun_csi_le32(raw+12);m->flags=FUN_CSI_TIMESTAMP_HW;
    if(first_word_invalid)m->flags|=FUN_CSI_FIRST_WORD_INVALID;
    else if(target==FUN_CSI_ESP32 || target==FUN_CSI_S3)m->flags|=FUN_CSI_FIRST_WORD_UNVERIFIED;
    m->he_stbc_selection=c->he_stbc;
    m->rate=raw[1]&31u;m->scale=c->scale;
    if(c->manual_scale)m->flags|=FUN_CSI_SCALED;
    unsigned secondary=0,stbc=0;
    if(target==FUN_CSI_C5 || target==FUN_CSI_C6){
        m->flags|=FUN_CSI_ESTIMATE_FLAG_PRESENT;
        if(view->estimate_valid)m->flags|=FUN_CSI_ESTIMATE_FLAG_VALID;
        m->rxend_state=raw[8];m->noise_floor=(int8_t)raw[20];m->flags|=FUN_CSI_NOISE_PRESENT;
        if(target==FUN_CSI_C5){m->channel=raw[28];secondary=raw[29];m->phy=raw[37]>>4;}
        else {m->channel=raw[21]&15u;secondary=raw[21]>>4;m->phy=raw[39]&15u;}
        uint32_t sig=fun_csi_le32(raw+4);
        m->phy_sig1=sig;m->phy_sig2=fun_csi_le16(raw+9);m->flags|=FUN_CSI_PHY_SIG_PRESENT;
        /* Native wdev fills channel/secondary from software state before its
         * public callback (C6 byte21, C5 bytes28/29). DMA does not initialize
         * those fields. LLTF uses this receiver's primary20 profile; HT CBW
         * comes from the actual HT-SIG, not that unfilled secondary byte. */
        m->bandwidth_mhz=20;
        /* For HT, bits 0..6 MCS and bit7 CBW are carried in HT-SIG1. */
        if(m->phy==2){m->mcs=(uint8_t)(sig&127u);m->bandwidth_mhz=(sig&128u)?40:20;m->flags|=FUN_CSI_MCS_PRESENT;}
    }else{
        m->phy=raw[1]>>6;m->mcs=raw[4]&127u;m->bandwidth_mhz=(raw[4]&128u)?40:20;
        if(m->phy==1)m->flags|=FUN_CSI_MCS_PRESENT;
        secondary=raw[10]>>4;m->channel=raw[10]&15u;stbc=(raw[7]>>4)&3u;
        if(target==FUN_CSI_ESP32)m->noise_floor=(int8_t)raw[8];
        else m->noise_floor=(int8_t)raw[target==FUN_CSI_S2?28u:20u];
        m->flags|=FUN_CSI_NOISE_PRESENT|FUN_CSI_ANTENNA_PRESENT;
        unsigned ant=target==FUN_CSI_ESP32?23u:target==FUN_CSI_S2?27u:31u;
        m->antenna=raw[ant]>>7;
        if(!m->phy && m->rate<8u)return FUN_CSI_FILTERED;
    }
    m->frequency_mhz=m->channel==14?2484u:(uint16_t)(m->channel>14?5000u+5u*m->channel:2407u+5u*m->channel);
    if(!view->state && !m->rxend_state && view->estimate_valid)m->flags|=FUN_CSI_VALID;
    else m->flags|=FUN_CSI_HARDWARE_ERROR;
    const uint8_t *f=raw+view->frame_offset;m->frame_bytes=(uint16_t)view->frame_bytes;
    if(view->frame_bytes<10)return FUN_CSI_FORMAT;
    m->frame_control[0]=f[0];m->frame_control[1]=f[1];memcpy(m->destination,f+4,6);m->flags|=FUN_CSI_DEST_PRESENT;
    if((f[0]&0xfcu)==0xd4u)m->flags|=FUN_CSI_ACK;
    if(f[1]&8u)m->flags|=FUN_CSI_RETRY;
    if(view->frame_bytes>=16){memcpy(m->source,f+10,6);m->flags|=FUN_CSI_SOURCE_PRESENT;}
    if((f[0]&12u)!=4u && view->frame_bytes>=24){
        unsigned seq=fun_csi_le16(f+22);m->frame_sequence=(uint16_t)(seq>>4);m->fragment=(uint8_t)(seq&15u);
        m->flags|=FUN_CSI_SEQUENCE_PRESENT;
        if((f[0]&0x8cu)==0x88u){unsigned q=(f[1]&3u)==3u?30u:24u;if(view->frame_bytes<q+2u)return FUN_CSI_FORMAT;m->tid=f[q]&15u;}
    }
    return target==FUN_CSI_C5 || target==FUN_CSI_C6?fun_csi_modern_parts(m,c):fun_csi_classic_parts(m,c,stbc,secondary);
}

static inline int fun_csi_ingest_native_at(fun_wifi_csi *s,const uint8_t *raw,unsigned used,unsigned first_word_invalid,uint32_t arrival_us)
{
    if(!s || !s->running)return FUN_CSI_STATE;
    fun_csi_native_view view;fun_wifi_csi_metadata meta;
    int rc=fun_csi_native_metadata(s->caps.target,&s->config,raw,used,s->epoch,first_word_invalid,&view,&meta);
    if(rc){if(rc==FUN_CSI_FORMAT){++s->stats.input;++s->stats.malformed;}else if(rc==FUN_CSI_FILTERED){++s->stats.input;++s->stats.filtered;}return rc;}
    if(s->operating_channel){
        meta.channel=s->operating_channel;meta.flags|=FUN_CSI_CHANNEL_CONFIGURED;
        meta.frequency_mhz=meta.channel==14?2484u:(uint16_t)(meta.channel>14?5000u+5u*meta.channel:2407u+5u*meta.channel);
    }
    /* Observed source-C3 failure: the unpopulated dump path delivered the
     * exact signed-seven-bit index ramp. Preserve it diagnostically, never
     * call it a measured channel merely because MPDU FCS was successful. */
    if(meta.native_bytes==128u){
        unsigned ramp=1;
        for(unsigned n=0;n<128u;++n)if(raw[view.csi_offset+n]!=(uint8_t)(n<64u?n:n+128u)){ramp=0;break;}
        if(ramp){meta.flags=(meta.flags&~FUN_CSI_VALID)|FUN_CSI_HARDWARE_ERROR|FUN_CSI_SUSPECT_PATTERN;}
    }
    if(fun_wifi_csi_correlate_ack(s,&meta,arrival_us)){++s->stats.input;++s->stats.filtered;return FUN_CSI_FILTERED;}
    return fun_wifi_csi_submit(s,&meta,raw+view.csi_offset);
}
/* Non-ACK capture helper. ACK callers must supply their TX clock domain. */
static inline int fun_csi_ingest_native(fun_wifi_csi *s,const uint8_t *raw,unsigned used,unsigned first_word_invalid)
{
    if(s && s->config.ack_capture)return FUN_CSI_INVALID;
    return fun_csi_ingest_native_at(s,raw,used,first_word_invalid,0);
}
#endif

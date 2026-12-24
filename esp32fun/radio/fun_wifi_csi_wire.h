/* SPDX-License-Identifier: MIT */
/* CSI1 little-endian records. No packed C structs or pointer serialization.
 * Header16 + metadata112 + native bytes + CRC32(header+payload). CRC is an
 * integrity check, not authentication. Multi-byte accesses are byte-safe. */
#ifndef FUN_WIFI_CSI_WIRE_H
#define FUN_WIFI_CSI_WIRE_H
#include "fun_wifi_csi.h"
#define FUN_WIFI_CSI_WIRE_META 112u
#define FUN_WIFI_CSI_WIRE_MAX (16u+FUN_WIFI_CSI_WIRE_META+FUN_WIFI_CSI_MAX_BYTES+4u)
static inline void fun_csi_wire_put16(uint8_t *p,unsigned n){p[0]=(uint8_t)n;p[1]=(uint8_t)(n>>8);}
static inline void fun_csi_wire_put32(uint8_t *p,uint32_t n){for(unsigned j=0;j<4;++j)p[j]=(uint8_t)(n>>(j*8u));}
static inline unsigned fun_csi_wire_get16(const uint8_t *p){return p[0]|((unsigned)p[1]<<8);}
static inline uint32_t fun_csi_wire_get32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static inline uint32_t fun_csi_wire_crc32(const uint8_t *p,unsigned bytes)
{
    uint32_t crc=0xffffffffu;
    for(unsigned n=0;n<bytes;++n){crc^=p[n];for(unsigned b=0;b<8;++b)crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);}
    return ~crc;
}
static inline int fun_wifi_csi_wire_encode(const fun_wifi_csi_record *r,uint8_t *out,unsigned capacity,unsigned *written)
{
    if(!r || !out || !written || !fun_wifi_csi_metadata_valid(&r->meta) || !r->meta.native_bytes ||
       r->meta.native_bytes>FUN_WIFI_CSI_MAX_BYTES || !r->meta.part_count || r->meta.part_count>3)return FUN_CSI_INVALID;
    unsigned total=16u+112u+r->meta.native_bytes+4u;if(capacity<total)return FUN_CSI_FULL;
    for(unsigned n=0;n<r->meta.part_count;++n)if(!fun_wifi_csi_part_valid(r->meta.parts+n,r->meta.native_bytes))return FUN_CSI_FORMAT;
    memset(out,0,128);memcpy(out,"CSI1",4);out[4]=1;out[5]=1;fun_csi_wire_put16(out+6,16);
    fun_csi_wire_put32(out+8,112u+r->meta.native_bytes);fun_csi_wire_put32(out+12,r->meta.sequence);
    const fun_wifi_csi_metadata *m=&r->meta;uint8_t *p=out+16;
    fun_csi_wire_put32(p,m->epoch);fun_csi_wire_put32(p+4,m->timestamp_us);fun_csi_wire_put32(p+8,m->flags);
    fun_csi_wire_put32(p+12,m->profiles);fun_csi_wire_put32(p+16,(uint32_t)m->cfo_hz);
    fun_csi_wire_put16(p+20,m->frequency_mhz);fun_csi_wire_put16(p+22,m->frame_sequence);
    fun_csi_wire_put16(p+24,m->frame_bytes);fun_csi_wire_put16(p+26,m->native_bytes);
    p[28]=(uint8_t)m->rssi;p[29]=(uint8_t)m->noise_floor;p[30]=m->target;p[31]=m->channel;
    p[32]=m->bandwidth_mhz;p[33]=m->phy;p[34]=m->rate;p[35]=m->mcs;p[36]=m->antenna;
    p[37]=m->gain;p[38]=m->scale;p[39]=m->rx_state;p[40]=m->rxend_state;p[41]=m->part_count;
    memcpy(p+42,m->frame_control,2);p[44]=m->tid;p[45]=m->fragment;
    memcpy(p+46,m->source,6);memcpy(p+52,m->destination,6);
    fun_csi_wire_put16(p+94,m->trigger_sequence);
    fun_csi_wire_put32(p+96,m->phy_sig1);fun_csi_wire_put16(p+100,m->phy_sig2);p[102]=m->he_stbc_selection;
    for(unsigned n=0;n<m->part_count;++n){const fun_wifi_csi_part *s=m->parts+n;uint8_t *v=p+58u+n*12u;
        fun_csi_wire_put16(v,s->offset);fun_csi_wire_put16(v+2,s->bytes);fun_csi_wire_put16(v+4,s->tones);
        fun_csi_wire_put16(v+6,(unsigned)(uint16_t)s->first_subcarrier);
        v[8]=s->profile;v[9]=s->stream;v[10]=s->format;v[11]=s->layout;
    }
    memcpy(p+112,r->native,m->native_bytes);fun_csi_wire_put32(out+total-4,fun_csi_wire_crc32(out,total-4));
    *written=total;return 0;
}
static inline int fun_wifi_csi_wire_decode(const uint8_t *raw,unsigned bytes,fun_wifi_csi_record *out)
{
    if(!raw || !out || bytes<132u || bytes>FUN_WIFI_CSI_WIRE_MAX || memcmp(raw,"CSI1",4) ||
       raw[4]!=1 || raw[5]!=1 || fun_csi_wire_get16(raw+6)!=16 ||
       fun_csi_wire_get32(raw+8)!=bytes-20u ||
       fun_csi_wire_get32(raw+bytes-4u)!=fun_csi_wire_crc32(raw,bytes-4u))return FUN_CSI_FORMAT;
    const uint8_t *p=raw+16;unsigned native=fun_csi_wire_get16(p+26),parts=p[41];
    if(!native || native>FUN_WIFI_CSI_MAX_BYTES || native+132u!=bytes || !parts || parts>3)return FUN_CSI_FORMAT;
    /* Parse to a local metadata value; leave caller output unchanged on error. */
    fun_wifi_csi_metadata m;memset(&m,0,sizeof(m));m.version=1;m.sequence=fun_csi_wire_get32(raw+12);
    m.epoch=fun_csi_wire_get32(p);m.timestamp_us=fun_csi_wire_get32(p+4);m.flags=fun_csi_wire_get32(p+8);
    m.profiles=fun_csi_wire_get32(p+12);m.cfo_hz=(int32_t)fun_csi_wire_get32(p+16);
    m.frequency_mhz=(uint16_t)fun_csi_wire_get16(p+20);m.frame_sequence=(uint16_t)fun_csi_wire_get16(p+22);
    m.frame_bytes=(uint16_t)fun_csi_wire_get16(p+24);m.native_bytes=(uint16_t)native;
    m.rssi=(int8_t)p[28];m.noise_floor=(int8_t)p[29];m.target=p[30];m.channel=p[31];m.bandwidth_mhz=p[32];
    m.phy=p[33];m.rate=p[34];m.mcs=p[35];m.antenna=p[36];m.gain=p[37];m.scale=p[38];m.rx_state=p[39];
    m.rxend_state=p[40];m.part_count=(uint8_t)parts;memcpy(m.frame_control,p+42,2);m.tid=p[44];m.fragment=p[45];
    memcpy(m.source,p+46,6);memcpy(m.destination,p+52,6);
    m.trigger_sequence=(uint16_t)fun_csi_wire_get16(p+94);
    m.phy_sig1=fun_csi_wire_get32(p+96);m.phy_sig2=(uint16_t)fun_csi_wire_get16(p+100);m.he_stbc_selection=p[102];
    for(unsigned j=103;j<112;++j)if(p[j])return FUN_CSI_FORMAT;
    uint32_t profiles=0;
    for(unsigned n=0;n<parts;++n){const uint8_t *v=p+58u+n*12u;fun_wifi_csi_part *s=m.parts+n;
        *s=(fun_wifi_csi_part){(uint16_t)fun_csi_wire_get16(v),(uint16_t)fun_csi_wire_get16(v+2),
            (uint16_t)fun_csi_wire_get16(v+4),(int16_t)fun_csi_wire_get16(v+6),v[8],v[9],v[10],v[11]};
        if(!fun_wifi_csi_part_valid(s,native))return FUN_CSI_FORMAT;
        for(unsigned j=0;j<n;++j)if(s->offset<m.parts[j].offset+m.parts[j].bytes && m.parts[j].offset<s->offset+s->bytes)return FUN_CSI_FORMAT;
        profiles|=s->profile;
    }
    if(profiles!=m.profiles || !fun_wifi_csi_metadata_valid(&m))return FUN_CSI_FORMAT;
    out->meta=m;memcpy(out->native,p+112,native);return 0;
}
#endif

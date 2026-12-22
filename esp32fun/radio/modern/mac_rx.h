/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Source adaptation of production C5 libpp MAC/DMA register semantics.
 * Full input hashes and adapted functions: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 * No archive, ROM MAC controller or captured machine code is linked/called.
 * Production-reference behavior; physical C5/ECO2 MAC acceptance is pending.
 */
#ifndef FUN_MODERN_C5_MAC_RX_H
#define FUN_MODERN_C5_MAC_RX_H
#include "mac_dma.h"
typedef struct { const uint8_t *frame; unsigned length,status_offset; int8_t rssi; } fun_c5_mac_mpdu;
/* Independently bounds-check native get_sublen_offset and ProcessRxSucData.
 * Single-MPDU view only. Length is raw native MPDU length; FCS preservation
 * needs OTA validation. Nonzero status is rejected; aggregation delivery and
 * fragmented descriptor chains are outside this single-buffer view. */
static inline int fun_c5_mac_mpdu_view(const uint8_t *buffer,unsigned used,uint32_t filter_misc,
    fun_c5_mac_mpdu *out)
{
    if(!buffer||!out||used<64u)return FUN_C5_MAC_INVALID;
    unsigned offset=56u;
    if(buffer[43]&128u){
        unsigned sigb=(buffer[43]&127u)+((buffer[42]>>5)!=0u);
        offset+=(sigb+3u)&~3u;
    }
    if(filter_misc&0x800000u){
        unsigned csi=((buffer[39]&3u)<<8)|buffer[38];
        if((buffer[39]&4u)||csi)offset+=(csi+3u)&0x7fcu;
    }
    if(offset>used||used-offset<8u)return FUN_C5_MAC_INVALID;
    unsigned length=((unsigned)buffer[offset]|((unsigned)buffer[offset+1]<<8))&0x3fffu;
    if(buffer[offset+4]||!length||length>used-offset-8u)return FUN_C5_MAC_INVALID;
    out->frame=buffer+offset+8u;out->length=length;out->status_offset=offset;
    out->rssi=(int8_t)buffer[0];return 0;
}

#define FUN_C5_MAC_RX_INTEGRITY (-4)
enum fun_c5_mac_fcs_mode { FUN_C5_MAC_FCS_STRIPPED=0,FUN_C5_MAC_FCS_PRESERVED=1 };
typedef struct {
    fun_c5_mac_mpdu mpdu;
    unsigned air_length;
    uint8_t native_status,fcs_present,fcs_verified;
} fun_c5_mac_receive_packet;
/* IEEE802.11 reflected CRC32, original source arithmetic. Caller includes
 * actual on-air FCS only in PRESERVED mode, never invented padding bytes. */
static inline uint32_t fun_c5_mac_frame_crc32(const uint8_t *bytes,unsigned length)
{
    uint32_t crc=0xffffffffu;
    for(unsigned i=0;i<length;++i){crc^=bytes[i];for(unsigned bit=0;bit<8u;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));}
    return ~crc;
}
/* This is the delivery API; mpdu_view above remains a raw diagnostic view.
 * Native ppRxProtoProc subtracts4 from per-MPDU air length. Caller must select
 * the actual qualified DMA FCS policy explicitly; no heuristic mode guessing.
 * Returns1 for native-status0 unprotected frames,2 for a bounded protected
 * CCMP candidate (even when native status0). Return2 is UNTRUSTED until source
 * CCMP verifies MIC/replay and decrypts. Other native errors are rejected.
 * No return path treats CRC or a zero hardware status as CCMP authentication. */
static inline int fun_c5_mac_receive_view(const uint8_t *buffer,unsigned used,uint32_t filter_misc,
    enum fun_c5_mac_fcs_mode fcs,fun_c5_mac_receive_packet *out)
{
    if(!buffer||!out||used<64u||(fcs!=FUN_C5_MAC_FCS_STRIPPED&&fcs!=FUN_C5_MAC_FCS_PRESERVED))return FUN_C5_MAC_INVALID;
    unsigned offset=56u;
    if(buffer[43]&128u){unsigned sigb=(buffer[43]&127u)+((buffer[42]>>5)!=0u);offset+=(sigb+3u)&~3u;}
    if(filter_misc&0x800000u){unsigned csi=((buffer[39]&3u)<<8)|buffer[38];if((buffer[39]&4u)||csi)offset+=(csi+3u)&0x7fcu;}
    if(offset>used||used-offset<8u)return FUN_C5_MAC_INVALID;
    unsigned air=((unsigned)buffer[offset]|((unsigned)buffer[offset+1]<<8))&0x3fffu;
    if(air<14u)return FUN_C5_MAC_INVALID;
    unsigned body=air-4u,stored=fcs==FUN_C5_MAC_FCS_PRESERVED?air:body;
    if(used-offset-8u!=((stored+3u)&~3u))return FUN_C5_MAC_INVALID;
    const uint8_t *frame=buffer+offset+8u;uint8_t status=buffer[offset+4];
    if(fcs==FUN_C5_MAC_FCS_PRESERVED){
        uint32_t actual=(uint32_t)frame[body]|((uint32_t)frame[body+1u]<<8)|
            ((uint32_t)frame[body+2u]<<16)|((uint32_t)frame[body+3u]<<24);
        if(fun_c5_mac_frame_crc32(frame,body)!=actual)return FUN_C5_MAC_RX_INTEGRITY;
    }
    int candidate=0;
    if(frame[1]&0x40u){
        if((frame[0]&12u)!=8u||body<24u||(frame[1]&4u))return FUN_C5_MAC_RX_INTEGRITY;
        unsigned header=24u;if((frame[1]&3u)==3u)header+=6u;
        if(frame[0]&0x80u){header+=2u;if(frame[1]&0x80u)header+=4u;}
        if(body<header+16u||(frame[22]&15u)||frame[header+2u]||(frame[header+3u]&63u)!=32u)return FUN_C5_MAC_RX_INTEGRITY;
        candidate=1;
    }else if(status)return FUN_C5_MAC_RX_INTEGRITY;
    fun_c5_mac_receive_packet packet={
        {frame,body,offset,(int8_t)buffer[0]},air,status,
        (uint8_t)(fcs==FUN_C5_MAC_FCS_PRESERVED),(uint8_t)(fcs==FUN_C5_MAC_FCS_PRESERVED)
    };
    *out=packet;return candidate?2:1;
}
#endif

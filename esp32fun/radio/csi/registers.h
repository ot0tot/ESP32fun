/* SPDX-License-Identifier: Apache-2.0 */
/* Files in this repository are Copyright (C) 2015-2016 Espressif Systems.
 * Files in this repository are Copyright (C) 2015-2021 Espressif Systems.
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 * Source reconstruction of CSI configuration operations from the separately
 * pinned SDK/ROM references in docs/radio-sources.json. No native routine is called.
 * Complete license: ../../../licenses/Apache-2.0.txt (repository licenses/).
 * Register behavior is model/build checked; RF qualification is separate. */
#ifndef FUN_RADIO_CSI_REGISTERS_H
#define FUN_RADIO_CSI_REGISTERS_H
#include "../fun_wifi_csi.h"

typedef struct { uint32_t address,mask,value,before; } fun_csi_write;
typedef struct {
    uint32_t (*read)(void *,uint32_t);
    void (*write)(void *,uint32_t,uint32_t);
    void *io;
    fun_csi_write regs[10];
    unsigned target,count;
    uint8_t owned;
} fun_csi_hardware;

static inline int fun_csi_plan_add(fun_csi_hardware *h,uint32_t address,uint32_t mask,uint32_t value)
{
    if(h->count>=10 || (value&~mask))return FUN_CSI_INVALID;
    h->regs[h->count++]=(fun_csi_write){address,mask,value,0};return 0;
}

/* Build the complete owned-bit transaction without touching hardware. */
static inline int fun_csi_register_plan(fun_csi_hardware *h,const fun_wifi_csi_config *c)
{
    if(!h || h->owned)return FUN_CSI_BUSY;
    h->count=0;
    fun_wifi_csi_caps caps;int rc=fun_wifi_csi_target_caps(h->target,&caps);if(rc)return rc;
    rc=fun_wifi_csi_config_valid(&caps,c);if(rc)return rc;
    uint32_t mac=0,ack=0,phy=0;
    switch(h->target){
        case FUN_CSI_ESP32:mac=0x3ff7309cu;ack=0x3ff730f8u;phy=0x3ff5cd0cu;break;
        case FUN_CSI_S2:mac=0x600330a4u;ack=0x60033108u;phy=0x6001cd0cu;break;
        case FUN_CSI_S3:case FUN_CSI_C3:mac=0x6003309cu;ack=0x60033100u;phy=0x6001cd0cu;break;
        case FUN_CSI_C5:mac=0x600a4098u;ack=0x600a40fcu;phy=0x600a790cu;break;
        case FUN_CSI_C6:mac=0x600a4098u;ack=0x600a40f8u;phy=0x600a790cu;break;
        default:return FUN_CSI_UNSUPPORTED;
    }
    /* Save enable first so reverse restoration restores it last. Disable
     * during configuration even if an earlier session left CSI enabled. */
    uint32_t mac_mask=h->target==FUN_CSI_S2?0x00e00000u:0x00800000u;
    (void)fun_csi_plan_add(h,mac,mac_mask,0);
    if(h->target==FUN_CSI_C5 || h->target==FUN_CSI_C6){
        unsigned p=c->profiles;
        uint32_t filter=((p&FUN_CSI_LLTF)?4u:0u)|((p&FUN_CSI_HT)?(8u|(c->bandwidth_mhz==40?16u:0u)):0u)|
            ((p&FUN_CSI_HE_SU)?32u:0u)|((p&FUN_CSI_HE_MU)?64u:0u)|
            ((p&FUN_CSI_HE_DCM)?2u:0u)|((p&FUN_CSI_HE_BF)?1u:0u);
        uint32_t mask=0x27fu;
        if(h->target==FUN_CSI_C5){
            mask=0x2e7fu;
            if(p&FUN_CSI_VHT)filter|=0x800u;
            /* force LLTF when it is the selected training field; otherwise
             * HT/VHT/HE estimates are delivered in the same DMA extension. */
            if(!(p&(FUN_CSI_HT|FUN_CSI_VHT|FUN_CSI_HE_SU|FUN_CSI_HE_MU|FUN_CSI_HE_DCM|FUN_CSI_HE_BF)))filter&=~0x2000u;
            else filter|=0x2000u;
            filter|=(uint32_t)c->he_stbc<<9;
        }else if(c->he_stbc!=2u)filter|=0x200u;
        (void)fun_csi_plan_add(h,h->target==FUN_CSI_C5?0x600a411cu:0x600a4118u,mask,filter);
        /* C5 0x600a790cu currently encodes only 1 scale bit (bit 3) without
         * overlapping 0x10u (bit 4). Reject >1 instead of silently truncating. */
        if(h->target==FUN_CSI_C5 && c->scale>1u){h->count=0;return FUN_CSI_UNSUPPORTED;}
        uint32_t control=((uint32_t)(c->scale&1u)<<3)|0x10u;
        uint32_t pmask=0xfcu;
        if(h->target==FUN_CSI_C5){
            pmask|=0x3000u;
            if(p!=(unsigned)FUN_CSI_LLTF)control|=0x2000u;
            if(c->lltf_bits==8)control|=0x1000u;
        }
        /* C6 ic_csi_set_config does not call phy_chan_dump_cfg: the shared
         * ROM function alone does not establish a CSI configuration path.
         * Native SDK baseline 0x51c must remain intact. Its full-bin LLTF
         * shape is independently observed in the SDK callback. */
        if(h->target==FUN_CSI_C5)(void)fun_csi_plan_add(h,phy,pmask,control);
    }else{
        uint32_t dump=(c->manual_scale?8u:0u)|((uint32_t)c->scale<<4)|
            ((c->profiles&FUN_CSI_LLTF)?2u:0u)|((c->profiles&FUN_CSI_HT)?1u:0u)|
            ((c->profiles&FUN_CSI_STBC_HT)?4u:0u);
        uint32_t dump_mask=0xffu;
        /* C3's source PHY baseline leaves both dump selector bits set. Bit11
         * produces the unpopulated index ramp; clearing it alone leaves the
         * first seven LLTF tones corrupted. Clearing bits10/11 matches the
         * independent SDK register value and LLTF amplitude shape. Own and
         * restore both bits without assigning unverified field names.
         * See the December 2 matched SDK/clear-both controls in STATUS.md. */
        uint32_t selector_mask=0xc00u;
        if(h->target==FUN_CSI_C3)dump_mask|=selector_mask;
        (void)fun_csi_plan_add(h,phy,dump_mask,dump);
        if(h->target==FUN_CSI_ESP32){
            (void)fun_csi_plan_add(h,0x3ff5cc0cu,0x600000u,c->channel_filter?0:0x600000u);
            if(!c->channel_filter){(void)fun_csi_plan_add(h,phy-8u,7u,0);(void)fun_csi_plan_add(h,phy-4u,7u,0);}
        }else{
            uint32_t fm=c->channel_filter?0x10000000u:0x10000007u;
            (void)fun_csi_plan_add(h,phy-8u,fm,c->channel_filter?0:0x10000000u);
            (void)fun_csi_plan_add(h,phy-4u,fm,c->channel_filter?0:0x10000000u);
        }
        (void)fun_csi_plan_add(h,(phy&~0xfffu)+0x74u,0x2000u,c->merge?0:0x2000u);
    }
    (void)fun_csi_plan_add(h,ack,0x20000000u,c->ack_capture?0x20000000u:0);
    (void)fun_csi_plan_add(h,ack+4u,0x20000000u,c->ack_capture?0x20000000u:0);
    return 0;
}

static inline int fun_csi_mask_write(fun_csi_hardware *h,const fun_csi_write *r,uint32_t bits)
{
    uint32_t before=h->read(h->io,r->address);
    h->write(h->io,r->address,(before&~r->mask)|(bits&r->mask));
    return ((h->read(h->io,r->address)^bits)&r->mask)?FUN_CSI_IO:0;
}
static inline int fun_csi_hw_enable(void *context,int enabled)
{
    fun_csi_hardware *h=(fun_csi_hardware *)context;
    if(!h || !h->read || !h->write || !h->count)return FUN_CSI_STATE;
    if(enabled){
        if(!h->owned)return FUN_CSI_STATE;
        uint32_t bits=h->target==FUN_CSI_S2?0xc00000u:0x800000u;
        return fun_csi_mask_write(h,h->regs,bits);
    }
    if(!h->owned)return 0;
    /* Quiesce extraction before restoring PHY/MAC filters. Keep ownership on
     * any failed readback, allowing explicit retry without false cleanup. */
    int result=fun_csi_mask_write(h,h->regs,0);
    for(unsigned n=h->count;n>1;--n)if(fun_csi_mask_write(h,h->regs+n-1,h->regs[n-1].before))result=FUN_CSI_IO;
    if(fun_csi_mask_write(h,h->regs,h->regs[0].before))result=FUN_CSI_IO;
    if(!result)h->owned=0;
    return result;
}
static inline int fun_csi_hw_configure(void *context,const fun_wifi_csi_config *config)
{
    fun_csi_hardware *h=(fun_csi_hardware *)context;
    if(!h || !h->read || !h->write)return FUN_CSI_INVALID;
    int result=fun_csi_register_plan(h,config);if(result)return result;
    for(unsigned n=0;n<h->count;++n)h->regs[n].before=h->read(h->io,h->regs[n].address)&h->regs[n].mask;
    h->owned=1;
    for(unsigned n=0;n<h->count;++n)if(fun_csi_mask_write(h,h->regs+n,h->regs[n].value))return FUN_CSI_IO;
    return 0;
}
#endif

/* SPDX-License-Identifier: MIT */
#include "fun_boot_image.h"
#define CONFIGURED UINT32_C(0x424f4f31)
static const uint8_t magic[8]={'E','S','P','3','2','A','B','1'};
static uint32_t u32(const uint8_t *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t u64(const uint8_t *p){return (uint64_t)u32(p)|(uint64_t)u32(p+4)<<32;}
static int equal(const uint8_t *a,const uint8_t *b,unsigned bytes)
{unsigned different=0;for(unsigned i=0;i<bytes;++i)different|=a[i]^b[i];return !different;}
static int zero(const uint8_t *a,unsigned bytes)
{unsigned v=0;for(unsigned i=0;i<bytes;++i)v|=a[i];return !v;}
static int span(uint32_t address,uint32_t bytes)
{return bytes && bytes<=UINT32_MAX-address;}
static int overlap(uint32_t a,uint32_t na,uint32_t b,uint32_t nb)
{return (uint64_t)a+na>b && (uint64_t)b+nb>a;}
static int separate(const void *p,size_t bytes,const void *q,size_t count)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    if(!p || !q || bytes>UINTPTR_MAX-a || count>UINTPTR_MAX-b)return 0;
    return a+bytes<=b || b+count<=a;
}
int fun_boot_image_init(fun_boot_image *b)
{
    if(!b)return FUN_RUNTIME_INVALID;
    if(b->configured || b->busy)return FUN_RUNTIME_BUSY;
    *b=(fun_boot_image){.configured=CONFIGURED};return 0;
}
void fun_boot_image_key_id(const uint8_t public_key[32],uint8_t id[16])
{
    uint8_t hash[64];crypto_sha512(hash,public_key,32);
    for(unsigned i=0;i<16;++i)id[i]=hash[i];
}
static int policy_valid(fun_boot_image *b,const fun_boot_image_policy *p)
{
    if(!p || !separate(b,sizeof(*b),p,sizeof(*p)) || !p->regions || !p->excluded || !p->keys ||
       !p->region_count || p->region_count>4 || !p->excluded_count || p->excluded_count>8 ||
       !p->key_count || p->key_count>4 || p->chip_id>65535u || zero(p->memory_id,16) ||
       !p->minimum_version || p->maximum_version<p->minimum_version ||
       p->trial_group>1 || p->trial_input_hz<20000000u || p->trial_input_hz>80000000u ||
       p->trial_input_hz%1000000u || p->trial_timeout_us<1000u || p->trial_timeout_us>60000000u ||
       p->max_image_bytes<=FUN_BOOT_HEADER_BYTES || p->max_image_bytes>UINT32_C(0x1000000))return FUN_RUNTIME_INVALID;
    if(!separate(b,sizeof(*b),p->regions,p->region_count*sizeof(*p->regions)) ||
       !separate(b,sizeof(*b),p->excluded,p->excluded_count*sizeof(*p->excluded)) ||
       !separate(b,sizeof(*b),p->keys,p->key_count*sizeof(*p->keys)))return FUN_RUNTIME_INVALID;
    for(unsigned i=0;i<p->excluded_count;++i)
        if(!span(p->excluded[i].physical,p->excluded[i].bytes))return FUN_RUNTIME_INVALID;
    for(unsigned i=0;i<p->region_count;++i){
        const fun_boot_region *r=p->regions+i;
        if(!span(r->address,r->bytes) || !span(r->physical,r->bytes) ||
           ((r->address|r->physical|r->bytes)&3u) ||
           (r->flags!=FUN_BOOT_EXECUTE && r->flags!=FUN_BOOT_DATA))return FUN_RUNTIME_INVALID;
        for(unsigned j=0;j<i;++j)if(overlap(r->address,r->bytes,p->regions[j].address,p->regions[j].bytes))
            return FUN_RUNTIME_INVALID;
        for(unsigned j=0;j<p->excluded_count;++j)
            if(overlap(r->physical,r->bytes,p->excluded[j].physical,p->excluded[j].bytes))return FUN_RUNTIME_INVALID;
    }
    for(unsigned i=0;i<p->key_count;++i)for(unsigned j=0;j<i;++j)
        if(equal(p->keys[i].id,p->keys[j].id,16))return FUN_RUNTIME_INVALID;
    return 0;
}
static int canonical_point(const uint8_t point[32])
{
    /* Compressed Edwards y must be below 2^255-19. Public wire encodings only. */
    for(unsigned n=32;n;){
        unsigned i=--n,v=point[i]&(i==31 ? 127u:255u),limit=i==31 ? 127u:i==0 ? 237u:255u;
        if(v!=limit)return v<limit;
    }
    return 0;
}
static int key_valid(const fun_boot_key *key)
{
    uint8_t id[16],identity[64]={1},one[32]={1};
    fun_boot_image_key_id(key->public_key,id);
    if(!equal(id,key->id,16) || !canonical_point(key->public_key))return 0;
    /* With R=identity, S=0 and h=1, the cofactored verification equation holds
     * exactly for a point of order dividing eight. Never trust such a key.
     * An invalid curve encoding is subsequently rejected by signature verify. */
    return crypto_eddsa_check_equation(identity,key->public_key,one)!=0;
}
static int read_chunk(fun_boot_image *b,const fun_boot_reader *r,uint32_t offset,void *data,uint32_t length,uint32_t *budget)
{
    (void)b;
    if(!*budget)return FUN_RUNTIME_TIMEOUT;
    uint32_t before=--*budget;
    int result=r->read(r->context,offset,data,length,budget);
    if(*budget>before){*budget=0;return FUN_RUNTIME_STATE;}
    return result<0 ? result:result ? FUN_BOOT_IO:0;
}
static int segment_physical(const fun_boot_image_policy *p,const fun_boot_segment *s,uint32_t *physical)
{
    unsigned found=0;
    for(unsigned i=0;i<p->region_count;++i){
        const fun_boot_region *r=p->regions+i;
        if(r->flags==s->flags && s->address>=r->address && s->bytes<=r->bytes && s->address-r->address<=r->bytes-s->bytes){
            *physical=r->physical+(s->address-r->address);++found;
        }
    }
    return found==1 ? 0:FUN_BOOT_RANGE;
}
static int structure(fun_boot_image *b,uint32_t bytes,const fun_boot_image_policy *p)
{
    const uint8_t *h=b->header;
    if(!equal(h,magic,8) || u32(h+8)!=1 || u32(h+12)!=FUN_BOOT_HEADER_BYTES || u32(h+16)!=p->chip_id ||
       !u32(h+20) || u32(h+20)>FUN_BOOT_MAX_SEGMENTS || u32(h+24)!=bytes || u32(h+44) ||
       !equal(h+48,p->memory_id,16) || !zero(h+144,16) || !zero(h+432,16) ||
       u32(h+416)!=p->trial_group || u32(h+420)!=p->trial_input_hz ||
       u32(h+424)!=p->trial_timeout_us || u32(h+428)!=1 ||
       u32(h+40)!=bytes-FUN_BOOT_HEADER_BYTES)return FUN_BOOT_FORMAT;
    b->info.entry=u32(h+28);b->info.version=u64(h+32);b->info.payload_bytes=u32(h+40);b->info.segment_count=u32(h+20);
    b->info.loaded=0;
    if(b->info.version<p->minimum_version || b->info.version>p->maximum_version)return FUN_BOOT_VERSION;
    if(b->info.entry&3u)return FUN_BOOT_RANGE;
    uint32_t cursor=0,physical[FUN_BOOT_MAX_SEGMENTS];unsigned entry_found=0;
    for(unsigned i=0;i<FUN_BOOT_MAX_SEGMENTS;++i){
        const uint8_t *d=h+160+16*i;
        if(i>=b->info.segment_count){if(!zero(d,16))return FUN_BOOT_FORMAT;continue;}
        fun_boot_segment *s=b->info.segments+i;
        *s=(fun_boot_segment){u32(d),u32(d+4),u32(d+8),u32(d+12)};
        if(!span(s->address,s->bytes) || ((s->address|s->bytes|s->offset)&3u) ||
           s->offset!=cursor || s->bytes>b->info.payload_bytes-cursor ||
           (s->flags!=FUN_BOOT_EXECUTE && s->flags!=FUN_BOOT_DATA))return FUN_BOOT_RANGE;
        if(segment_physical(p,s,physical+i))return FUN_BOOT_RANGE;
        for(unsigned j=0;j<i;++j)
            if(overlap(physical[i],s->bytes,physical[j],b->info.segments[j].bytes))return FUN_BOOT_RANGE;
        if(s->flags==FUN_BOOT_EXECUTE && b->info.entry>=s->address && b->info.entry-s->address<s->bytes)++entry_found;
        cursor+=s->bytes;
    }
    return cursor==b->info.payload_bytes && entry_found==1 ? 0:FUN_BOOT_RANGE;
}
static int verify_locked(fun_boot_image *b,const fun_boot_reader *r,uint32_t bytes,const fun_boot_image_policy *p,uint32_t *budget)
{
    b->valid=0;
    int result=policy_valid(b,p);if(result)return result;
    if(bytes<=FUN_BOOT_HEADER_BYTES || bytes>p->max_image_bytes)return FUN_BOOT_RANGE;
    for(uint32_t at=0;at<FUN_BOOT_HEADER_BYTES;at+=FUN_BOOT_IO_BYTES){
        result=read_chunk(b,r,at,b->header+at,FUN_BOOT_IO_BYTES,budget);if(result)return result;
    }
    result=structure(b,bytes,p);if(result)return result;
    const fun_boot_key *key=0;
    for(unsigned i=0;i<p->key_count;++i)if(equal(p->keys[i].id,b->header+64,16))key=p->keys+i;
    if(!key || !key_valid(key) || !canonical_point(b->header+448) ||
       crypto_ed25519_check(b->header+448,key->public_key,b->header,FUN_BOOT_SIGNED_BYTES))return FUN_BOOT_AUTH;
    crypto_sha512_init(&b->hash);
    uint32_t at=0;
    while(at<b->info.payload_bytes){
        uint32_t n=b->info.payload_bytes-at;if(n>FUN_BOOT_IO_BYTES)n=FUN_BOOT_IO_BYTES;
        result=read_chunk(b,r,FUN_BOOT_HEADER_BYTES+at,b->io,n,budget);if(result)return result;
        crypto_sha512_update(&b->hash,b->io,n);at+=n;
    }
    uint8_t digest[64];crypto_sha512_final(&b->hash,digest);
    if(!equal(digest,b->header+80,64))return FUN_BOOT_DIGEST;
    for(unsigned i=0;i<64;++i)b->info.digest[i]=digest[i];
    for(unsigned i=0;i<16;++i)b->info.key_id[i]=key->id[i];
    b->valid=1;return 0;
}
static int enter(fun_boot_image *b,const fun_boot_reader *r,const fun_boot_image_policy *p,uint32_t *budget)
{
    if(!b || b->configured!=CONFIGURED || !r || !r->read || !r->in_isr || !budget ||
       !separate(b,sizeof(*b),r,sizeof(*r)) || !separate(b,sizeof(*b),budget,sizeof(*budget)) ||
       !p || !separate(b,sizeof(*b),p,sizeof(*p)))return FUN_RUNTIME_INVALID;
    if(r->in_isr(r->context))return FUN_RUNTIME_STATE;
    if(b->busy)return FUN_RUNTIME_BUSY;
    b->busy=1;return 0;
}
int fun_boot_image_verify(fun_boot_image *b,const fun_boot_reader *r,uint32_t bytes,const fun_boot_image_policy *p,uint32_t *budget)
{
    int result=enter(b,r,p,budget);if(result)return result;
    result=verify_locked(b,r,bytes,p,budget);b->busy=0;return result;
}
int fun_boot_image_load(fun_boot_image *b,const fun_boot_reader *r,uint32_t bytes,const fun_boot_image_policy *p,
                        const fun_boot_writer *w,uint32_t *budget)
{
    if(!w || !w->write || (b && !separate(b,sizeof(*b),w,sizeof(*w))))return FUN_RUNTIME_INVALID;
    int result=enter(b,r,p,budget);if(result)return result;
    result=verify_locked(b,r,bytes,p,budget);
    if(!result){
        b->valid=0;crypto_sha512_init(&b->hash);
        for(unsigned i=0;!result && i<b->info.segment_count;++i){
            const fun_boot_segment *s=b->info.segments+i;
            for(uint32_t at=0;!result && at<s->bytes;){
                uint32_t n=s->bytes-at;if(n>FUN_BOOT_IO_BYTES)n=FUN_BOOT_IO_BYTES;
                result=read_chunk(b,r,FUN_BOOT_HEADER_BYTES+s->offset+at,b->io,n,budget);
                if(!result){
                    crypto_sha512_update(&b->hash,b->io,n);
                    if(!*budget){result=FUN_RUNTIME_TIMEOUT;break;}
                    uint32_t before=--*budget;
                    result=w->write(w->context,s->address+at,b->io,n,budget);
                    if(*budget>before){*budget=0;result=FUN_RUNTIME_STATE;}
                    else if(result>0)result=FUN_BOOT_IO;
                }
                at+=n;
            }
        }
        if(!result){
            uint8_t digest[64];crypto_sha512_final(&b->hash,digest);
            if(!equal(digest,b->info.digest,64))result=FUN_BOOT_DIGEST;
            else {b->valid=1;b->info.loaded=1;}
        }
    }
    b->busy=0;return result;
}
const fun_boot_image_info *fun_boot_image_get_info(const fun_boot_image *b)
{return b && b->configured==CONFIGURED && !b->busy && b->valid ? &b->info:0;}

/* SPDX-License-Identifier: MIT */
#include "fun_boot_metadata.h"
#define CONFIGURED UINT32_C(0x424d5431)
#define COMMITTED UINT32_C(0x54494d43)
#define RAW(m) ((uint8_t *)(m)->raw_words)
#define BEST(m) ((uint8_t *)(m)->best_words)
#define CMP(m) ((uint8_t *)(m)->compare_words)
static const uint8_t magic[8]={'E','S','P','B','O','O','T','1'};
static uint32_t u32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t u64(const uint8_t *p){return (uint64_t)u32(p)|(uint64_t)u32(p+4)<<32;}
static void p32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(n>>(8*i));}
static void p64(uint8_t *p,uint64_t n){p32(p,(uint32_t)n);p32(p+4,(uint32_t)(n>>32));}
static int equal(const uint8_t *a,const uint8_t *b,unsigned n)
{unsigned v=0;for(unsigned i=0;i<n;++i)v|=a[i]^b[i];return !v;}
static int fill(const uint8_t *p,unsigned n,uint8_t byte)
{unsigned v=0;for(unsigned i=0;i<n;++i)v|=p[i]^byte;return !v;}
static int separate(const void *p,size_t n,const void *q,size_t k)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return p && q && n<=UINTPTR_MAX-a && k<=UINTPTR_MAX-b && (a+n<=b || b+k<=a);
}
static uint32_t crc32(const uint8_t *p,unsigned bytes)
{
    uint32_t crc=UINT32_MAX;
    for(unsigned i=0;i<bytes;++i){crc^=p[i];for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));}
    return ~crc;
}
static int state_valid(const fun_boot_metadata *m,const fun_boot_state *s)
{
    if(s->phase<FUN_BOOT_CONFIRMED || s->phase>FUN_BOOT_INVALID || !s->limit || s->limit>8 || s->attempts>s->limit ||
       (s->confirmed>1 && s->confirmed!=FUN_BOOT_SLOT_NONE) || (s->candidate>1 && s->candidate!=FUN_BOOT_SLOT_NONE))return 0;
    for(unsigned i=0;i<2;++i){
        const fun_boot_slot *slot=s->slots+i;
        if(!slot->bytes){if(slot->version || !fill(slot->header_id,64,0))return 0;}
        else if(slot->bytes<=512 || slot->bytes>m->slot_bytes || (slot->bytes&3u) || !slot->version || fill(slot->header_id,64,0))return 0;
    }
    if(s->confirmed!=FUN_BOOT_SLOT_NONE && !s->slots[s->confirmed].bytes)return 0;
    if(s->phase==FUN_BOOT_CONFIRMED)return s->confirmed!=FUN_BOOT_SLOT_NONE && s->candidate==FUN_BOOT_SLOT_NONE && !s->attempts;
    if(s->candidate>1 || s->candidate==s->confirmed || !s->slots[s->candidate].bytes)return 0;
    if(s->phase==FUN_BOOT_PENDING && s->attempts)return 0;
    if(s->phase==FUN_BOOT_TRIAL && !s->attempts)return 0;
    return 1;
}
static int enter(fun_boot_metadata *m,uint32_t *budget)
{
    if(!m || m->configured!=CONFIGURED || !budget || !separate(m,sizeof(*m),budget,sizeof(*budget)))return FUN_RUNTIME_INVALID;
    if(m->busy)return FUN_RUNTIME_BUSY;
    if(m->io.in_isr(m->io.context))return FUN_RUNTIME_STATE;
    m->busy=1;return 0;
}
static int leave(fun_boot_metadata *m,int result){m->busy=0;return result;}
static int before(uint32_t *budget,uint32_t *saved)
{if(!*budget)return FUN_RUNTIME_TIMEOUT;*saved=--*budget;return 0;}
static int after(fun_boot_metadata *m,int result,uint32_t saved,uint32_t *budget)
{
    if(*budget>saved){*budget=0;result=FUN_RUNTIME_STATE;}
    if(result){m->needs_scan=1;m->ready=0;return result<0 ? result:FUN_BOOT_META_IO;}return 0;
}
static int sync_io(fun_boot_metadata *m,uint32_t *budget)
{
    uint32_t saved;int r=before(budget,&saved);if(r)return after(m,r,0,budget);
    r=m->io.sync(m->io.context,budget);return after(m,r,saved,budget);
}
static int read_record(fun_boot_metadata *m,uint32_t offset,uint8_t *out,uint32_t *budget)
{
    for(unsigned at=0;at<256;at+=64){
        uint32_t saved;int r=before(budget,&saved);if(r)return after(m,r,0,budget);
        r=m->io.read(m->io.context,offset+at,out+at,64,budget);r=after(m,r,saved,budget);if(r)return r;
    }
    return 0;
}
static int program(fun_boot_metadata *m,uint32_t offset,const uint8_t *p,uint32_t bytes,uint32_t *budget)
{
    uint32_t saved;int r=before(budget,&saved);if(r)return after(m,r,0,budget);
    r=m->io.program(m->io.context,offset,p,bytes,budget);return after(m,r,saved,budget);
}
static void encode(fun_boot_metadata *m,const fun_boot_state *s,uint64_t sequence)
{
    uint8_t *p=RAW(m);for(unsigned i=0;i<256;++i)p[i]=0;
    for(unsigned i=0;i<8;++i)p[i]=magic[i];
    p32(p+8,1);p32(p+12,256);p64(p+16,sequence);p32(p+24,m->chip_id);
    for(unsigned i=0;i<16;++i)p[28+i]=m->memory_id[i];
    p32(p+44,s->phase);p32(p+48,s->confirmed);p32(p+52,s->candidate);
    p32(p+56,s->attempts);p32(p+60,s->limit);p32(p+64,(uint32_t)s->last_error);
    for(unsigned i=0;i<2;++i){
        uint8_t *d=p+72+80*i;p32(d,s->slots[i].bytes);p64(d+8,s->slots[i].version);
        for(unsigned j=0;j<64;++j)d[16+j]=s->slots[i].header_id[j];
    }
    p32(p+248,crc32(p,248));p32(p+252,COMMITTED);
}
static int decode(fun_boot_metadata *m,const uint8_t *p,fun_boot_state *s,uint64_t *sequence)
{
    if(u32(p+252)!=COMMITTED || u32(p+248)!=crc32(p,248))return FUN_BOOT_META_CORRUPT;
    if(!equal(p,magic,8) || u32(p+8)!=1 || u32(p+12)!=256 || u32(p+24)!=m->chip_id ||
       !equal(p+28,m->memory_id,16))return FUN_BOOT_META_FOREIGN;
    if(!u64(p+16) || !fill(p+68,4,0) || !fill(p+232,16,0))return FUN_BOOT_META_CORRUPT;
    *s=(fun_boot_state){0};s->phase=u32(p+44);s->confirmed=u32(p+48);s->candidate=u32(p+52);
    s->attempts=u32(p+56);s->limit=u32(p+60);s->last_error=(int32_t)u32(p+64);
    for(unsigned i=0;i<2;++i){
        const uint8_t *d=p+72+80*i;
        if(u32(d+4))return FUN_BOOT_META_CORRUPT;
        s->slots[i].bytes=u32(d);s->slots[i].version=u64(d+8);
        for(unsigned j=0;j<64;++j)s->slots[i].header_id[j]=d[16+j];
    }
    if(!state_valid(m,s))return FUN_BOOT_META_CORRUPT;
    *sequence=u64(p+16);return 0;
}
int fun_boot_metadata_init(fun_boot_metadata *m,const fun_boot_metadata_io *io,uint32_t chip,
                          const uint8_t memory[16],uint32_t slot_bytes,uint32_t erase_limit)
{
    if(!m || !io || !memory || !io->read || !io->program || !io->erase || !io->sync || !io->in_isr ||
       chip>65535 || slot_bytes<4096 || slot_bytes>0x1000000u || (slot_bytes&4095u) || !erase_limit || fill(memory,16,0) ||
       !separate(m,sizeof(*m),io,sizeof(*io)) || !separate(m,sizeof(*m),memory,16))return FUN_RUNTIME_INVALID;
    if(m->configured || m->busy)return FUN_RUNTIME_BUSY;
    *m=(fun_boot_metadata){.configured=CONFIGURED,.io=*io,.chip_id=chip,.slot_bytes=slot_bytes,.erase_limit=erase_limit,.needs_scan=1};
    for(unsigned i=0;i<16;++i)m->memory_id[i]=memory[i];
    return 0;
}
int fun_boot_metadata_mount(fun_boot_metadata *m,uint32_t *budget)
{
    int result=enter(m,budget);if(result)return result;
    m->ready=m->has_state=0;m->needs_scan=1;m->sequence=0;m->dirty_records=m->invalid_records=0;
    m->next_record[0]=m->next_record[1]=0;
    result=sync_io(m,budget);if(result)return leave(m,result);
    unsigned seen=0;fun_boot_state decoded;uint64_t sequence;
    for(unsigned bank=0;bank<2;++bank)for(unsigned i=0;i<16;++i){
        uint32_t offset=bank*4096+i*256;
        result=read_record(m,offset,RAW(m),budget);if(result)return leave(m,result);
        if(fill(RAW(m),256,255))continue;
        ++m->dirty_records;m->next_record[bank]=i+1;
        result=decode(m,RAW(m),&decoded,&sequence);
        if(result==FUN_BOOT_META_FOREIGN)return leave(m,result);
        if(result){++m->invalid_records;continue;}
        unsigned j=0;
        for(;j<seen;++j)if(m->seen_sequences[j]==sequence){
            result=read_record(m,m->seen_offsets[j],CMP(m),budget);if(result)return leave(m,result);
            if(!equal(RAW(m),CMP(m),256))return leave(m,FUN_BOOT_META_CONFLICT);
            break;
        }
        if(j==seen){m->seen_sequences[seen]=sequence;m->seen_offsets[seen++]=offset;}
        if(!m->has_state || sequence>m->sequence){
            m->state=decoded;m->sequence=sequence;m->bank=bank;m->has_state=1;
            for(unsigned k=0;k<256;++k)BEST(m)[k]=RAW(m)[k];
        }
    }
    if(!m->has_state && m->dirty_records)return leave(m,FUN_BOOT_META_CORRUPT);
    m->ready=1;m->needs_scan=0;
    return leave(m,m->has_state ? 0:FUN_BOOT_META_EMPTY);
}
int fun_boot_metadata_commit(fun_boot_metadata *m,const fun_boot_state *s,uint64_t expected,uint32_t *budget)
{
    if(!s || (m && !separate(m,sizeof(*m),s,sizeof(*s))) ||
       (budget && !separate(s,sizeof(*s),budget,sizeof(*budget))))return FUN_RUNTIME_INVALID;
    int result=enter(m,budget);if(result)return result;
    if(!m->ready || m->needs_scan)return leave(m,FUN_RUNTIME_STATE);
    if(expected!=m->sequence)return leave(m,FUN_BOOT_META_STALE);
    if(m->sequence==UINT64_MAX)return leave(m,FUN_RUNTIME_OVERFLOW);
    if(!state_valid(m,s))return leave(m,FUN_RUNTIME_INVALID);
    unsigned bank=m->has_state ? m->bank:0,index=m->next_record[bank];
    if(index==16){
        bank^=1;index=0;
        if(m->erases[bank]>=m->erase_limit)return leave(m,FUN_BOOT_META_WEAR);
        uint32_t saved;result=before(budget,&saved);if(result)return leave(m,after(m,result,0,budget));
        ++m->erases[bank];result=m->io.erase(m->io.context,bank*4096,4096,budget);result=after(m,result,saved,budget);
        if(result)return leave(m,result);
        result=sync_io(m,budget);if(result)return leave(m,result);
    }
    uint32_t offset=bank*4096+index*256;
    result=read_record(m,offset,CMP(m),budget);if(result)return leave(m,result);
    if(!fill(CMP(m),256,255)){m->needs_scan=1;m->ready=0;return leave(m,FUN_BOOT_META_STALE);}
    encode(m,s,m->sequence+1);
    for(unsigned at=0;!result && at<252;at+=64){unsigned n=252-at;if(n>64)n=64;result=program(m,offset+at,RAW(m)+at,n,budget);}
    if(!result)result=sync_io(m,budget);
    if(!result)result=read_record(m,offset,CMP(m),budget);
    if(!result && (!equal(RAW(m),CMP(m),252) || !fill(CMP(m)+252,4,255)))result=FUN_BOOT_META_CORRUPT;
    if(!result)result=program(m,offset+252,RAW(m)+252,4,budget);
    if(!result)result=sync_io(m,budget);
    if(!result)result=read_record(m,offset,CMP(m),budget);
    if(!result && !equal(RAW(m),CMP(m),256))result=FUN_BOOT_META_CORRUPT;
    if(result){m->ready=0;m->needs_scan=1;return leave(m,result);}
    m->state=*s;++m->sequence;m->bank=bank;m->next_record[bank]=index+1;m->has_state=1;
    for(unsigned i=0;i<256;++i)BEST(m)[i]=RAW(m)[i];
    return leave(m,0);
}
const fun_boot_state *fun_boot_metadata_get_state(const fun_boot_metadata *m)
{return m && m->configured==CONFIGURED && m->ready && !m->needs_scan && !m->busy && m->has_state ? &m->state:0;}

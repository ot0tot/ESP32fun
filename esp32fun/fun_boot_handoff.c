/* SPDX-License-Identifier: MIT */
#include "fun_boot_handoff.h"
#define MARKER UINT32_C(0x54494d43)
static const uint8_t magic[8]={'E','S','P','H','A','N','D','1'};
static uint32_t crc32(const uint8_t *p,unsigned n)
{uint32_t c=~0u;for(unsigned i=0;i<n;++i){c^=p[i];for(unsigned b=0;b<8;++b)c=(c>>1)^(UINT32_C(0xedb88320)&(0u-(c&1u)));}return ~c;}
static void p32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(n>>(8*i));}
static uint32_t u32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static int equal(const uint8_t *a,const uint8_t *b,unsigned n)
{unsigned v=0;for(unsigned i=0;i<n;++i)v|=a[i]^b[i];return !v;}
static int nonzero(const uint8_t *p,unsigned n)
{unsigned v=0;for(unsigned i=0;i<n;++i)v|=p[i];return v!=0;}
static int separate(const volatile void *p,size_t n,const void *q,size_t k)
{uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;return p && q && n<=UINTPTR_MAX-a && k<=UINTPTR_MAX-b && (a+n<=b || b+k<=a);}
void fun_boot_handoff_invalidate(volatile fun_boot_handoff *p)
{if(p){p->words[39]=0;__asm__ volatile("":::"memory");}}
int fun_boot_handoff_publish(volatile fun_boot_handoff *p,const fun_boot_choice *ticket,const uint8_t id[16])
{
    if(!p || ((uintptr_t)p&3u) || !ticket || !id || !separate(p,sizeof(*p),ticket,sizeof(*ticket)) || !separate(p,sizeof(*p),id,16))return FUN_RUNTIME_INVALID;
    fun_boot_handoff_invalidate(p);
    if(ticket->slot>1 || ticket->trial>1 || ticket->bytes<=512 || (ticket->bytes&3u) || (ticket->entry&3u) ||
       !ticket->entry || !ticket->sequence || !ticket->version || !nonzero(ticket->header_id,64) || !nonzero(id,16))return FUN_RUNTIME_INVALID;
    fun_boot_handoff local={0};uint8_t *raw=(uint8_t *)local.words;
    for(unsigned i=0;i<8;++i)raw[i]=magic[i];
    p32(raw+8,1);p32(raw+12,160);
    for(unsigned i=0;i<16;++i)raw[16+i]=id[i];
    p32(raw+32,ticket->slot);p32(raw+36,ticket->trial);p32(raw+40,ticket->bytes);p32(raw+44,ticket->entry);
    p32(raw+48,(uint32_t)ticket->sequence);p32(raw+52,(uint32_t)(ticket->sequence>>32));
    p32(raw+56,(uint32_t)ticket->version);p32(raw+60,(uint32_t)(ticket->version>>32));
    for(unsigned i=0;i<64;++i)raw[64+i]=ticket->header_id[i];
    p32(raw+152,crc32(raw,152));
    for(unsigned i=0;i<39;++i)p->words[i]=local.words[i];
    __asm__ volatile("":::"memory");p->words[39]=MARKER;__asm__ volatile("":::"memory");return 0;
}
int fun_boot_handoff_read(const volatile fun_boot_handoff *p,fun_boot_choice *out,const uint8_t id[16])
{
    if(!p || ((uintptr_t)p&3u) || !out || !id || !separate(p,sizeof(*p),out,sizeof(*out)) ||
       !separate(out,sizeof(*out),id,16) || !separate(p,sizeof(*p),id,16))return FUN_RUNTIME_INVALID;
    *out=(fun_boot_choice){0};
    if(p->words[39]!=MARKER)return FUN_RUNTIME_STATE;
    fun_boot_handoff local;for(unsigned i=0;i<40;++i)local.words[i]=p->words[i];
    __asm__ volatile("":::"memory");if(p->words[39]!=MARKER || local.words[39]!=MARKER)return FUN_RUNTIME_STATE;
    const uint8_t *raw=(const uint8_t *)local.words;
    if(!equal(raw,magic,8) || u32(raw+8)!=1 || u32(raw+12)!=160 || !equal(raw+16,id,16) ||
       u32(raw+152)!=crc32(raw,152))return FUN_BOOT_IDENTITY;
    for(unsigned i=128;i<152;++i)if(raw[i])return FUN_BOOT_IDENTITY;
    fun_boot_choice next={.slot=u32(raw+32),.trial=u32(raw+36),.bytes=u32(raw+40),.entry=u32(raw+44),
        .sequence=(uint64_t)u32(raw+48)|(uint64_t)u32(raw+52)<<32,.version=(uint64_t)u32(raw+56)|(uint64_t)u32(raw+60)<<32};
    for(unsigned i=0;i<64;++i)next.header_id[i]=raw[64+i];
    if(next.slot>1 || next.trial>1 || next.bytes<=512 || (next.bytes&3u) || (next.entry&3u) || !next.entry ||
       !next.sequence || !next.version || !nonzero(next.header_id,64) || !nonzero(id,16))return FUN_BOOT_IDENTITY;
    *out=next;return 0;
}

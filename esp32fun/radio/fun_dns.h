/* SPDX-License-Identifier: MIT */
#ifndef FUN_DNS_H
#define FUN_DNS_H
#include "fun_ipv4.h"
/* One bounded recursive IN/A DNS query over the caller's UDP endpoint.
 * Zero-initialize the context before its first use; stop before restarting.
 * Caller supplies fresh unpredictable ID/source port, resolver address, clock,
 * fixed storage and packet dispatch. No DNSSEC/authentication, EDNS, TCP
 * fallback, search suffixes, AAAA or cache. Truncation is explicit unsupported.
 * RFC1035 wire format; no RFC source/code copied. */
enum {FUN_DNS_IDLE=0,FUN_DNS_WAIT=1,FUN_DNS_DONE=2,FUN_DNS_FAILED=3};
enum {FUN_DNS_NEGATIVE=-10,FUN_DNS_TIMEOUT=-11};
typedef struct {
    fun_ipv4 *ip;uint32_t server,address,ttl;
    uint64_t deadline_us,next_us;
    uint16_t id,port;unsigned state,attempts;int error;
    char name[254];
} fun_dns;
static inline unsigned fun_dns_lower(unsigned c){return c>='A'&&c<='Z'?c+32u:c;}
static inline int fun_dns_name(const char *name,char out[254])
{
    if(!name||!out)return FUN_RADIO_INVALID;
    unsigned n=0,label=0;
    while(n<254u&&name[n]){
        unsigned c=(unsigned char)name[n];
        if(c=='.'){
            if(!label)return FUN_RADIO_INVALID;
            label=0;
        }else{
            if(c<=32u||c>=127u||++label>63u)return FUN_RADIO_INVALID;
        }
        if(n>=253u)return FUN_RADIO_CAPACITY;
        out[n]=(char)fun_dns_lower(c);++n;
    }
    if(n==254u||!n)return FUN_RADIO_INVALID;
    if(out[n-1]=='.')--n;else if(!label)return FUN_RADIO_INVALID;
    if(!n)return FUN_RADIO_INVALID;
    out[n]=0;return 0;
}
/* Decode bounded compression with finite pointer hops. consumed excludes
 * pointer targets. This also rejects cycles and labels outside the datagram. */
static inline int fun_dns_decode_name(const uint8_t *p,unsigned bytes,unsigned start,
                                      char out[254],unsigned *consumed)
{
    if(!p||!out||!consumed||bytes>512u||start>=bytes)return FUN_RADIO_INVALID;
    unsigned at=start,n=0,used=0,jumped=0,hops=0;
    while(++hops<=128u){
        if(at>=bytes)return FUN_RADIO_TRUNCATED;
        unsigned label=p[at++];if(!jumped)++used;
        if((label&0xc0u)==0xc0u){
            if(at>=bytes)return FUN_RADIO_TRUNCATED;
            unsigned target=((label&63u)<<8)|p[at];if(!jumped)++used;
            if(target>=bytes)return FUN_RADIO_INVALID;
            at=target;jumped=1;continue;
        }
        if(label&0xc0u)return FUN_RADIO_UNSUPPORTED;
        if(!label){out[n]=0;*consumed=used;return n?0:FUN_RADIO_INVALID;}
        if(label>63u||label>bytes-at)return FUN_RADIO_TRUNCATED;
        if(n){if(n>=253u)return FUN_RADIO_CAPACITY;out[n++]='.';}
        if(n+label>253u)return FUN_RADIO_CAPACITY;
        for(unsigned i=0;i<label;++i){unsigned c=p[at+i];if(c<=32u||c>=127u||c=='.')return FUN_RADIO_INVALID;out[n++]=(char)fun_dns_lower(c);}
        at+=label;if(!jumped)used+=label;
    }
    return FUN_RADIO_INVALID;
}
static inline int fun_dns_equal(const char *a,const char *b)
{unsigned i=0;while(a[i]&&b[i]&&a[i]==b[i])++i;return a[i]==b[i];}
static inline int fun_dns_question(const fun_dns *ctx,uint8_t out[272])
{
    for(unsigned i=0;i<12;++i)out[i]=0;
    fun_ipv4_put16(out,ctx->id);fun_ipv4_put16(out+2,0x0100);fun_ipv4_put16(out+4,1);
    unsigned n=12,start=0;
    for(unsigned i=0;;++i)if(!ctx->name[i]||ctx->name[i]=='.'){
        unsigned length=i-start;out[n++]=(uint8_t)length;
        for(unsigned j=start;j<i;++j)out[n++]=(uint8_t)ctx->name[j];
        start=i+1;if(!ctx->name[i])break;
    }
    out[n++]=0;fun_ipv4_put16(out+n,1);fun_ipv4_put16(out+n+2,1);return (int)(n+4);
}
static inline int fun_dns_poll(fun_dns *ctx,uint64_t now)
{
    if(!ctx||!ctx->ip)return FUN_RADIO_INVALID;
    if(ctx->state!=FUN_DNS_WAIT)return 0;
    if(now>=ctx->deadline_us){ctx->state=FUN_DNS_FAILED;ctx->error=FUN_DNS_TIMEOUT;return ctx->error;}
    if(now<ctx->next_us)return 0;
    if(ctx->attempts>=4u){ctx->state=FUN_DNS_FAILED;ctx->error=FUN_DNS_TIMEOUT;return ctx->error;}
    uint8_t query[272];int bytes=fun_dns_question(ctx,query);
    int result=fun_ipv4_udp_send(ctx->ip,ctx->server,ctx->port,53,query,(unsigned)bytes,now,ctx->deadline_us);
    if(result==FUN_IPV4_ARP_PENDING||result==FUN_RADIO_CAPACITY)return result;
    if(result){ctx->state=FUN_DNS_FAILED;ctx->error=result;return result;}
    ctx->next_us=fun_ipv4_later(now,1000000ull<<ctx->attempts);++ctx->attempts;return 0;
}
static inline int fun_dns_start(fun_dns *ctx,fun_ipv4 *ip,const char *hostname,uint32_t server,
                                unsigned port,unsigned id,uint64_t now,uint64_t deadline)
{
    if(!ctx||!ip||!fun_ipv4_unicast(server)||port<1024u||port>65535u||id>65535u||now>=deadline)return FUN_RADIO_INVALID;
    if(ctx->ip||fun_ipv4_port_bound(ip,port))return FUN_IPV4_BUSY;
    fun_dns next={0};int result=fun_dns_name(hostname,next.name);if(result)return result;
    result=fun_ipv4_bind_udp(ip,port);if(result)return result;
    next.ip=ip;next.server=server;next.port=(uint16_t)port;next.id=(uint16_t)id;
    next.state=FUN_DNS_WAIT;next.deadline_us=deadline;*ctx=next;return 0;
}
static inline void fun_dns_stop(fun_dns *ctx)
{if(ctx&&ctx->ip){(void)fun_ipv4_unbind_udp(ctx->ip,ctx->port);ctx->state=FUN_DNS_IDLE;ctx->ip=NULL;}}
/* Feed only packets already checked/queued by fun_ipv4_receive. Does not
 * consume or hide packets belonging to other application UDP ports. */
static inline int fun_dns_receive(fun_dns *ctx,const fun_ipv4_udp_packet *packet,uint64_t now)
{
    if(!ctx||!ctx->ip||!packet)return FUN_RADIO_INVALID;
    if(ctx->state!=FUN_DNS_WAIT||packet->source!=ctx->server||packet->source_port!=53||
       !ctx->ip->storage.address||packet->destination!=ctx->ip->storage.address||
       packet->destination_port!=ctx->port)return FUN_IPV4_FILTERED;
    if(now>=ctx->deadline_us)return fun_dns_poll(ctx,now);
    if(!packet->checksum_verified)return FUN_RADIO_CRC;
    const uint8_t *p=packet->payload;unsigned bytes=packet->bytes;
    if(bytes<12u||bytes>512u)return FUN_RADIO_TRUNCATED;
    unsigned flags=fun_ipv4_be16(p+2);
    if(fun_ipv4_be16(p)!=ctx->id)return FUN_IPV4_FILTERED;
    if(!(flags&0x8000u)||(flags&0x7800u)||fun_ipv4_be16(p+4)!=1u)return FUN_RADIO_INVALID;
    if(flags&0x0200u)return FUN_RADIO_UNSUPPORTED;
    char question[254];unsigned consumed;
    int result=fun_dns_decode_name(p,bytes,12,question,&consumed);if(result)return result;
    unsigned at=12u+consumed;
    if(at+4u>bytes)return FUN_RADIO_TRUNCATED;
    if(!fun_dns_equal(question,ctx->name)||fun_ipv4_be16(p+at)!=1u||fun_ipv4_be16(p+at+2)!=1u)return FUN_IPV4_FILTERED;
    at+=4;
    if(flags&15u){ctx->state=FUN_DNS_FAILED;ctx->error=FUN_DNS_NEGATIVE;return ctx->error;}
    unsigned answers=fun_ipv4_be16(p+6);if(answers>32u)return FUN_RADIO_CAPACITY;
    char wanted[254];fun_radio_move((uint8_t*)wanted,(const uint8_t*)ctx->name,sizeof(wanted));
    uint32_t ttl=UINT32_MAX;
    /* Repeat bounded answer scans for out-of-order CNAME chains. Additional
     * records cannot supply an address unless the answer chain names them. */
    for(unsigned chain=0;chain<5u;++chain){
        unsigned cursor=at,changed=0;
        for(unsigned i=0;i<answers;++i){
            char owner[254];result=fun_dns_decode_name(p,bytes,cursor,owner,&consumed);if(result)return result;
            cursor+=consumed;if(cursor+10u>bytes)return FUN_RADIO_TRUNCATED;
            unsigned type=fun_ipv4_be16(p+cursor),class_=fun_ipv4_be16(p+cursor+2),length=fun_ipv4_be16(p+cursor+8);
            uint32_t record_ttl=fun_ipv4_be32(p+cursor+4);cursor+=10;
            if(length>bytes-cursor)return FUN_RADIO_TRUNCATED;
            if(class_==1u&&fun_dns_equal(owner,wanted)){
                if(type==1u){
                    if(length!=4u)return FUN_RADIO_INVALID;
                    uint32_t address=fun_ipv4_be32(p+cursor);if(!fun_ipv4_unicast(address))return FUN_RADIO_INVALID;
                    ctx->address=address;ctx->ttl=record_ttl<ttl?record_ttl:ttl;ctx->state=FUN_DNS_DONE;return 0;
                }
                if(type==5u){
                    char target[254]={0};unsigned used;result=fun_dns_decode_name(p,bytes,cursor,target,&used);if(result)return result;
                    if(used!=length)return FUN_RADIO_INVALID;
                    fun_radio_move((uint8_t*)wanted,(const uint8_t*)target,sizeof(wanted));
                    if(record_ttl<ttl)ttl=record_ttl;
                    changed=1;break;
                }
            }
            cursor+=length;
        }
        if(!changed){ctx->state=FUN_DNS_FAILED;ctx->error=FUN_DNS_NEGATIVE;return ctx->error;}
    }
    return FUN_RADIO_UNSUPPORTED;
}
#endif

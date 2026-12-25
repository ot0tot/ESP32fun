/* SPDX-License-Identifier: MIT */
#ifndef FUN_IPV4_H
#define FUN_IPV4_H
#include "fun_radio_packet.h"

/* Minimal portable Ethernet-II/ARP/IPv4/ICMP echo/UDP endpoint. Caller-owned
 * storage, serialized calls, no RF/802.11 association or heap. MAC input must
 * already have verified FCS and remove it. Ethernet minimum padding is allowed;
 * IP options, fragments, multicast, TCP and IP forwarding are unsupported.
 * Addresses use numeric network order: 192.168.1.2 == 0xc0a80102u.
 * UDP sends report queue admission, never remote/application delivery.
 * DHCP follows RFC 2131/2132; wire checksums follow RFC 768/791/792.
 * Zero UDP checksums are rejected unless explicitly enabled in configuration.
 * An ARP_PENDING send has NOT queued the UDP payload: retry with the same
 * absolute deadline after servicing ARP input and draining the TX queue. */
#define FUN_IPV4_MTU 1500u
#define FUN_IPV4_UDP_MAX 1472u
#define FUN_IPV4_FRAME_MAX 1514u
enum { FUN_IPV4_EMPTY=1,FUN_IPV4_FILTERED=2,FUN_IPV4_ARP_PENDING=3,
       FUN_IPV4_UNCONFIGURED=-6,FUN_IPV4_NO_ROUTE=-7,FUN_IPV4_BUSY=-8,
       FUN_IPV4_CONFLICT=-9 };
enum { FUN_IPV4_ARP_EMPTY=0,FUN_IPV4_ARP_WAITING=1,FUN_IPV4_ARP_RESOLVED=2 };
typedef struct {
    uint64_t expires_us,next_us;
    uint32_t address;
    unsigned attempts;
    uint8_t mac[6],state;
} fun_ipv4_neighbor;
typedef struct {
    uint64_t deadline_us;
    uint32_t generation;
    unsigned bytes;
    uint8_t frame[FUN_IPV4_FRAME_MAX];
} fun_ipv4_tx_frame;
typedef struct {
    uint64_t timestamp_us;
    uint32_t source,destination;
    uint16_t source_port,destination_port,bytes;
    uint8_t checksum_verified;
    uint8_t payload[FUN_IPV4_UDP_MAX];
} fun_ipv4_udp_packet;
typedef struct {
    const uint8_t *local_mac;
    uint32_t address,netmask,gateway,arp_lifetime_us,arp_retry_us;
    unsigned allow_udp_zero_checksum;
    fun_ipv4_neighbor *neighbors;unsigned neighbor_capacity;
    fun_ipv4_tx_frame *tx;unsigned tx_capacity;
    fun_ipv4_udp_packet *rx;unsigned rx_capacity;
    uint16_t *ports;unsigned port_capacity;
} fun_ipv4_config;
enum { FUN_IPV4_DHCP_STOPPED=0,FUN_IPV4_DHCP_SELECTING=1,FUN_IPV4_DHCP_REQUESTING=2,
       FUN_IPV4_DHCP_BOUND=3,FUN_IPV4_DHCP_RENEWING=4,FUN_IPV4_DHCP_REBINDING=5,FUN_IPV4_DHCP_FAILED=6 };
typedef struct {
    uint64_t next_us,deadline_us,timeout_us,started_us,request_us,renew_us,rebind_us,expires_us;
    uint32_t xid,server,offered,offered_mask,offered_gateway,random_state,dns_server,offered_dns;
    unsigned state,attempts,request_started;
} fun_ipv4_dhcp_client;
typedef struct {
    fun_ipv4_config storage;
    uint8_t local_mac[6];
    unsigned tx_head,tx_tail,tx_count,tx_borrowed,rx_head,rx_tail,rx_count;
    uint32_t generation,tx_expired;
    uint16_t identification;
    fun_ipv4_dhcp_client dhcp;
} fun_ipv4;
typedef struct { const uint8_t *frame;unsigned bytes;uint64_t deadline_us; } fun_ipv4_tx_view;
static inline uint16_t fun_ipv4_be16(const uint8_t *p)
{ return (uint16_t)((uint16_t)p[0]<<8|p[1]); }
static inline uint32_t fun_ipv4_be32(const uint8_t *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static inline void fun_ipv4_put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)(v>>8);p[1]=(uint8_t)v;}
static inline void fun_ipv4_put32(uint8_t *p,uint32_t v)
{ p[0]=(uint8_t)(v>>24);p[1]=(uint8_t)(v>>16);p[2]=(uint8_t)(v>>8);p[3]=(uint8_t)v; }
static inline uint32_t fun_ipv4_sum(const uint8_t *p,unsigned bytes,uint32_t sum)
{
    while(bytes>=2){sum+=fun_ipv4_be16(p);p+=2;bytes-=2;}
    if(bytes)sum+=(uint32_t)*p<<8;
    return sum;
}
static inline uint16_t fun_ipv4_sum_finish(uint32_t sum)
{ while(sum>>16)sum=(sum&65535u)+(sum>>16);return (uint16_t)~sum; }
static inline uint16_t fun_ipv4_checksum(const uint8_t *p,unsigned bytes)
{ return fun_ipv4_sum_finish(fun_ipv4_sum(p,bytes,0)); }
static inline uint16_t fun_ipv4_udp_checksum(uint32_t source,uint32_t destination,const uint8_t *udp,unsigned bytes)
{
    uint32_t sum=(source>>16)+(source&65535u)+(destination>>16)+(destination&65535u)+17u+bytes;
    return fun_ipv4_sum_finish(fun_ipv4_sum(udp,bytes,sum));
}
static inline uint64_t fun_ipv4_later(uint64_t now,uint64_t interval)
{ return now>UINT64_MAX-interval?UINT64_MAX:now+interval; }
static inline int fun_ipv4_mac_unicast(const uint8_t *mac)
{
    if(!mac || (mac[0]&1u))return 0;
    unsigned any=0;for(unsigned i=0;i<6;++i)any|=mac[i];return any!=0;
}
static inline int fun_ipv4_mac_broadcast(const uint8_t *mac)
{ for(unsigned i=0;i<6;++i)if(mac[i]!=255)return 0;return 1; }
static inline int fun_ipv4_unicast(uint32_t ip)
{ return ip && (ip>>24)!=0 && (ip>>24)<224u && (ip>>24)!=127u; }
static inline int fun_ipv4_mask_valid(uint32_t mask)
{ uint32_t host=~mask;return mask && !(host&(host+1u)); }
static inline int fun_ipv4_address_config_valid(uint32_t address,uint32_t mask,uint32_t gateway)
{
    if(!address)return !mask && !gateway;
    if(!fun_ipv4_unicast(address) || !fun_ipv4_mask_valid(mask))return 0;
    if(~mask>1u && ((address&~mask)==0 || (address&~mask)==~mask))return 0;
    return !gateway || (fun_ipv4_unicast(gateway) && gateway!=address &&
           (gateway&mask)==(address&mask) && (~mask<=1u || ((gateway&~mask)!=0 && (gateway&~mask)!=~mask)));
}
static inline int fun_ipv4_init(fun_ipv4 *ctx,const fun_ipv4_config *config)
{
    if(!ctx || !config || !fun_ipv4_mac_unicast(config->local_mac) ||
       !fun_ipv4_address_config_valid(config->address,config->netmask,config->gateway) ||
       !config->arp_lifetime_us || !config->arp_retry_us || config->allow_udp_zero_checksum>1 ||
       (config->neighbor_capacity && !config->neighbors) || (config->tx_capacity && !config->tx) ||
       (config->rx_capacity && !config->rx) || (config->port_capacity && !config->ports) ||
       config->neighbor_capacity>65535u || config->tx_capacity>65535u || config->rx_capacity>65535u || config->port_capacity>65535u)
        return FUN_RADIO_INVALID;
    fun_ipv4 next={0};next.storage=*config;next.storage.local_mac=NULL;
    fun_radio_move(next.local_mac,config->local_mac,6);next.generation=1;
    for(unsigned i=0;i<config->neighbor_capacity;++i){fun_ipv4_neighbor zero={0};config->neighbors[i]=zero;}
    for(unsigned i=0;i<config->tx_capacity;++i){fun_ipv4_tx_frame zero={0};config->tx[i]=zero;}
    for(unsigned i=0;i<config->rx_capacity;++i){fun_ipv4_udp_packet zero={0};config->rx[i]=zero;}
    for(unsigned i=0;i<config->port_capacity;++i)config->ports[i]=0;
    *ctx=next;return 0;
}
static inline int fun_ipv4_bind_udp(fun_ipv4 *ctx,unsigned port)
{
    if(!ctx || !port || port>65535u)return FUN_RADIO_INVALID;
    uint16_t *free_port=NULL;
    for(unsigned i=0;i<ctx->storage.port_capacity;++i){
        if(ctx->storage.ports[i]==port)return 0;
        if(!ctx->storage.ports[i] && !free_port)free_port=&ctx->storage.ports[i];
    }
    if(!free_port)return FUN_RADIO_CAPACITY;
    *free_port=(uint16_t)port;return 0;
}
static inline int fun_ipv4_unbind_udp(fun_ipv4 *ctx,unsigned port)
{
    if(!ctx || !port || port>65535u)return FUN_RADIO_INVALID;
    for(unsigned i=0;i<ctx->storage.port_capacity;++i)if(ctx->storage.ports[i]==port){ctx->storage.ports[i]=0;return 0;}
    return FUN_IPV4_FILTERED;
}
static inline int fun_ipv4_port_bound(const fun_ipv4 *ctx,unsigned port)
{ for(unsigned i=0;i<ctx->storage.port_capacity;++i)if(port && ctx->storage.ports[i]==port)return 1;return 0; }
static inline fun_ipv4_tx_frame *fun_ipv4_tx_reserve(fun_ipv4 *ctx)
{ return ctx->tx_count<ctx->storage.tx_capacity?&ctx->storage.tx[ctx->tx_tail]:NULL; }
static inline void fun_ipv4_tx_commit(fun_ipv4 *ctx,fun_ipv4_tx_frame *slot,unsigned bytes,uint64_t deadline)
{
    unsigned padded=bytes<60?60:bytes;
    for(unsigned i=bytes;i<padded;++i)slot->frame[i]=0;
    slot->bytes=padded;slot->deadline_us=deadline;slot->generation=ctx->generation;
    if(++ctx->tx_tail==ctx->storage.tx_capacity)ctx->tx_tail=0;
    ++ctx->tx_count;
}
static inline void fun_ipv4_tx_drop(fun_ipv4 *ctx)
{ if(++ctx->tx_head==ctx->storage.tx_capacity)ctx->tx_head=0;--ctx->tx_count; }
/* Never expire/reuse a frame while the MAC/DMA borrows it. release only after
 * the backend has copied the frame or completed/aborted its use. */
static inline int fun_ipv4_tx_acquire(fun_ipv4 *ctx,uint64_t now,fun_ipv4_tx_view *view)
{
    if(!ctx || !view)return FUN_RADIO_INVALID;
    if(ctx->tx_borrowed)return FUN_IPV4_BUSY;
    while(ctx->tx_count){
        fun_ipv4_tx_frame *slot=&ctx->storage.tx[ctx->tx_head];
        if(now>=slot->deadline_us || slot->generation!=ctx->generation){fun_ipv4_tx_drop(ctx);++ctx->tx_expired;continue;}
        fun_ipv4_tx_view next={slot->frame,slot->bytes,slot->deadline_us};*view=next;ctx->tx_borrowed=1;return 0;
    }
    return FUN_IPV4_EMPTY;
}
static inline int fun_ipv4_tx_release(fun_ipv4 *ctx)
{
    if(!ctx || !ctx->tx_borrowed)return FUN_RADIO_INVALID;
    ctx->tx_borrowed=0;fun_ipv4_tx_drop(ctx);return 0;
}
static inline void fun_ipv4_ethernet(uint8_t *frame,const uint8_t *destination,const uint8_t *source,unsigned type)
{ fun_radio_move(frame,destination,6);fun_radio_move(frame+6,source,6);fun_ipv4_put16(frame+12,(uint16_t)type); }
static inline int fun_ipv4_arp_emit(fun_ipv4 *ctx,unsigned opcode,const uint8_t *destination,
    uint32_t target_ip,const uint8_t *target_mac,uint64_t now,uint64_t deadline)
{
    if(now>=deadline)return FUN_RADIO_INVALID;
    fun_ipv4_tx_frame *slot=fun_ipv4_tx_reserve(ctx);if(!slot)return FUN_RADIO_CAPACITY;
    uint8_t destination_copy[6],target_copy[6];
    fun_radio_move(destination_copy,destination,6);fun_radio_move(target_copy,target_mac,6);
    uint8_t *p=slot->frame;fun_ipv4_ethernet(p,destination_copy,ctx->local_mac,0x806);
    fun_ipv4_put16(p+14,1);fun_ipv4_put16(p+16,0x800);p[18]=6;p[19]=4;fun_ipv4_put16(p+20,(uint16_t)opcode);
    fun_radio_move(p+22,ctx->local_mac,6);fun_ipv4_put32(p+28,ctx->storage.address);
    fun_radio_move(p+32,target_copy,6);fun_ipv4_put32(p+38,target_ip);
    fun_ipv4_tx_commit(ctx,slot,42,deadline);return 0;
}
static inline fun_ipv4_neighbor *fun_ipv4_neighbor_find(fun_ipv4 *ctx,uint32_t address)
{
    for(unsigned i=0;i<ctx->storage.neighbor_capacity;++i)
        if(ctx->storage.neighbors[i].state && ctx->storage.neighbors[i].address==address)return &ctx->storage.neighbors[i];
    return NULL;
}
static inline fun_ipv4_neighbor *fun_ipv4_neighbor_space(fun_ipv4 *ctx,uint64_t now)
{
    fun_ipv4_neighbor *oldest=NULL,*oldest_any=NULL;
    for(unsigned i=0;i<ctx->storage.neighbor_capacity;++i){
        fun_ipv4_neighbor *entry=&ctx->storage.neighbors[i];
        if(!entry->state || now>=entry->expires_us)return entry;
        if(!oldest_any || entry->expires_us<oldest_any->expires_us)oldest_any=entry;
        if(entry->address!=ctx->storage.gateway && (!oldest || entry->expires_us<oldest->expires_us))
            oldest=entry;
    }
    return oldest?oldest:oldest_any;
}
static inline int fun_ipv4_arp_request(fun_ipv4 *ctx,fun_ipv4_neighbor *entry,uint64_t now)
{
    const uint8_t broadcast[6]={255,255,255,255,255,255},zero[6]={0};
    int result=fun_ipv4_arp_emit(ctx,1,broadcast,entry->address,zero,now,entry->expires_us);
    if(!result){++entry->attempts;entry->next_us=fun_ipv4_later(now,ctx->storage.arp_retry_us);}
    return result;
}
static inline int fun_ipv4_directed_broadcast(const fun_ipv4 *ctx,uint32_t address)
{ return ctx->storage.address && ~ctx->storage.netmask>1u && address==(ctx->storage.address|~ctx->storage.netmask); }
static inline int fun_ipv4_route(fun_ipv4 *ctx,uint32_t destination,uint64_t now,uint64_t deadline,uint8_t *mac)
{
    if(destination==UINT32_MAX || fun_ipv4_directed_broadcast(ctx,destination)){
        for(unsigned i=0;i<6;++i)mac[i]=255;
        return 0;
    }
    if(!ctx->storage.address)return FUN_IPV4_UNCONFIGURED;
    if(!fun_ipv4_unicast(destination) || destination==ctx->storage.address)return FUN_RADIO_UNSUPPORTED;
    uint32_t next=(destination&ctx->storage.netmask)==(ctx->storage.address&ctx->storage.netmask)?destination:ctx->storage.gateway;
    if(!next)return FUN_IPV4_NO_ROUTE;
    fun_ipv4_neighbor *entry=fun_ipv4_neighbor_find(ctx,next);
    if(entry && entry->state==FUN_IPV4_ARP_RESOLVED && now<entry->expires_us){fun_radio_move(mac,entry->mac,6);return 0;}
    if(!entry)entry=fun_ipv4_neighbor_space(ctx,now);
    if(!entry)return FUN_RADIO_CAPACITY;
    if(entry->address!=next || entry->state!=FUN_IPV4_ARP_WAITING || now>=entry->expires_us){
        fun_ipv4_neighbor zero={0};*entry=zero;
        entry->address=next;entry->state=FUN_IPV4_ARP_WAITING;entry->attempts=0;entry->next_us=now;entry->expires_us=deadline;
    } else if(deadline>entry->expires_us)entry->expires_us=deadline;
    if(now>=entry->next_us && entry->attempts<3){int result=fun_ipv4_arp_request(ctx,entry,now);if(result)return result;}
    return FUN_IPV4_ARP_PENDING;
}
static inline void fun_ipv4_ip_header(fun_ipv4 *ctx,uint8_t *ip,unsigned payload,unsigned protocol,uint32_t destination)
{
    ip[0]=0x45;ip[1]=0;fun_ipv4_put16(ip+2,(uint16_t)(20u+payload));fun_ipv4_put16(ip+4,ctx->identification++);
    fun_ipv4_put16(ip+6,0x4000);ip[8]=64;ip[9]=(uint8_t)protocol;fun_ipv4_put16(ip+10,0);
    fun_ipv4_put32(ip+12,ctx->storage.address);fun_ipv4_put32(ip+16,destination);
    fun_ipv4_put16(ip+10,fun_ipv4_checksum(ip,20));
}
static inline int fun_ipv4_udp_emit(fun_ipv4 *ctx,uint32_t destination,unsigned source_port,unsigned destination_port,
    const uint8_t *payload,unsigned bytes,uint64_t now,uint64_t deadline)
{
    if(!ctx || (!payload && bytes) || bytes>FUN_IPV4_UDP_MAX || source_port>65535 ||
       !destination_port || destination_port>65535 || now>=deadline)return FUN_RADIO_INVALID;
    uint8_t mac[6];int result=fun_ipv4_route(ctx,destination,now,deadline,mac);if(result)return result;
    fun_ipv4_tx_frame *slot=fun_ipv4_tx_reserve(ctx);if(!slot)return FUN_RADIO_CAPACITY;
    uint8_t *p=slot->frame;
    fun_radio_move(p+42,payload,bytes); /* copy before headers, including overlap */
    fun_ipv4_ethernet(p,mac,ctx->local_mac,0x800);
    fun_ipv4_ip_header(ctx,p+14,bytes+8,17,destination);uint8_t *udp=p+34;
    fun_ipv4_put16(udp,(uint16_t)source_port);fun_ipv4_put16(udp+2,(uint16_t)destination_port);
    fun_ipv4_put16(udp+4,(uint16_t)(8u+bytes));fun_ipv4_put16(udp+6,0);
    uint16_t checksum=fun_ipv4_udp_checksum(ctx->storage.address,destination,udp,8u+bytes);
    fun_ipv4_put16(udp+6,checksum?checksum:65535u);fun_ipv4_tx_commit(ctx,slot,42u+bytes,deadline);return 0;
}
static inline int fun_ipv4_udp_send(fun_ipv4 *ctx,uint32_t destination,unsigned source_port,unsigned destination_port,
    const uint8_t *payload,unsigned bytes,uint64_t now,uint64_t deadline)
{
    if(!ctx)return FUN_RADIO_INVALID;
    if(!ctx->storage.address)return FUN_IPV4_UNCONFIGURED;
    return fun_ipv4_udp_emit(ctx,destination,source_port,destination_port,payload,bytes,now,deadline);
}
static inline int fun_ipv4_dhcp_active(const fun_ipv4 *ctx)
{ return ctx->dhcp.state==1 || ctx->dhcp.state==2 || ctx->dhcp.state==4 || ctx->dhcp.state==5; }
static inline int fun_ipv4_dhcp_receive(fun_ipv4 *ctx,const uint8_t *packet,unsigned bytes,uint64_t now);
static inline int fun_ipv4_dhcp_poll(fun_ipv4 *ctx,uint64_t now);
static inline int fun_ipv4_receive_arp(fun_ipv4 *ctx,const uint8_t *p,unsigned bytes,uint64_t now)
{
    if(bytes<42)return FUN_RADIO_TRUNCATED;
    if(bytes>60)return FUN_RADIO_INVALID;
    if(fun_ipv4_be16(p+14)!=1 || fun_ipv4_be16(p+16)!=0x800 || p[18]!=6 || p[19]!=4)return FUN_RADIO_UNSUPPORTED;
    unsigned opcode=fun_ipv4_be16(p+20);if(opcode!=1 && opcode!=2)return FUN_RADIO_UNSUPPORTED;
    if(!fun_ipv4_mac_unicast(p+22) || !fun_radio_equal(p+6,p+22,6))return FUN_RADIO_INVALID;
    uint32_t source=fun_ipv4_be32(p+28),target=fun_ipv4_be32(p+38);
    if(!ctx->storage.address)return FUN_IPV4_FILTERED;
    if(source==ctx->storage.address && !fun_radio_equal(p+22,ctx->local_mac,6))return FUN_IPV4_CONFLICT;
    if(target!=ctx->storage.address)return FUN_IPV4_FILTERED;
    if(opcode==2 && !fun_radio_equal(p+32,ctx->local_mac,6))return FUN_IPV4_FILTERED;
    if(source && (!fun_ipv4_unicast(source) || (source&ctx->storage.netmask)!=(ctx->storage.address&ctx->storage.netmask) ||
       (~ctx->storage.netmask>1u && ((source&~ctx->storage.netmask)==0 || (source&~ctx->storage.netmask)==~ctx->storage.netmask))))return FUN_RADIO_INVALID;
    if(source){
        fun_ipv4_neighbor *entry=fun_ipv4_neighbor_find(ctx,source);
        if(opcode==2){
            /* Reject unsolicited ARP replies; require an active ARP_WAITING entry. */
            if(entry && entry->state==FUN_IPV4_ARP_WAITING){
                entry->state=FUN_IPV4_ARP_RESOLVED;fun_radio_move(entry->mac,p+22,6);
                entry->expires_us=fun_ipv4_later(now,ctx->storage.arp_lifetime_us);
            }
        }else if(opcode==1){
            int is_new=0;
            if(!entry){entry=fun_ipv4_neighbor_space(ctx,now);is_new=1;}
            if(entry && (is_new || entry->state!=FUN_IPV4_ARP_RESOLVED || now>=entry->expires_us)){
                entry->address=source;entry->state=FUN_IPV4_ARP_RESOLVED;
                fun_radio_move(entry->mac,p+22,6);
                entry->expires_us=fun_ipv4_later(now,ctx->storage.arp_lifetime_us);
            }
        }
    }
    if(opcode==1)return fun_ipv4_arp_emit(ctx,2,p+22,source,p+22,now,fun_ipv4_later(now,ctx->storage.arp_retry_us));
    return 0;
}
static inline int fun_ipv4_receive(fun_ipv4 *ctx,const uint8_t *frame,unsigned bytes,unsigned fcs_ok,uint64_t now)
{
    if(!ctx || !frame || fcs_ok>1u)return FUN_RADIO_INVALID;
    if(!fcs_ok)return FUN_RADIO_CRC;
    if(bytes<14)return FUN_RADIO_TRUNCATED;
    if(bytes>FUN_IPV4_FRAME_MAX || !fun_ipv4_mac_unicast(frame+6))return FUN_RADIO_INVALID;
    if(!fun_ipv4_mac_broadcast(frame) && !fun_radio_equal(frame,ctx->local_mac,6))return FUN_IPV4_FILTERED;
    unsigned ether_type=fun_ipv4_be16(frame+12);
    if(ether_type==0x806)return fun_ipv4_receive_arp(ctx,frame,bytes,now);
    if(ether_type!=0x800)return FUN_RADIO_UNSUPPORTED;
    if(bytes<34)return FUN_RADIO_TRUNCATED;
    const uint8_t *ip=frame+14;
    if(ip[0]!=0x45)return FUN_RADIO_UNSUPPORTED;
    unsigned total=fun_ipv4_be16(ip+2);
    if(total<20 || total>FUN_IPV4_MTU || total>bytes-14)return FUN_RADIO_TRUNCATED;
    if(bytes>14u+total && bytes>60u)return FUN_RADIO_INVALID;
    if(fun_ipv4_checksum(ip,20))return FUN_RADIO_CRC;
    if((fun_ipv4_be16(ip+6)&0xbfffu) || !ip[8])return FUN_RADIO_UNSUPPORTED;
    uint32_t source=fun_ipv4_be32(ip+12),destination=fun_ipv4_be32(ip+16);
    if(!fun_ipv4_unicast(source))return FUN_RADIO_INVALID;
    unsigned broadcast=destination==UINT32_MAX || fun_ipv4_directed_broadcast(ctx,destination);
    const uint8_t *body=ip+20;unsigned length=total-20;
    unsigned dhcp=fun_ipv4_dhcp_active(ctx) && ip[9]==17 && length>=8 && fun_ipv4_be16(body+2)==68;
    if((!ctx->storage.address || (!broadcast && destination!=ctx->storage.address)) && !dhcp)return FUN_IPV4_FILTERED;
    if(ip[9]==1){
        if(length<8)return FUN_RADIO_TRUNCATED;
        if(fun_ipv4_checksum(body,length))return FUN_RADIO_CRC;
        if(body[0]!=8 || body[1] || broadcast)return FUN_IPV4_FILTERED;
        fun_ipv4_tx_frame *slot=fun_ipv4_tx_reserve(ctx);if(!slot)return FUN_RADIO_CAPACITY;
        fun_ipv4_ethernet(slot->frame,frame+6,ctx->local_mac,0x800);
        fun_ipv4_ip_header(ctx,slot->frame+14,length,1,source);
        uint8_t *reply=slot->frame+34;fun_radio_move(reply,body,length);reply[0]=0;fun_ipv4_put16(reply+2,0);
        fun_ipv4_put16(reply+2,fun_ipv4_checksum(reply,length));
        fun_ipv4_tx_commit(ctx,slot,34u+length,fun_ipv4_later(now,ctx->storage.arp_retry_us));return 0;
    }
    if(ip[9]!=17)return FUN_RADIO_UNSUPPORTED;
    if(length<8 || fun_ipv4_be16(body+4)!=length)return FUN_RADIO_TRUNCATED;
    unsigned source_port=fun_ipv4_be16(body),port=fun_ipv4_be16(body+2),checksum=fun_ipv4_be16(body+6);
    if(!port)return FUN_RADIO_INVALID;
    if((!checksum && !ctx->storage.allow_udp_zero_checksum) || (checksum && fun_ipv4_udp_checksum(source,destination,body,length)))return FUN_RADIO_CRC;
    if(dhcp){
        if(source_port!=67)return FUN_IPV4_FILTERED;
        return fun_ipv4_dhcp_receive(ctx,body+8,length-8,now);
    }
    if(!fun_ipv4_port_bound(ctx,port))return FUN_IPV4_FILTERED;
    if(ctx->rx_count>=ctx->storage.rx_capacity)return FUN_RADIO_CAPACITY;
    fun_ipv4_udp_packet *packet=&ctx->storage.rx[ctx->rx_tail];
    packet->timestamp_us=now;packet->source=source;packet->destination=destination;
    packet->source_port=(uint16_t)source_port;packet->destination_port=(uint16_t)port;
    packet->bytes=(uint16_t)(length-8);packet->checksum_verified=(uint8_t)(checksum!=0);
    fun_radio_move(packet->payload,body+8,length-8);
    for(unsigned i=length-8;i<FUN_IPV4_UDP_MAX;++i)packet->payload[i]=0;
    if(++ctx->rx_tail==ctx->storage.rx_capacity)ctx->rx_tail=0;
    ++ctx->rx_count;return 0;
}
static inline int fun_ipv4_udp_pop(fun_ipv4 *ctx,fun_ipv4_udp_packet *packet)
{
    if(!ctx || !packet)return FUN_RADIO_INVALID;
    if(!ctx->rx_count)return FUN_IPV4_EMPTY;
    *packet=ctx->storage.rx[ctx->rx_head];if(++ctx->rx_head==ctx->storage.rx_capacity)ctx->rx_head=0;
    --ctx->rx_count;return 0;
}
static inline int fun_ipv4_poll(fun_ipv4 *ctx,uint64_t now)
{
    if(!ctx)return FUN_RADIO_INVALID;
    for(unsigned i=0;i<ctx->storage.neighbor_capacity;++i){
        fun_ipv4_neighbor *entry=&ctx->storage.neighbors[i];
        if(!entry->state)continue;
        if(now>=entry->expires_us || (entry->state==FUN_IPV4_ARP_WAITING && entry->attempts>=3 && now>=entry->next_us)){
            entry->state=FUN_IPV4_ARP_EMPTY;continue;
        }
        if(entry->state==FUN_IPV4_ARP_WAITING && now>=entry->next_us){int result=fun_ipv4_arp_request(ctx,entry,now);if(result)return result;}
    }
    return fun_ipv4_dhcp_poll(ctx,now);
}

/* DHCP client: DISCOVER/OFFER/REQUEST/ACK, renewal, rebinding, NAK and lease
 * expiry. Transaction IDs start with caller entropy; later transactions
 * increment it. Option6 retains the first DNS server for fun_dns.h.
 * No option-overload/concatenation, release,
 * persisted leases or ARP duplicate-address probing is implemented. Incoming
 * ARP address conflicts are reported separately as FUN_IPV4_CONFLICT. */
static inline void fun_ipv4_configure(fun_ipv4 *ctx,uint32_t ip,uint32_t mask,uint32_t gateway)
{
    if(ctx->storage.address==ip&&ctx->storage.netmask==mask&&ctx->storage.gateway==gateway)return;
    ctx->storage.address=ip;ctx->storage.netmask=mask;ctx->storage.gateway=gateway;
    if(!ip)ctx->dhcp.dns_server=0;
    ++ctx->generation; /* old queued frames expire; borrowed DMA stays intact */
    for(unsigned i=0;i<ctx->storage.neighbor_capacity;++i)ctx->storage.neighbors[i].state=FUN_IPV4_ARP_EMPTY;
}
static inline uint32_t fun_ipv4_dhcp_next_xid(fun_ipv4_dhcp_client *d)
{
    uint32_t x=d->random_state;if(!x)x=0x9e3779b9u;
    x^=x<<13;x^=x>>17;x^=x<<5;d->random_state=x;
    return x?x:1u;
}
static inline void fun_ipv4_dhcp_seed(fun_ipv4 *ctx,uint32_t entropy)
{
    if(!ctx)return;
    ctx->dhcp.random_state^=entropy^0x9e3779b9u;
    if(!ctx->dhcp.random_state)ctx->dhcp.random_state=1u;
}
static inline int fun_ipv4_dhcp_start(fun_ipv4 *ctx,uint32_t xid,uint64_t now,uint64_t deadline)
{
    if(!ctx || now>=deadline)return FUN_RADIO_INVALID;
    if(ctx->tx_count)return FUN_IPV4_BUSY;
    fun_ipv4_dhcp_client client={0};client.xid=xid;client.started_us=now;
    client.next_us=now;client.deadline_us=deadline;client.timeout_us=deadline-now;
    client.random_state=ctx->dhcp.random_state^xid^fun_ipv4_be32(ctx->local_mac+2)^0x9e3779b9u;
    if(!client.random_state)client.random_state=1;
    client.state=FUN_IPV4_DHCP_SELECTING;ctx->dhcp=client;fun_ipv4_configure(ctx,0,0,0);return 0;
}
static inline int fun_ipv4_dhcp_stop(fun_ipv4 *ctx,unsigned clear_address)
{
    if(!ctx || clear_address>1)return FUN_RADIO_INVALID;
    ctx->dhcp.state=FUN_IPV4_DHCP_STOPPED;
    if(clear_address)fun_ipv4_configure(ctx,0,0,0);
    return 0;
}
/* A physical link loss revokes the address/lease, queued RX and ARP state.
 * Every queued TX belongs to the old link, even if DHCP had no address yet.
 * A borrowed frame stays byte-for-byte intact: return BUSY until its caller
 * completes/aborts DMA and releases it, then call again to finish flushing.
 * Do not start a new DHCP transaction until this returns0. */
static inline int fun_ipv4_link_reset(fun_ipv4 *ctx)
{
    if(!ctx)return FUN_RADIO_INVALID;
    uint32_t generation=ctx->generation;fun_ipv4_dhcp_client empty={0};
    ctx->dhcp=empty;fun_ipv4_configure(ctx,0,0,0);
    if(ctx->generation==generation)++ctx->generation;
    for(unsigned i=0;i<ctx->storage.neighbor_capacity;++i)ctx->storage.neighbors[i].state=FUN_IPV4_ARP_EMPTY;
    ctx->rx_head=ctx->rx_tail=ctx->rx_count=0;
    if(ctx->tx_borrowed)return FUN_IPV4_BUSY;
    while(ctx->tx_count){fun_ipv4_tx_drop(ctx);++ctx->tx_expired;}
    return 0;
}
typedef struct {
    uint32_t server,mask,gateway,lease,t1,t2,dns;
    unsigned message,seen;
} fun_ipv4_dhcp_options;
static inline int fun_ipv4_dhcp_parse_options(const uint8_t *p,unsigned length,fun_ipv4_dhcp_options *out)
{
    fun_ipv4_dhcp_options next={0};unsigned index=0,ended=0;
    while(index<length){
        unsigned code=p[index++];if(!code)continue;
        if(code==255){ended=1;break;}
        if(index>=length)return FUN_RADIO_TRUNCATED;
        unsigned n=p[index++];if(n>length-index)return FUN_RADIO_TRUNCATED;
        unsigned bit=code==53?1u:code==54?2u:code==1?4u:code==3?8u:code==51?16u:code==58?32u:code==59?64u:code==6?128u:0;
        if(code==52)return FUN_RADIO_UNSUPPORTED;
        if(bit){
            if(next.seen&bit)return FUN_RADIO_INVALID;
            next.seen|=bit;
            if(code==53){if(n!=1)return FUN_RADIO_INVALID;next.message=p[index];}
            else {
                if((code!=3 && code!=6 && n!=4) || ((code==3 || code==6) && (n<4 || n%4)))return FUN_RADIO_INVALID;
                uint32_t value=fun_ipv4_be32(p+index);
                if(code==54)next.server=value;else if(code==1)next.mask=value;
                else if(code==3)next.gateway=value;else if(code==51)next.lease=value;
                else if(code==58)next.t1=value;else if(code==59)next.t2=value;
                else {if(!fun_ipv4_unicast(value))return FUN_RADIO_INVALID;next.dns=value;}
            }
        }
        index+=n;
    }
    if(!ended || (next.seen&3u)!=3u || !fun_ipv4_unicast(next.server))return FUN_RADIO_INVALID;
    *out=next;return 0;
}
static inline int fun_ipv4_dhcp_receive(fun_ipv4 *ctx,const uint8_t *packet,unsigned bytes,uint64_t now)
{
    if(bytes<240)return FUN_RADIO_TRUNCATED;
    if(packet[0]!=2 || packet[1]!=1 || packet[2]!=6 || fun_ipv4_be32(packet+4)!=ctx->dhcp.xid ||
       !fun_radio_equal(packet+28,ctx->local_mac,6) || fun_ipv4_be32(packet+236)!=0x63825363u)return FUN_IPV4_FILTERED;
    fun_ipv4_dhcp_options options;int error=fun_ipv4_dhcp_parse_options(packet+240,bytes-240,&options);if(error)return error;
    fun_ipv4_dhcp_client *d=&ctx->dhcp;
    if(now>=d->deadline_us)return FUN_IPV4_FILTERED;
    uint32_t offered=fun_ipv4_be32(packet+16);
    if(options.message==2){
        if(d->state!=FUN_IPV4_DHCP_SELECTING || !fun_ipv4_unicast(offered))return FUN_IPV4_FILTERED;
        if((options.seen&4u) && !fun_ipv4_address_config_valid(offered,options.mask,options.gateway))return FUN_RADIO_INVALID;
        d->offered=offered;d->offered_mask=options.mask;d->offered_gateway=options.gateway;d->offered_dns=options.dns;d->server=options.server;
        d->state=FUN_IPV4_DHCP_REQUESTING;d->attempts=0;d->request_started=0;d->next_us=now;return 0;
    }
    if(d->state!=FUN_IPV4_DHCP_REQUESTING && d->state!=FUN_IPV4_DHCP_RENEWING && d->state!=FUN_IPV4_DHCP_REBINDING)return FUN_IPV4_FILTERED;
    if(d->state!=FUN_IPV4_DHCP_REBINDING && options.server!=d->server)return FUN_IPV4_FILTERED;
    if(options.message==6){
        if(options.server!=d->server)return FUN_IPV4_FILTERED;
        fun_ipv4_configure(ctx,0,0,0);d->state=FUN_IPV4_DHCP_SELECTING;d->offered=0;d->offered_mask=0;d->offered_gateway=0;d->offered_dns=0;
        d->xid=fun_ipv4_dhcp_next_xid(d);d->started_us=now;d->next_us=fun_ipv4_later(now,1000000u);d->deadline_us=fun_ipv4_later(now,d->timeout_us);d->attempts=0;return 0;
    }
    if(options.message!=5)return FUN_IPV4_FILTERED;
    if(!(options.seen&16u) || !options.lease || !d->request_started)return FUN_RADIO_INVALID;
    if(d->state==FUN_IPV4_DHCP_REQUESTING && offered!=d->offered)return FUN_IPV4_FILTERED;
    if(!offered)offered=ctx->storage.address;
    uint32_t mask=options.seen&4u?options.mask:(d->state==FUN_IPV4_DHCP_REQUESTING?d->offered_mask:ctx->storage.netmask);
    uint32_t gateway=options.seen&8u?options.gateway:(d->state==FUN_IPV4_DHCP_REQUESTING?d->offered_gateway:ctx->storage.gateway);
    if(!fun_ipv4_address_config_valid(offered,mask,gateway))return FUN_RADIO_INVALID;
    uint64_t lease=(uint64_t)options.lease*1000000u;
    uint64_t t1=options.seen&32u?(uint64_t)options.t1*1000000u:lease/2u;
    uint64_t t2=options.seen&64u?(uint64_t)options.t2*1000000u:lease*7u/8u;
    if(!t1 || t1>=t2 || t2>=lease)return FUN_RADIO_INVALID;
    /* RFC 2131: lease time is measured from the DHCPREQUEST, not its ACK.
     * Queue-admission time is conservative if the MAC sends it later. */
    if(options.lease!=UINT32_MAX && now>=fun_ipv4_later(d->request_us,lease))return FUN_RADIO_INVALID;
    fun_ipv4_configure(ctx,offered,mask,gateway);
    d->dns_server=options.seen&128u?options.dns:(d->state==FUN_IPV4_DHCP_REQUESTING?d->offered_dns:d->dns_server);
    d->server=options.server;d->state=FUN_IPV4_DHCP_BOUND;
    d->renew_us=fun_ipv4_later(d->request_us,t1);d->rebind_us=fun_ipv4_later(d->request_us,t2);d->expires_us=fun_ipv4_later(d->request_us,lease);
    if(options.lease==UINT32_MAX)d->renew_us=d->rebind_us=d->expires_us=UINT64_MAX;
    d->attempts=0;return 0;
}
static inline int fun_ipv4_dhcp_emit(fun_ipv4 *ctx,uint64_t now)
{
    uint8_t packet[300]={0};fun_ipv4_dhcp_client *d=&ctx->dhcp;
    unsigned renewing=d->state==FUN_IPV4_DHCP_RENEWING || d->state==FUN_IPV4_DHCP_REBINDING;
    packet[0]=1;packet[1]=1;packet[2]=6;fun_ipv4_put32(packet+4,d->xid);
    uint64_t seconds=(now-d->started_us)/1000000u;fun_ipv4_put16(packet+8,(uint16_t)(seconds>65535?65535:seconds));
    fun_ipv4_put16(packet+10,renewing?0:0x8000);if(renewing)fun_ipv4_put32(packet+12,ctx->storage.address);
    fun_radio_move(packet+28,ctx->local_mac,6);fun_ipv4_put32(packet+236,0x63825363u);
    unsigned i=240;packet[i++]=53;packet[i++]=1;packet[i++]=(uint8_t)(d->state==FUN_IPV4_DHCP_SELECTING?1:3);
    packet[i++]=61;packet[i++]=7;packet[i++]=1;fun_radio_move(packet+i,ctx->local_mac,6);i+=6;
    if(d->state==FUN_IPV4_DHCP_REQUESTING){
        packet[i++]=50;packet[i++]=4;fun_ipv4_put32(packet+i,d->offered);i+=4;
        packet[i++]=54;packet[i++]=4;fun_ipv4_put32(packet+i,d->server);i+=4;
    }
    packet[i++]=55;packet[i++]=6;packet[i++]=1;packet[i++]=3;packet[i++]=6;packet[i++]=51;packet[i++]=58;packet[i++]=59;
    packet[i++]=57;packet[i++]=2;fun_ipv4_put16(packet+i,576);i+=2;packet[i]=255;
    uint32_t destination=d->state==FUN_IPV4_DHCP_RENEWING?d->server:UINT32_MAX;
    uint64_t deadline=fun_ipv4_later(now,2000000u);if(deadline>d->deadline_us)deadline=d->deadline_us;
    int result=fun_ipv4_udp_emit(ctx,destination,68,67,packet,sizeof packet,now,deadline);
    if(!result && d->state!=FUN_IPV4_DHCP_SELECTING && !d->request_started){d->request_us=now;d->request_started=1;}
    return result;
}
static inline int fun_ipv4_dhcp_poll(fun_ipv4 *ctx,uint64_t now)
{
    fun_ipv4_dhcp_client *d=&ctx->dhcp;
    if(d->state==FUN_IPV4_DHCP_STOPPED || d->state==FUN_IPV4_DHCP_FAILED)return 0;
    if((d->state==3 || d->state==4 || d->state==5) && now>=d->expires_us){
        fun_ipv4_configure(ctx,0,0,0);d->state=FUN_IPV4_DHCP_SELECTING;d->server=0;d->offered=0;d->offered_mask=0;d->offered_gateway=0;d->offered_dns=0;
        d->xid=fun_ipv4_dhcp_next_xid(d);d->started_us=now;d->deadline_us=fun_ipv4_later(now,d->timeout_us);d->next_us=now;d->attempts=0;d->request_started=0;
    } else if((d->state==3 || d->state==4) && now>=d->rebind_us){
        if(d->state==3)d->xid=fun_ipv4_dhcp_next_xid(d);
        d->state=FUN_IPV4_DHCP_REBINDING;d->deadline_us=d->expires_us;d->started_us=now;d->next_us=now;d->attempts=0;d->request_started=0;
    } else if(d->state==3 && now>=d->renew_us){
        d->state=FUN_IPV4_DHCP_RENEWING;d->deadline_us=d->rebind_us;d->started_us=now;d->next_us=now;d->attempts=0;d->request_started=0;d->xid=fun_ipv4_dhcp_next_xid(d);
    }
    if(d->state==FUN_IPV4_DHCP_BOUND)return 0;
    if(now>=d->deadline_us){d->state=FUN_IPV4_DHCP_FAILED;fun_ipv4_configure(ctx,0,0,0);return 0;}
    if(now<d->next_us)return 0;
    int result=fun_ipv4_dhcp_emit(ctx,now);
    if(result==FUN_IPV4_ARP_PENDING){d->next_us=fun_ipv4_later(now,ctx->storage.arp_retry_us);return 0;}
    if(result)return result;
    uint64_t interval;
    if(d->state==FUN_IPV4_DHCP_RENEWING || d->state==FUN_IPV4_DHCP_REBINDING){
        interval=(d->deadline_us-now)/2u;if(interval<60000000u)interval=60000000u;
    } else {
        /* RFC 2131 initial 4 s, doubling to 64 s, randomized by +/-1s. Caller
         * supplies transaction entropy; this PRNG is not a security source. */
        uint32_t x=d->random_state;x^=x<<13;x^=x>>17;x^=x<<5;d->random_state=x;
        unsigned exponent=d->attempts<4u?d->attempts:4u;
        interval=((uint64_t)4000000u<<exponent)-1000000u+x%2000001u;
    }
    d->next_us=fun_ipv4_later(now,interval);++d->attempts;return 0;
}
#endif

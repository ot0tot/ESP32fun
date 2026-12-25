/* SPDX-License-Identifier: MIT */
#ifndef FUN_TCP_H
#define FUN_TCP_H
#include "fun_ipv4.h"
/* Bounded active-open IPv4/TCP stream endpoint, one connection per context.
 * Caller owns disjoint TX/RX byte arrays, IP queue and serialized dispatch.
 * Connect/write/close copy/retain stream state; poll queues actual Ethernet
 * segments. Drain the IP queue separately through the MAC. No heap or IRQ.
 * Stop-and-wait (one MSS in flight) bounds congestion and memory. Immediate
 * cumulative ACK, RFC6298 RTT/Karn/backoff, checksum/options/sequence checks,
 * flow control, graceful FIN and120s TIME_WAIT. Out-of-order data is discarded
 * and ACKed for retransmission. No passive listen, simultaneous open, SACK,
 * TCP Fast Open, urgent data, timestamps, window scaling, keepalive or TLS.
 * On reset/failure queued copies expire; a MAC-borrowed IP frame still needs
 * caller cancellation/draining before its buffer may be released/reused.
 * A zero peer window pauses writes; a blocked write requests bounded persist
 * probes to recover a lost window update. Caller deadline bounds the socket.
 * No full POSIX socket or high-throughput TCP conformance claim. RFC9293/6298
 * consulted for protocol behavior; no RFC text/code copied into this source. */
enum {FUN_TCP_CLOSED=0,FUN_TCP_SYN_SENT=1,FUN_TCP_ESTABLISHED=2,
      FUN_TCP_FIN_WAIT1=3,FUN_TCP_FIN_WAIT2=4,FUN_TCP_CLOSE_WAIT=5,
      FUN_TCP_CLOSING=6,FUN_TCP_LAST_ACK=7,FUN_TCP_TIME_WAIT=8,FUN_TCP_FAILED=9};
enum {FUN_TCP_TIMEOUT=-10,FUN_TCP_RESET=-11,FUN_TCP_STATE=-12};
enum {FUN_TCP_FIN=1,FUN_TCP_SYN=2,FUN_TCP_RST=4,FUN_TCP_PSH=8,FUN_TCP_ACK=16};
typedef struct {
    fun_ipv4 *ip;uint8_t *tx,*rx;unsigned tx_capacity,rx_capacity,max_attempts;
} fun_tcp_config;
typedef struct {
    fun_tcp_config config;unsigned state,tx_bytes,rx_bytes,peer_mss,peer_window;
    unsigned outstanding,tx_flags,attempts,sent,rtt_ambiguous,ack_pending,peer_fin,rtt_valid,persist_requested;
    uint8_t probe_byte;
    uint16_t local_port,remote_port;uint32_t local_ip,remote_ip,generation;
    uint32_t snd_una,snd_nxt,rcv_nxt,tx_seq;
    uint64_t deadline_us,next_us,first_sent_us,timewait_us,rto_us,srtt_us,rttvar_us,persist_us,persist_interval_us;
    int error;
} fun_tcp;
static inline int fun_tcp_before(uint32_t a,uint32_t b)
{return a!=b&&((a-b)&0x80000000u)!=0;}
static inline uint16_t fun_tcp_checksum(uint32_t source,uint32_t destination,const uint8_t *tcp,unsigned bytes)
{
    uint32_t sum=(source>>16)+(source&65535u)+(destination>>16)+(destination&65535u)+6u+bytes;
    return fun_ipv4_sum_finish(fun_ipv4_sum(tcp,bytes,sum));
}
static inline int fun_tcp_init(fun_tcp *ctx,const fun_tcp_config *config)
{
    if(!ctx||!config||!config->ip||!config->tx||!config->rx||
       !config->tx_capacity||config->tx_capacity>1460u||!config->rx_capacity||
       config->rx_capacity>65535u||!config->max_attempts||config->max_attempts>12u)return FUN_RADIO_INVALID;
    fun_tcp next={0};next.config=*config;next.peer_mss=536;next.rto_us=1000000;*ctx=next;return 0;
}
static inline int fun_tcp_connect(fun_tcp *ctx,uint32_t destination,unsigned local_port,unsigned remote_port,
                                   uint32_t initial_sequence,uint64_t now,uint64_t deadline)
{
    if(!ctx||!ctx->config.ip||!fun_ipv4_unicast(destination)||!local_port||local_port>65535u||
       !remote_port||remote_port>65535u||now>=deadline)return FUN_RADIO_INVALID;
    if(ctx->state!=FUN_TCP_CLOSED)return FUN_TCP_STATE;
    if(!ctx->config.ip->storage.address)return FUN_IPV4_UNCONFIGURED;
    ctx->local_ip=ctx->config.ip->storage.address;ctx->remote_ip=destination;
    ctx->generation=ctx->config.ip->generation;ctx->local_port=(uint16_t)local_port;ctx->remote_port=(uint16_t)remote_port;
    ctx->snd_una=ctx->tx_seq=initial_sequence;ctx->snd_nxt=initial_sequence+1u;
    ctx->rcv_nxt=0;ctx->tx_flags=FUN_TCP_SYN;ctx->tx_bytes=ctx->rx_bytes=0;
    ctx->outstanding=1;ctx->attempts=ctx->sent=ctx->rtt_ambiguous=ctx->ack_pending=ctx->peer_fin=ctx->rtt_valid=ctx->persist_requested=0;ctx->probe_byte=0;
    ctx->peer_mss=536;ctx->peer_window=0;ctx->rto_us=1000000;
    ctx->deadline_us=deadline;ctx->next_us=now;ctx->state=FUN_TCP_SYN_SENT;ctx->error=0;return 0;
}
static inline int fun_tcp_deadline(fun_tcp *ctx,uint64_t now,uint64_t deadline)
{if(!ctx||now>=deadline)return FUN_RADIO_INVALID;ctx->deadline_us=deadline;return 0;}
/* Expire this tuple's queued copies without touching an IP frame borrowed
 * by the backend. The caller remains responsible for cancelling live DMA. */
static inline void fun_tcp_cancel_queued(fun_tcp *ctx)
{
    fun_ipv4 *ip=ctx->config.ip;
    for(unsigned k=0,index=ip->tx_head;k<ip->tx_count;++k){
        fun_ipv4_tx_frame *slot=&ip->storage.tx[index];const uint8_t *p=slot->frame;
        if(!(k==0&&ip->tx_borrowed)&&slot->bytes>=54u&&fun_ipv4_be16(p+12)==0x800u&&p[23]==6u&&
           fun_ipv4_be32(p+26)==ctx->local_ip&&fun_ipv4_be32(p+30)==ctx->remote_ip&&
           fun_ipv4_be16(p+34)==ctx->local_port&&fun_ipv4_be16(p+36)==ctx->remote_port)slot->deadline_us=0;
        if(++index==ip->storage.tx_capacity)index=0;
    }
}
static inline int fun_tcp_fail(fun_tcp *ctx,int error)
{fun_tcp_cancel_queued(ctx);ctx->state=FUN_TCP_FAILED;ctx->error=error;ctx->outstanding=ctx->sent=ctx->rtt_ambiguous=ctx->ack_pending=ctx->persist_requested=0;return error;}
static inline int fun_tcp_emit(fun_tcp *ctx,unsigned flags,uint32_t sequence,
    const uint8_t *payload,unsigned bytes,uint64_t now)
{
    uint8_t mac[6];fun_ipv4 *ip=ctx->config.ip;
    int result=fun_ipv4_route(ip,ctx->remote_ip,now,ctx->deadline_us,mac);if(result)return result;
    fun_ipv4_tx_frame *slot=fun_ipv4_tx_reserve(ip);if(!slot)return FUN_RADIO_CAPACITY;
    unsigned header=(flags&FUN_TCP_SYN)?24u:20u;uint8_t *p=slot->frame,*tcp=p+34;
    fun_radio_move(tcp+header,payload,bytes);
    fun_ipv4_ethernet(p,mac,ip->local_mac,0x800);fun_ipv4_ip_header(ip,p+14,header+bytes,6,ctx->remote_ip);
    for(unsigned i=0;i<header;++i)tcp[i]=0;
    fun_ipv4_put16(tcp,ctx->local_port);fun_ipv4_put16(tcp+2,ctx->remote_port);
    fun_ipv4_put32(tcp+4,sequence);fun_ipv4_put32(tcp+8,(flags&FUN_TCP_ACK)?ctx->rcv_nxt:0);
    tcp[12]=(uint8_t)(header<<2);tcp[13]=(uint8_t)flags;
    fun_ipv4_put16(tcp+14,(uint16_t)(ctx->config.rx_capacity-ctx->rx_bytes));
    if(flags&FUN_TCP_SYN){tcp[20]=2;tcp[21]=4;unsigned mss=ctx->config.rx_capacity<1460u?ctx->config.rx_capacity:1460u;fun_ipv4_put16(tcp+22,(uint16_t)mss);}
    fun_ipv4_put16(tcp+16,fun_tcp_checksum(ctx->local_ip,ctx->remote_ip,tcp,header+bytes));
    fun_ipv4_tx_commit(ip,slot,34u+header+bytes,ctx->deadline_us);return 0;
}
static inline void fun_tcp_rtt(fun_tcp *ctx,uint64_t sample)
{
    if(!sample)sample=1;
    if(!ctx->rtt_valid){ctx->srtt_us=sample;ctx->rttvar_us=sample/2;ctx->rtt_valid=1;}
    else{uint64_t difference=ctx->srtt_us>sample?ctx->srtt_us-sample:sample-ctx->srtt_us;
        ctx->rttvar_us=(3u*ctx->rttvar_us+difference)/4u;ctx->srtt_us=(7u*ctx->srtt_us+sample)/8u;}
    uint64_t variance=4u*ctx->rttvar_us;if(variance<1000u)variance=1000u;
    uint64_t rto=fun_ipv4_later(ctx->srtt_us,variance);ctx->rto_us=rto<1000000u?1000000u:rto>60000000u?60000000u:rto;
}
static inline int fun_tcp_poll(fun_tcp *ctx,uint64_t now)
{
    if(!ctx||!ctx->config.ip)return FUN_RADIO_INVALID;
    if(ctx->state==FUN_TCP_FAILED)return ctx->error;
    if(ctx->state==FUN_TCP_CLOSED)return 0;
    if(ctx->state==FUN_TCP_TIME_WAIT){if(now>=ctx->timewait_us){ctx->state=FUN_TCP_CLOSED;ctx->ack_pending=0;return 0;}}
    else if(now>=ctx->deadline_us)return fun_tcp_fail(ctx,FUN_TCP_TIMEOUT);
    if(ctx->local_ip!=ctx->config.ip->storage.address||ctx->generation!=ctx->config.ip->generation)
        return fun_tcp_fail(ctx,FUN_IPV4_UNCONFIGURED);
    if(ctx->outstanding&&now>=ctx->next_us){
        if(ctx->attempts>=ctx->config.max_attempts)return fun_tcp_fail(ctx,FUN_TCP_TIMEOUT);
        int result=fun_tcp_emit(ctx,ctx->tx_flags,ctx->tx_seq,ctx->config.tx,ctx->tx_bytes,now);
        if(result)return result;
        if(!ctx->sent){ctx->first_sent_us=now;ctx->sent=1;}
        else ctx->rtt_ambiguous=1;
        if(ctx->attempts)ctx->rto_us=ctx->rto_us<30000000u?ctx->rto_us*2u:60000000u;
        ++ctx->attempts;ctx->next_us=fun_ipv4_later(now,ctx->rto_us);
        if(ctx->tx_flags&FUN_TCP_ACK)ctx->ack_pending=0;
        return 0;
    }
    if(ctx->persist_requested&&!ctx->peer_window&&!ctx->outstanding&&
       (ctx->state==FUN_TCP_ESTABLISHED||ctx->state==FUN_TCP_CLOSE_WAIT)&&now>=ctx->persist_us){
        /* One already-consumed sequence octet, not unsent application bytes.
         * Peer rejects it as old/outside its zero window and reports its ACK
         * and current window. No ACK or stream sequence progress is invented. */
        int result=fun_tcp_emit(ctx,FUN_TCP_ACK,ctx->snd_una-1u,&ctx->probe_byte,1,now);
        if(result)return result;
        ctx->persist_us=fun_ipv4_later(now,ctx->persist_interval_us);
        ctx->persist_interval_us=ctx->persist_interval_us<30000000u?ctx->persist_interval_us*2u:60000000u;
        ctx->ack_pending=0;return 0;
    }
    if(ctx->ack_pending){int result=fun_tcp_emit(ctx,FUN_TCP_ACK,ctx->snd_nxt,NULL,0,now);if(!result)ctx->ack_pending=0;return result;}
    return 0;
}
static inline unsigned fun_tcp_write_capacity(const fun_tcp *ctx)
{
    if(!ctx||ctx->outstanding||(ctx->state!=FUN_TCP_ESTABLISHED&&ctx->state!=FUN_TCP_CLOSE_WAIT))return 0;
    unsigned n=ctx->peer_mss<ctx->config.tx_capacity?ctx->peer_mss:ctx->config.tx_capacity;
    return n<ctx->peer_window?n:ctx->peer_window;
}
/* Positive return is bytes copied into the caller TX buffer, not MAC delivery.
 * No more data is admitted until the peer cumulatively ACKs this segment. */
static inline int fun_tcp_write(fun_tcp *ctx,const uint8_t *payload,unsigned bytes,uint64_t now)
{
    if(!ctx||(!payload&&bytes)||!bytes)return FUN_RADIO_INVALID;
    if(ctx->state!=FUN_TCP_ESTABLISHED&&ctx->state!=FUN_TCP_CLOSE_WAIT)return FUN_TCP_STATE;
    if(now>=ctx->deadline_us)return fun_tcp_fail(ctx,FUN_TCP_TIMEOUT);
    if(bytes>fun_tcp_write_capacity(ctx)){
        if(!ctx->peer_window&&!ctx->outstanding&&!ctx->persist_requested){
            ctx->persist_requested=1;ctx->persist_interval_us=ctx->rto_us;
            ctx->persist_us=fun_ipv4_later(now,ctx->persist_interval_us);
        }
        return FUN_IPV4_BUSY;
    }
    fun_radio_move(ctx->config.tx,payload,bytes);ctx->tx_bytes=bytes;ctx->tx_seq=ctx->snd_nxt;ctx->snd_nxt+=bytes;
    ctx->outstanding=1;ctx->tx_flags=FUN_TCP_ACK|FUN_TCP_PSH;ctx->attempts=ctx->sent=ctx->rtt_ambiguous=0;ctx->next_us=now;return (int)bytes;
}
static inline int fun_tcp_read(fun_tcp *ctx,uint8_t *out,unsigned capacity)
{
    if(!ctx||(!out&&capacity))return FUN_RADIO_INVALID;
    unsigned n=ctx->rx_bytes<capacity?ctx->rx_bytes:capacity;
    fun_radio_move(out,ctx->config.rx,n);fun_radio_move(ctx->config.rx,ctx->config.rx+n,ctx->rx_bytes-n);
    ctx->rx_bytes-=n;if(n&&ctx->state!=FUN_TCP_CLOSED&&ctx->state!=FUN_TCP_FAILED)ctx->ack_pending=1;return (int)n;
}
static inline int fun_tcp_eof(const fun_tcp *ctx){return ctx&&ctx->peer_fin&&!ctx->rx_bytes;}
static inline int fun_tcp_close(fun_tcp *ctx,uint64_t now)
{
    if(!ctx)return FUN_RADIO_INVALID;
    if(ctx->state!=FUN_TCP_ESTABLISHED&&ctx->state!=FUN_TCP_CLOSE_WAIT)return FUN_TCP_STATE;
    if(ctx->outstanding)return FUN_IPV4_BUSY;
    if(now>=ctx->deadline_us)return fun_tcp_fail(ctx,FUN_TCP_TIMEOUT);
    ctx->state=ctx->state==FUN_TCP_ESTABLISHED?FUN_TCP_FIN_WAIT1:FUN_TCP_LAST_ACK;
    ctx->tx_seq=ctx->snd_nxt++;ctx->tx_bytes=0;ctx->tx_flags=FUN_TCP_FIN|FUN_TCP_ACK;
    ctx->outstanding=1;ctx->attempts=ctx->sent=ctx->rtt_ambiguous=0;ctx->persist_requested=0;ctx->next_us=now;return 0;
}
static inline void fun_tcp_timewait(fun_tcp *ctx,uint64_t now)
{ctx->state=FUN_TCP_TIME_WAIT;ctx->persist_requested=0;ctx->timewait_us=fun_ipv4_later(now,120000000u);if(ctx->deadline_us<ctx->timewait_us)ctx->deadline_us=ctx->timewait_us;}
/* FCS/CCMP checked by backend, Ethernet padding permitted only to60 bytes.
 * Caller dispatches protocol6 here; other protocols go to fun_ipv4_receive. */
static inline int fun_tcp_receive(fun_tcp *ctx,const uint8_t *frame,unsigned bytes,unsigned fcs_ok,uint64_t now)
{
    if(!ctx||!ctx->config.ip||!frame||fcs_ok>1u)return FUN_RADIO_INVALID;
    if(!fcs_ok)return FUN_RADIO_CRC;
    if(bytes<54u)return FUN_RADIO_TRUNCATED;
    fun_ipv4 *ip=ctx->config.ip;
    if(bytes>FUN_IPV4_FRAME_MAX||!fun_ipv4_mac_unicast(frame+6))return FUN_RADIO_INVALID;
    if(!fun_radio_equal(frame,ip->local_mac,6)||fun_ipv4_be16(frame+12)!=0x800)return FUN_IPV4_FILTERED;
    const uint8_t *p=frame+14;unsigned total=fun_ipv4_be16(p+2);
    if(p[0]!=0x45||p[9]!=6||(fun_ipv4_be16(p+6)&0xbfffu)||!p[8])return FUN_RADIO_UNSUPPORTED;
    if(total<40u||total>1500u||total>bytes-14u)return FUN_RADIO_TRUNCATED;
    if(bytes>14u+total&&bytes>60u)return FUN_RADIO_INVALID;
    if(fun_ipv4_checksum(p,20))return FUN_RADIO_CRC;
    if(ctx->state==FUN_TCP_CLOSED||ctx->state==FUN_TCP_FAILED||fun_ipv4_be32(p+12)!=ctx->remote_ip||
       fun_ipv4_be32(p+16)!=ctx->local_ip)return FUN_IPV4_FILTERED;
    if(ctx->local_ip!=ip->storage.address||ctx->generation!=ip->generation)return fun_tcp_fail(ctx,FUN_IPV4_UNCONFIGURED);
    const uint8_t *tcp=p+20;unsigned length=total-20u;
    if(fun_ipv4_be16(tcp)!=ctx->remote_port||fun_ipv4_be16(tcp+2)!=ctx->local_port)return FUN_IPV4_FILTERED;
    if(fun_tcp_checksum(ctx->remote_ip,ctx->local_ip,tcp,length))return FUN_RADIO_CRC;
    unsigned header=(tcp[12]>>4)*4u;if(header<20u||header>length)return FUN_RADIO_TRUNCATED;
    if((tcp[12]&15u)||(tcp[13]&32u))return FUN_RADIO_UNSUPPORTED;
    unsigned peer_mss=536;
    for(unsigned at=20;at<header;){
        unsigned kind=tcp[at++];if(!kind)break;if(kind==1)continue;
        if(at>=header)return FUN_RADIO_TRUNCATED;
        unsigned n=tcp[at++];if(n<2u||n-2u>header-at)return FUN_RADIO_TRUNCATED;
        if(kind==2u){if(n!=4u||!(tcp[13]&FUN_TCP_SYN))return FUN_RADIO_INVALID;peer_mss=fun_ipv4_be16(tcp+at);if(!peer_mss)return FUN_RADIO_INVALID;}
        at+=n-2u;
    }
    unsigned flags=tcp[13],payload_bytes=length-header;
    uint32_t seq=fun_ipv4_be32(tcp+4),ack=fun_ipv4_be32(tcp+8);
    if(ctx->state==FUN_TCP_SYN_SENT){
        if(flags&FUN_TCP_RST){if((flags&FUN_TCP_ACK)&&ack==ctx->snd_nxt)return fun_tcp_fail(ctx,FUN_TCP_RESET);return FUN_IPV4_FILTERED;}
        if((flags&(FUN_TCP_SYN|FUN_TCP_ACK|FUN_TCP_FIN))!=(FUN_TCP_SYN|FUN_TCP_ACK)||ack!=ctx->snd_nxt||!ctx->attempts)return FUN_IPV4_FILTERED;
        ctx->rcv_nxt=seq+1u;ctx->snd_una=ack;ctx->peer_mss=peer_mss;ctx->peer_window=fun_ipv4_be16(tcp+14);
        if(ctx->attempts==1u)fun_tcp_rtt(ctx,now-ctx->first_sent_us);else if(ctx->rto_us<3000000u)ctx->rto_us=3000000u;
        ctx->outstanding=0;ctx->tx_bytes=0;ctx->sent=ctx->rtt_ambiguous=0;ctx->state=FUN_TCP_ESTABLISHED;ctx->ack_pending=1;
        if(payload_bytes){unsigned n=payload_bytes<ctx->config.rx_capacity?payload_bytes:ctx->config.rx_capacity;
            fun_radio_move(ctx->config.rx,tcp+header,n);ctx->rx_bytes=n;ctx->rcv_nxt+=n;}
        return 0;
    }
    if(ctx->state==FUN_TCP_TIME_WAIT){
        if(flags&FUN_TCP_RST)return 0; /* RFC 1337 / 9293: ignore RST in TIME_WAIT */
        ctx->ack_pending=1;
        if((flags&FUN_TCP_FIN)&&seq+payload_bytes+1u==ctx->rcv_nxt)fun_tcp_timewait(ctx,now);
        return 0;
    }
    if(flags&FUN_TCP_RST){if(seq==ctx->rcv_nxt)return fun_tcp_fail(ctx,FUN_TCP_RESET);ctx->ack_pending=1;return FUN_IPV4_FILTERED;}
    if(now>=ctx->deadline_us)return fun_tcp_fail(ctx,FUN_TCP_TIMEOUT);
    if((flags&FUN_TCP_SYN)||!(flags&FUN_TCP_ACK)){ctx->ack_pending=1;return FUN_IPV4_FILTERED;}
    const uint8_t *payload=tcp+header;
    unsigned seg_payload=payload_bytes,seg_fin=(flags&FUN_TCP_FIN)?1u:0u;
    if(seq!=ctx->rcv_nxt){
        if(fun_tcp_before(seq,ctx->rcv_nxt)){
            uint32_t overlap=ctx->rcv_nxt-seq;
            if(overlap>seg_payload+seg_fin){ctx->ack_pending=1;return FUN_IPV4_FILTERED;}
            if(overlap>=seg_payload){
                if(overlap>seg_payload)seg_fin=0;
                payload+=seg_payload;seg_payload=0;
            }else{
                payload+=overlap;seg_payload-=overlap;
            }
            ctx->ack_pending=1;
        }else{ctx->ack_pending=1;return FUN_IPV4_FILTERED;}
    }
    if(fun_tcp_before(ctx->snd_nxt,ack)){ctx->ack_pending=1;return FUN_RADIO_INVALID;}
    if(ctx->outstanding&&!ctx->sent&&fun_tcp_before(ctx->snd_una,ack))return FUN_RADIO_INVALID;
    if(!fun_tcp_before(ack,ctx->snd_una)){
        ctx->peer_window=fun_ipv4_be16(tcp+14);if(ctx->peer_window)ctx->persist_requested=0;
    }
    if(ctx->outstanding&&fun_tcp_before(ctx->snd_una,ack)){
        uint32_t advanced=ack-ctx->snd_una;
        if(advanced>ctx->tx_bytes+((ctx->tx_flags&(FUN_TCP_SYN|FUN_TCP_FIN))?1u:0u))return FUN_RADIO_INVALID;
        if(ctx->tx_bytes&&advanced<=ctx->tx_bytes)ctx->probe_byte=ctx->config.tx[advanced-1u];
        ctx->snd_una=ack;ctx->tx_seq=ack;
        if(ack==ctx->snd_nxt){
            if(!ctx->rtt_ambiguous)fun_tcp_rtt(ctx,now-ctx->first_sent_us);
            ctx->outstanding=0;ctx->tx_bytes=0;ctx->sent=ctx->rtt_ambiguous=0;
            if(ctx->state==FUN_TCP_FIN_WAIT1)ctx->state=FUN_TCP_FIN_WAIT2;
            else if(ctx->state==FUN_TCP_CLOSING)fun_tcp_timewait(ctx,now);
            else if(ctx->state==FUN_TCP_LAST_ACK){ctx->state=FUN_TCP_CLOSED;return 0;}
        }else{
            fun_radio_move(ctx->config.tx,ctx->config.tx+advanced,ctx->tx_bytes-advanced);
            ctx->tx_bytes-=advanced;ctx->attempts=0;
            if(ctx->rtt_valid){
                uint64_t variance=4u*ctx->rttvar_us;if(variance<1000u)variance=1000u;
                uint64_t rto=fun_ipv4_later(ctx->srtt_us,variance);
                ctx->rto_us=rto<1000000u?1000000u:rto>60000000u?60000000u:rto;
            }else ctx->rto_us=1000000u;
            ctx->next_us=fun_ipv4_later(now,ctx->rto_us);
        }
    }
    if(seg_payload){
        unsigned room=ctx->config.rx_capacity-ctx->rx_bytes,n=seg_payload<room?seg_payload:room;
        if(!ctx->peer_fin){fun_radio_move(ctx->config.rx+ctx->rx_bytes,payload,n);ctx->rx_bytes+=n;ctx->rcv_nxt+=n;}
        ctx->ack_pending=1;if(n<seg_payload)return 0;
    }
    if(seg_fin&&!ctx->peer_fin){
        ctx->peer_fin=1;++ctx->rcv_nxt;ctx->ack_pending=1;
        if(ctx->state==FUN_TCP_ESTABLISHED)ctx->state=FUN_TCP_CLOSE_WAIT;
        else if(ctx->state==FUN_TCP_FIN_WAIT1)ctx->state=FUN_TCP_CLOSING;
        else if(ctx->state==FUN_TCP_FIN_WAIT2)fun_tcp_timewait(ctx,now);
    }
    return 0;
}
#endif

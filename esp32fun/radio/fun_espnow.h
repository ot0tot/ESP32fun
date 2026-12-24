/* SPDX-License-Identifier: MIT */
#ifndef FUN_ESPNOW_H
#define FUN_ESPNOW_H
#include "fun_espnow_frame.h"

/* Portable, single-owner ESP-NOW v1 transport. No heap, clock, interrupt or RF
 * driver. Arrays must be disjoint caller-owned storage and remain alive.
 * Receive input is one MAC-validated MPDU with metadata/FCS/padding removed.
 * The backend must provide actual MAC completion/ACK evidence, cancel expired
 * DMA safely, and synchronize the channel. No CCMP/LMK/PMK encryption, v2
 * fragmentation, authenticated replay protection, or application delivery ACK.
 * Serialized calls only; do not call concurrently from an ISR and main loop. */
enum {
    FUN_ESPNOW_EMPTY=1, FUN_ESPNOW_FILTERED=2, FUN_ESPNOW_DUPLICATE=3,
    FUN_ESPNOW_PEER=-6, FUN_ESPNOW_BUSY=-7, FUN_ESPNOW_STALE=-8,
    FUN_ESPNOW_CHANNEL=-9
};
enum { FUN_ESPNOW_PEER_ENCRYPTED=1 };
enum {
    FUN_ESPNOW_MAC_SENT=0,       /* engine completed; ACK outcome unavailable */
    FUN_ESPNOW_MAC_ACKED=1,      /* backend observed the unicast MAC ACK */
    FUN_ESPNOW_MAC_NO_ACK=2,     /* backend positively observed missing ACK */
    FUN_ESPNOW_MAC_ERROR=3
};
enum {
    FUN_ESPNOW_RESULT_SENT=1,    /* broadcast MAC completion, no delivery proof */
    FUN_ESPNOW_RESULT_MAC_ACKED=2, /* not an application-level delivery ACK */
    FUN_ESPNOW_RESULT_NO_ACK=3, FUN_ESPNOW_RESULT_UNCONFIRMED=4,
    FUN_ESPNOW_RESULT_ERROR=5, FUN_ESPNOW_RESULT_EXPIRED=6
};
enum { FUN_ESPNOW_TX_FREE=0, FUN_ESPNOW_TX_QUEUED=1,
       FUN_ESPNOW_TX_INFLIGHT=2, FUN_ESPNOW_TX_DONE=3 };

typedef struct { uint8_t address[6],channel,used; } fun_espnow_peer;
typedef struct {
    uint64_t token,deadline_us,next_us;
    uint32_t retry_us;
    unsigned bytes,attempts,max_attempts;
    uint8_t channel,broadcast,state,result;
    uint8_t frame[FUN_ESPNOW_V1_HEADER_BYTES+FUN_ESPNOW_V1_PAYLOAD_MAX];
} fun_espnow_tx_slot;
typedef struct {
    uint64_t timestamp_us;
    uint32_t random_value;
    uint16_t sequence,bytes;
    uint8_t source[6],destination[6],channel,broadcast;
    uint8_t payload[FUN_ESPNOW_V1_PAYLOAD_MAX];
} fun_espnow_rx_packet;
typedef struct {
    uint64_t expires_us;
    uint32_t random_value;
    uint16_t sequence;
    uint8_t source[6],used;
} fun_espnow_replay;
typedef struct {
    const uint8_t *local_address;
    unsigned channel,require_registered_rx,initial_sequence;
    uint32_t duplicate_window_us;
    fun_espnow_peer *peers; unsigned peer_capacity;
    fun_espnow_tx_slot *tx; unsigned tx_capacity;
    fun_espnow_rx_packet *rx; unsigned rx_capacity;
    fun_espnow_replay *replay; unsigned replay_capacity;
} fun_espnow_config;
typedef struct {
    fun_espnow_config storage;
    uint8_t local_address[6];
    unsigned next_sequence,rx_head,rx_tail,rx_count,replay_cursor;
    uint64_t next_token;
} fun_espnow;
typedef struct {
    uint64_t now_us,deadline_us;
    uint32_t random_value,retry_us;
    unsigned max_attempts;
} fun_espnow_send_options;
typedef struct {
    const uint8_t *frame;
    size_t bytes;
    uint64_t token,deadline_us;
    unsigned channel,broadcast,attempt;
} fun_espnow_tx_view;
typedef struct {
    uint64_t token;
    unsigned result,attempts,broadcast;
    uint8_t destination[6];
} fun_espnow_tx_result;

static inline int fun_espnow_is_broadcast(const uint8_t *address)
{
    if(!address)return 0;
    for(unsigned i=0;i<6;++i)if(address[i]!=255)return 0;
    return 1;
}
static inline int fun_espnow_is_unicast(const uint8_t *address)
{
    if(!address || (address[0]&1u))return 0;
    unsigned any=0;for(unsigned i=0;i<6;++i)any|=address[i];
    return any!=0;
}
static inline int fun_espnow_init(fun_espnow *ctx,const fun_espnow_config *config)
{
    if(!ctx || !config || !fun_espnow_is_unicast(config->local_address) ||
       !config->channel || config->channel>255u || config->require_registered_rx>1u ||
       config->initial_sequence>4095u ||
       (config->peer_capacity && !config->peers) || (config->tx_capacity && !config->tx) ||
       (config->rx_capacity && (!config->rx || !config->replay_capacity || !config->duplicate_window_us)) ||
       (config->replay_capacity && !config->replay) || config->peer_capacity>65535u ||
       config->tx_capacity>65535u || config->rx_capacity>65535u || config->replay_capacity>65535u)
        return FUN_RADIO_INVALID;
    fun_espnow next={0};next.storage=*config;
    fun_radio_move(next.local_address,config->local_address,6);
    next.next_sequence=config->initial_sequence;next.next_token=1;
    /* Do not retain the configuration's borrowed address pointer. */
    next.storage.local_address=NULL;
    for(unsigned i=0;i<config->peer_capacity;++i){fun_espnow_peer zero={0};config->peers[i]=zero;}
    for(unsigned i=0;i<config->tx_capacity;++i){fun_espnow_tx_slot zero={0};config->tx[i]=zero;}
    for(unsigned i=0;i<config->rx_capacity;++i){fun_espnow_rx_packet zero={0};config->rx[i]=zero;}
    for(unsigned i=0;i<config->replay_capacity;++i){fun_espnow_replay zero={0};config->replay[i]=zero;}
    *ctx=next;return 0;
}
static inline fun_espnow_peer *fun_espnow_find_peer(fun_espnow *ctx,const uint8_t *address)
{
    if(!ctx || !address)return NULL;
    for(unsigned i=0;i<ctx->storage.peer_capacity;++i)
        if(ctx->storage.peers[i].used && fun_radio_equal(ctx->storage.peers[i].address,address,6))
            return &ctx->storage.peers[i];
    return NULL;
}
static inline int fun_espnow_peer_pending(const fun_espnow *ctx,const uint8_t *address)
{
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i){
        const fun_espnow_tx_slot *slot=&ctx->storage.tx[i];
        if((slot->state==FUN_ESPNOW_TX_QUEUED || slot->state==FUN_ESPNOW_TX_INFLIGHT) &&
           fun_radio_equal(slot->frame+4,address,6))return 1;
    }
    return 0;
}
/* Channel 0 follows the current interface channel. Nonzero IDs are opaque to
 * this portable layer; the backend validates its own band/channel support.
 * As in ESP-NOW, an explicit peer channel must equal the interface channel.
 * A broadcast peer must be registered before sending to ff:ff:ff:ff:ff:ff. */
static inline int fun_espnow_add_peer(fun_espnow *ctx,const uint8_t *address,unsigned channel,unsigned flags)
{
    if(!ctx || !address || channel>255u || (flags&~FUN_ESPNOW_PEER_ENCRYPTED) ||
       (!fun_espnow_is_unicast(address) && !fun_espnow_is_broadcast(address)) ||
       fun_radio_equal(address,ctx->local_address,6))return FUN_RADIO_INVALID;
    if(flags&FUN_ESPNOW_PEER_ENCRYPTED)return FUN_RADIO_UNSUPPORTED;
    fun_espnow_peer *peer=fun_espnow_find_peer(ctx,address);
    if(peer){
        if(peer->channel!=channel && fun_espnow_peer_pending(ctx,address))return FUN_ESPNOW_BUSY;
        peer->channel=(uint8_t)channel;return 0;
    }
    for(unsigned i=0;i<ctx->storage.peer_capacity;++i)if(!ctx->storage.peers[i].used){
        peer=&ctx->storage.peers[i];fun_radio_move(peer->address,address,6);
        peer->channel=(uint8_t)channel;peer->used=1;return 0;
    }
    return FUN_RADIO_CAPACITY;
}
static inline int fun_espnow_remove_peer(fun_espnow *ctx,const uint8_t *address)
{
    if(!ctx || !address)return FUN_RADIO_INVALID;
    fun_espnow_peer *peer=fun_espnow_find_peer(ctx,address);
    if(!peer)return FUN_ESPNOW_PEER;
    if(fun_espnow_peer_pending(ctx,address))return FUN_ESPNOW_BUSY;
    peer->used=0;return 0;
}
static inline int fun_espnow_set_channel(fun_espnow *ctx,unsigned channel)
{
    if(!ctx || !channel || channel>255u)return FUN_RADIO_INVALID;
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i)
        if(ctx->storage.tx[i].state==FUN_ESPNOW_TX_QUEUED || ctx->storage.tx[i].state==FUN_ESPNOW_TX_INFLIGHT)
            return FUN_ESPNOW_BUSY;
    ctx->storage.channel=channel;return 0;
}
/* deadline is absolute monotonic microseconds. Fresh random_value must come
 * from the caller's random source. Retrying preserves nonce and sequence. */
static inline int fun_espnow_send(fun_espnow *ctx,const uint8_t *destination,
    const uint8_t *payload,size_t bytes,const fun_espnow_send_options *options,uint64_t *token)
{
    if(!ctx || !destination || (!payload && bytes) || !options || !token ||
       bytes>FUN_ESPNOW_V1_PAYLOAD_MAX || options->deadline_us<=options->now_us ||
       !options->max_attempts || options->max_attempts>255u ||
       (options->max_attempts>1u && !options->retry_us) || ctx->next_token==UINT64_MAX)
        return FUN_RADIO_INVALID;
    fun_espnow_peer *peer=fun_espnow_find_peer(ctx,destination);
    if(!peer)return FUN_ESPNOW_PEER;
    if(peer->channel && peer->channel!=ctx->storage.channel)return FUN_ESPNOW_CHANNEL;
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i)if(ctx->storage.tx[i].state==FUN_ESPNOW_TX_FREE){
        fun_espnow_tx_slot *slot=&ctx->storage.tx[i];
        int length=fun_espnow_v1_build(slot->frame,sizeof(slot->frame),destination,
            ctx->local_address,ctx->next_sequence,options->random_value,payload,bytes);
        if(length<0)return length;
        slot->token=ctx->next_token++;slot->bytes=(unsigned)length;
        slot->deadline_us=options->deadline_us;slot->next_us=options->now_us;
        slot->retry_us=options->retry_us;slot->attempts=0;slot->max_attempts=options->max_attempts;
        slot->channel=(uint8_t)ctx->storage.channel;slot->broadcast=(uint8_t)fun_espnow_is_broadcast(destination);
        slot->result=0;slot->state=FUN_ESPNOW_TX_QUEUED;
        ctx->next_sequence=(ctx->next_sequence+1u)&4095u;*token=slot->token;return 0;
    }
    return FUN_RADIO_CAPACITY;
}
static inline void fun_espnow_poll(fun_espnow *ctx,uint64_t now_us)
{
    if(!ctx)return;
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i){
        fun_espnow_tx_slot *slot=&ctx->storage.tx[i];
        if(slot->state==FUN_ESPNOW_TX_QUEUED && now_us>=slot->deadline_us){
            slot->state=FUN_ESPNOW_TX_DONE;slot->result=FUN_ESPNOW_RESULT_EXPIRED;
        }
    }
}
/* One borrowed frame at a time. It remains valid until tx_complete, even when
 * its deadline expires. The backend must abort/drain DMA before completing it;
 * poll deliberately does not reclaim an in-flight frame behind the backend. */
static inline int fun_espnow_tx_next(fun_espnow *ctx,uint64_t now_us,fun_espnow_tx_view *view)
{
    if(!ctx || !view)return FUN_RADIO_INVALID;
    fun_espnow_poll(ctx,now_us);fun_espnow_tx_slot *best=NULL;
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i){
        fun_espnow_tx_slot *slot=&ctx->storage.tx[i];
        if(slot->state==FUN_ESPNOW_TX_INFLIGHT)return FUN_ESPNOW_BUSY;
        if(slot->state==FUN_ESPNOW_TX_QUEUED && now_us>=slot->next_us && (!best || slot->token<best->token))best=slot;
    }
    if(!best)return FUN_ESPNOW_EMPTY;
    if(best->attempts)best->frame[1]|=8u; /* IEEE 802.11 Retry bit 11 */
    ++best->attempts;best->state=FUN_ESPNOW_TX_INFLIGHT;
    fun_espnow_tx_view next={best->frame,best->bytes,best->token,best->deadline_us,
                           best->channel,best->broadcast,best->attempts};
    *view=next;return 0;
}
static inline int fun_espnow_tx_complete(fun_espnow *ctx,uint64_t token,unsigned outcome,uint64_t now_us)
{
    if(!ctx || outcome>FUN_ESPNOW_MAC_ERROR)return FUN_RADIO_INVALID;
    fun_espnow_tx_slot *slot=NULL;
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i)
        if(ctx->storage.tx[i].state==FUN_ESPNOW_TX_INFLIGHT && ctx->storage.tx[i].token==token){slot=&ctx->storage.tx[i];break;}
    if(!slot)return FUN_ESPNOW_STALE;
    if(slot->broadcast && (outcome==FUN_ESPNOW_MAC_ACKED || outcome==FUN_ESPNOW_MAC_NO_ACK))return FUN_RADIO_INVALID;
    if(now_us>=slot->deadline_us)slot->result=FUN_ESPNOW_RESULT_EXPIRED;
    else if(outcome==FUN_ESPNOW_MAC_ACKED)slot->result=FUN_ESPNOW_RESULT_MAC_ACKED;
    else if(outcome==FUN_ESPNOW_MAC_SENT)
        slot->result=slot->broadcast?FUN_ESPNOW_RESULT_SENT:FUN_ESPNOW_RESULT_UNCONFIRMED;
    else if(slot->attempts<slot->max_attempts){
        slot->next_us=now_us>UINT64_MAX-slot->retry_us?UINT64_MAX:now_us+slot->retry_us;
        slot->state=FUN_ESPNOW_TX_QUEUED;return 0;
    } else slot->result=outcome==FUN_ESPNOW_MAC_NO_ACK?FUN_ESPNOW_RESULT_NO_ACK:FUN_ESPNOW_RESULT_ERROR;
    slot->state=FUN_ESPNOW_TX_DONE;return 0;
}
static inline int fun_espnow_tx_result_pop(fun_espnow *ctx,fun_espnow_tx_result *result)
{
    if(!ctx || !result)return FUN_RADIO_INVALID;
    fun_espnow_tx_slot *best=NULL;
    for(unsigned i=0;i<ctx->storage.tx_capacity;++i){
        fun_espnow_tx_slot *slot=&ctx->storage.tx[i];
        if(slot->state==FUN_ESPNOW_TX_DONE && (!best || slot->token<best->token))best=slot;
    }
    if(!best)return FUN_ESPNOW_EMPTY;
    fun_espnow_tx_result next={best->token,best->result,best->attempts,best->broadcast,{0}};
    fun_radio_move(next.destination,best->frame+4,6);*result=next;
    best->state=FUN_ESPNOW_TX_FREE;return 0;
}
/* Unknown unencrypted sources are accepted by default, matching the v1 wire
 * receive contract. require_registered_rx enables a local peer allowlist.
 * Suppression is a bounded tuple cache, NOT authenticated replay protection.
 * A full cache/queue returns CAPACITY without marking a packet received, so a
 * subsequent retry can be accepted after space is available. */
static inline int fun_espnow_receive(fun_espnow *ctx,const uint8_t *frame,size_t bytes,
                                    unsigned channel,unsigned fcs_ok,uint64_t now_us)
{
    if(!ctx || !frame || !channel || channel>255u || fcs_ok>1u)return FUN_RADIO_INVALID;
    if(!fcs_ok)return FUN_RADIO_CRC;
    fun_espnow_frame parsed;int error=fun_espnow_v1_parse(frame,bytes,&parsed);
    if(error)return error;
    if(channel!=ctx->storage.channel ||
       (!fun_espnow_is_broadcast(parsed.destination) && !fun_radio_equal(parsed.destination,ctx->local_address,6)) ||
       !fun_espnow_is_unicast(parsed.source) || fun_radio_equal(parsed.source,ctx->local_address,6))
        return FUN_ESPNOW_FILTERED;
    fun_espnow_peer *peer=fun_espnow_find_peer(ctx,parsed.source);
    if((ctx->storage.require_registered_rx && !peer) || (peer && peer->channel && peer->channel!=channel))
        return FUN_ESPNOW_FILTERED;
    if(now_us>UINT64_MAX-ctx->storage.duplicate_window_us)return FUN_RADIO_INVALID;
    fun_espnow_replay *available=NULL,*oldest=NULL;unsigned oldest_index=0;
    for(unsigned k=0;k<ctx->storage.replay_capacity;++k){
        unsigned i=(ctx->replay_cursor+k)%ctx->storage.replay_capacity;
        fun_espnow_replay *entry=&ctx->storage.replay[i];
        if(!entry->used || now_us>=entry->expires_us){if(!available)available=entry;continue;}
        if(entry->sequence==parsed.sequence && entry->random_value==parsed.random_value &&
           fun_radio_equal(entry->source,parsed.source,6))return FUN_ESPNOW_DUPLICATE;
        if(!oldest || entry->expires_us<oldest->expires_us){oldest=entry;oldest_index=i;}
    }
    if(ctx->rx_count>=ctx->storage.rx_capacity)return FUN_RADIO_CAPACITY;
    if(!available){
        if(!oldest)return FUN_RADIO_CAPACITY;
        available=oldest;
        ctx->replay_cursor=(oldest_index+1u)%ctx->storage.replay_capacity;
    }
    fun_espnow_rx_packet packet={0};packet.timestamp_us=now_us;packet.random_value=parsed.random_value;
    packet.sequence=parsed.sequence;packet.bytes=(uint16_t)parsed.bytes;packet.channel=(uint8_t)channel;
    packet.broadcast=(uint8_t)fun_espnow_is_broadcast(parsed.destination);
    fun_radio_move(packet.source,parsed.source,6);fun_radio_move(packet.destination,parsed.destination,6);
    fun_radio_move(packet.payload,parsed.payload,parsed.bytes);
    ctx->storage.rx[ctx->rx_tail]=packet;
    if(++ctx->rx_tail==ctx->storage.rx_capacity)ctx->rx_tail=0;
    ++ctx->rx_count;
    fun_radio_move(available->source,parsed.source,6);available->sequence=parsed.sequence;
    available->random_value=parsed.random_value;available->expires_us=now_us+ctx->storage.duplicate_window_us;
    available->used=1;return 0;
}
static inline int fun_espnow_receive_pop(fun_espnow *ctx,fun_espnow_rx_packet *packet)
{
    if(!ctx || !packet)return FUN_RADIO_INVALID;
    if(!ctx->rx_count)return FUN_ESPNOW_EMPTY;
    *packet=ctx->storage.rx[ctx->rx_head];
    if(++ctx->rx_head==ctx->storage.rx_capacity)ctx->rx_head=0;
    --ctx->rx_count;return 0;
}
#endif

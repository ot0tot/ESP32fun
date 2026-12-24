/* SPDX-License-Identifier: MIT */
#ifndef FUN_BLE_L2CAP_H
#define FUN_BLE_L2CAP_H
#include "fun_ble_att.h"

/* Original implementation of Core Vol3PartA BasicL2CAP framing and the fixed
 * ATT/LE-signaling/SMP channels. No third-party implementation is included.
 * Only complete ATT requests reach the server. The LL must remove duplicate
 * packets and provide flow control before accepting another start fragment. */
#define FUN_BLE_L2CAP_RX_MAX 64u
#define FUN_BLE_L2CAP_RESPONSE_MAX (FUN_BLE_ATT_MTU+4u)
typedef struct {
    uint8_t data[FUN_BLE_L2CAP_RX_MAX+4u];
    uint16_t used,total;
} fun_ble_l2cap;

static inline void fun_ble_l2cap_reset(fun_ble_l2cap *channel)
{ channel->used=channel->total=0; }

static inline int fun_ble_l2cap_process(fun_ble_att_server *server,
    const uint8_t *packet,size_t bytes,uint8_t *out,size_t capacity)
{
    if(!server || !packet || !out)return FUN_RADIO_INVALID;
    if(bytes<4u || bytes!=(size_t)fun_radio_le16(packet)+4u)return FUN_RADIO_TRUNCATED;
    if(capacity<FUN_BLE_L2CAP_RESPONSE_MAX)return FUN_RADIO_CAPACITY;
    unsigned cid=fun_radio_le16(packet+2);int result=0;
    if(cid==4u) {
        result=fun_ble_att_process(server,packet+4,bytes-4,out+4,capacity-4);
        if(result<0)return result;
    } else if(cid==6u) {
        /* SMP Pairing Request is seven octets. Security is not implemented;
         * answer with Pairing Failed / Pairing Not Supported, never success. */
        if(bytes==11u && packet[4]==1u) {out[4]=5;out[5]=5;result=2;}
    } else if(cid==5u) {
        /* This peripheral has no dynamic LE channels or initiator-side
         * signaling procedures. Reject a well-framed unsupported request. */
        if(bytes<8u || packet[5]==0u || fun_radio_le16(packet+6)!=bytes-8u)
            return FUN_RADIO_TRUNCATED;
        if(packet[4]==1u || packet[4]==0x13u)return 0;
        out[4]=1;out[5]=packet[5];fun_radio_put16(out+6,2);
        fun_radio_put16(out+8,0);result=6;
    }
    /* Unknown fixed CIDs are discarded; there is no fabricated channel. */
    if(!result)return 0;
    fun_radio_put16(out,(uint16_t)result);fun_radio_put16(out+2,(uint16_t)cid);
    return result+4;
}

static inline int fun_ble_l2cap_push(fun_ble_l2cap *channel,fun_ble_att_server *server,
    unsigned llid,const uint8_t *data,size_t bytes,uint8_t *out,size_t capacity)
{
    if(!channel || !server || (!data && bytes) || !out || bytes>27u)
        return FUN_RADIO_INVALID;
    if(llid==2u) {
        fun_ble_l2cap_reset(channel);
        if(bytes<4u)return FUN_RADIO_TRUNCATED;
        unsigned total=fun_radio_le16(data)+4u;
        if(total>sizeof(channel->data) || bytes>total) {
            fun_ble_l2cap_reset(channel);return FUN_RADIO_CAPACITY;
        }
        /* A new start supersedes an abandoned incomplete SDU. */
        channel->used=0;channel->total=(uint16_t)total;
    } else if(llid!=1u)return FUN_RADIO_INVALID;
    else if(!bytes)return 0; /* LL empty packet, not an empty SDU. */
    else if(!channel->total)return FUN_RADIO_TRUNCATED;
    if(bytes>(size_t)(channel->total-channel->used)) {
        fun_ble_l2cap_reset(channel);return FUN_RADIO_TRUNCATED;
    }
    fun_radio_move(channel->data+channel->used,data,bytes);channel->used+=(uint16_t)bytes;
    if(channel->used!=channel->total)return 0;
    int result=fun_ble_l2cap_process(server,channel->data,channel->total,out,capacity);
    fun_ble_l2cap_reset(channel);return result;
}
#endif

/* SPDX-License-Identifier: MIT */
#ifndef FUN_BLE_LL_H
#define FUN_BLE_LL_H
#include "fun_ble_packet.h"
#include "fun_ble_l2cap.h"

/* Original portable BLE1M peripheral controller. Protocol reference:
 * Bluetooth Core5.4Vol6PartB, sections2.3.3.1,2.4,4.5 and5.1:
 * https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-54/out/en/low-energy-controller/link-layer-specification.html
 * No vendor implementation, OS, heap or radio register definitions are used.
 * The backend must supply real AA/CRC detection, packet timestamps, hopping
 * and timestamped TX completion. Jobs do not claim that RF was transmitted.
 */
#define FUN_BLE_LL_PAYLOAD 27u
#define FUN_BLE_LL_QUEUE 2u
#define FUN_BLE_LL_IFS_US 150u
#define FUN_BLE_LL_TOLERANCE_US 2u
enum { FUN_BLE_LL_IDLE,FUN_BLE_LL_ADVERTISING,FUN_BLE_LL_ESTABLISHING,
       FUN_BLE_LL_CONNECTED,FUN_BLE_LL_TERMINATING };
enum { FUN_BLE_LL_ADV_JOB=1,FUN_BLE_LL_SCAN_JOB=2,FUN_BLE_LL_DATA_JOB=3 };
enum { FUN_BLE_LL_WAIT=-6,FUN_BLE_LL_STATE=-7,FUN_BLE_LL_DEADLINE=-8,
       FUN_BLE_LL_DUPLICATE=2,FUN_BLE_LL_BACKPRESSURE=3 };

typedef struct {
    uint32_t access_address,crc_init;
    uint16_t interval,latency,timeout,window_offset;
    uint8_t window_size,hop,sca,map[5],used;
} fun_ble_ll_parameters;
typedef struct {
    uint64_t start_us,deadline_us;
    uint32_t access_address,crc_init,token;
    uint16_t bytes;
    uint8_t channel,kind;
} fun_ble_ll_job;
typedef struct {
    uint64_t open_us,last_start_us,close_us;
    uint32_t access_address,crc_init;
    uint16_t event;
    uint8_t channel;
} fun_ble_ll_window;
typedef struct {uint8_t data[27],bytes,llid,terminate;} fun_ble_ll_frame;
typedef struct {
    fun_ble_att_server att;
    fun_ble_l2cap l2cap;
    fun_ble_ll_parameters parameters,update;
    fun_ble_ll_frame queue[FUN_BLE_LL_QUEUE],tx;
    uint64_t adv_due_us,adv_event_us,adv_end_us,adv_listen_end_us;
    uint64_t anchor_min_us,anchor_max_us,sync_us,last_valid_us,last_rx_end_us;
    uint64_t reply_us,next_rx_us;
    uint32_t adv_interval_us,token,prepared_token,received,duplicates,malformed,missed_deadlines;
    uint16_t event,update_instant,map_instant,company,local_ppm;
    uint8_t address[6],peer[6],adv[31],scan[31],pending_map[5];
    uint8_t state,random_address,adv_bytes,scan_bytes,adv_index,adv_channel;
    uint8_t queue_head,queue_count,tx_active,tx_sent,tx_sn,rx_sn;
    uint8_t unmapped,channel,event_open,reply_pending,anchor_pending;
    uint8_t have_update,have_map,version_sent,remote_terminate,close_reason,prepared_kind,peer_md,prepared_md,adv_handled;
} fun_ble_ll;

static inline unsigned fun_ble_ll_airtime_us(size_t pdu_bytes)
{ return (unsigned)(pdu_bytes+8u)*8u; } /* Preamble+AA+CRC add eight octets. */
static inline unsigned fun_ble_ll_map_count(const uint8_t map[5])
{
    if(map[4]&0xe0u)return 0;
    unsigned used=0;
    for(unsigned n=0;n<37;++n)used+=(map[n/8]>>(n%8))&1u;
    return used;
}
static inline int fun_ble_ll_access_address_valid(uint32_t value)
{
    uint32_t difference=value^FUN_BLE_ADV_ACCESS_ADDRESS;
    if(!difference || !(difference&(difference-1u)) ||
       ((value&255u)==((value>>8)&255u) && (value&255u)==((value>>16)&255u) &&
        (value&255u)==(value>>24)))return 0;
    unsigned run=1,transitions=0,top=0,previous=value&1u;
    for(unsigned n=1;n<32;++n) {
        unsigned bit=(value>>n)&1u;
        if(bit==previous) {if(++run>6u)return 0;}
        else {++transitions;if(n>=27u)++top;run=1;}
        previous=bit;
    }
    return transitions<=24u && top>=2u;
}
static inline int fun_ble_ll_parameters_valid(const fun_ble_ll_parameters *p)
{
    return p && p->interval>=6u && p->interval<=3200u && p->latency<=499u &&
        p->timeout>=10u && p->timeout<=3200u && p->window_size>=1u &&
        p->window_size<=8u && p->window_size<p->interval &&
        p->window_offset<=p->interval &&
        (uint64_t)p->timeout*10000u>(uint64_t)(p->latency+1u)*p->interval*2500u;
}
static inline int fun_ble_ll_update_parameters_valid(const fun_ble_ll_parameters *p,uint16_t old_interval)
{
    return p && p->interval>=6u && p->interval<=3200u && p->latency<=499u &&
        p->timeout>=10u && p->timeout<=3200u && p->window_size>=1u &&
        p->window_size<=8u && p->window_size<p->interval &&
        p->window_offset<=old_interval &&
        (uint64_t)p->timeout*10000u>(uint64_t)(p->latency+1u)*p->interval*2500u;
}
static inline unsigned fun_ble_ll_channel(const uint8_t map[5],unsigned unmapped)
{
    if(!map || unmapped>=37u || fun_ble_ll_map_count(map)<2u)return 37u;
    if((map[unmapped/8]>>(unmapped%8))&1u)return unmapped;
    unsigned target=unmapped%fun_ble_ll_map_count(map);
    for(unsigned n=0;n<37;++n)if((map[n/8]>>(n%8))&1u) {
        if(!target)return n;
        --target;
    }
    return 0;
}
static inline int fun_ble_ll_init(fun_ble_ll *ll,const uint8_t address[6],
                                  unsigned random_address,unsigned local_ppm,unsigned company)
{
    if(!ll || !address || random_address>1u || (random_address && (address[5]>>6)==2u) ||
       !local_ppm || local_ppm>500u || company>65535u)
        return FUN_RADIO_INVALID;
    uint8_t *bytes=(uint8_t *)ll;
    for(size_t n=0;n<sizeof(*ll);++n)bytes[n]=0;
    fun_radio_move(ll->address,address,6);ll->random_address=(uint8_t)random_address;
    ll->local_ppm=(uint16_t)local_ppm;ll->company=(uint16_t)company;
    fun_ble_att_init(&ll->att);return 0;
}
static inline void fun_ble_ll_disconnect(fun_ble_ll *ll,unsigned reason)
{
    ll->state=FUN_BLE_LL_IDLE;ll->close_reason=(uint8_t)reason;
    ll->reply_pending=ll->event_open=ll->tx_active=ll->tx_sent=ll->queue_count=0;
    ll->prepared_token=0;fun_ble_l2cap_reset(&ll->l2cap);
}
static inline int fun_ble_ll_advertise(fun_ble_ll *ll,const uint8_t *data,size_t bytes,
    const uint8_t *scan,size_t scan_bytes,unsigned interval_us,uint64_t now)
{
    if(!ll || (!data && bytes) || (!scan && scan_bytes) || bytes>31u || scan_bytes>31u ||
       interval_us<20000u || interval_us>10240000u || now>UINT64_MAX-20000000u)
        return FUN_RADIO_INVALID;
    if(ll->state!=FUN_BLE_LL_IDLE && ll->state!=FUN_BLE_LL_ADVERTISING)return FUN_BLE_LL_STATE;
    fun_radio_move(ll->adv,data,bytes);fun_radio_move(ll->scan,scan,scan_bytes);
    ll->adv_bytes=(uint8_t)bytes;ll->scan_bytes=(uint8_t)scan_bytes;
    ll->adv_interval_us=interval_us;ll->adv_due_us=now;ll->adv_index=0;
    ll->adv_end_us=ll->adv_listen_end_us=0;ll->adv_handled=0;ll->state=FUN_BLE_LL_ADVERTISING;return 0;
}
static inline void fun_ble_ll_job_init(fun_ble_ll *ll,fun_ble_ll_job *job,
    unsigned kind,unsigned channel,uint64_t start,unsigned bytes,uint32_t aa,uint32_t crc)
{
    job->kind=(uint8_t)kind;job->channel=(uint8_t)channel;job->start_us=start;
    job->deadline_us=start+FUN_BLE_LL_TOLERANCE_US;job->bytes=(uint16_t)bytes;
    job->access_address=aa;job->crc_init=crc;job->token=++ll->token;
    if(!job->token)job->token=++ll->token;
    ll->prepared_token=job->token;ll->prepared_kind=(uint8_t)kind;
}
static inline int fun_ble_ll_adv_prepare(fun_ble_ll *ll,uint64_t now,unsigned delay_us,
    uint8_t *out,size_t capacity,fun_ble_ll_job *job)
{
    if(!ll || !out || !job || delay_us>10000u || now>UINT64_MAX-20000000u)return FUN_RADIO_INVALID;
    if(ll->state!=FUN_BLE_LL_ADVERTISING)return FUN_BLE_LL_STATE;
    if(ll->prepared_token || now<ll->adv_due_us)return FUN_BLE_LL_WAIT;
    int count=fun_ble_adv_build(out,capacity,0,ll->random_address,ll->address,ll->adv,ll->adv_bytes);
    if(count<0)return count;
    unsigned channel=37u+ll->adv_index;
    if(!ll->adv_index)ll->adv_event_us=now;
    fun_ble_ll_job_init(ll,job,FUN_BLE_LL_ADV_JOB,channel,now,(unsigned)count,
        FUN_BLE_ADV_ACCESS_ADDRESS,FUN_BLE_ADV_CRC_INIT);
    /* Backend supplies an independent random0..10ms delay for each event. */
    ll->adv_due_us=ll->adv_index==2u?ll->adv_event_us+ll->adv_interval_us+delay_us:now;
    return count;
}
static inline int fun_ble_ll_accept_connect(fun_ble_ll *ll,const uint8_t *pdu,size_t bytes,
    uint64_t packet_end)
{
    if(!ll || !pdu)return FUN_RADIO_INVALID;
    if(ll->state!=FUN_BLE_LL_ADVERTISING)return FUN_BLE_LL_STATE;
    if(bytes!=36u || pdu[1]!=34u || (pdu[0]&0x3fu)!=5u ||
       ((pdu[0]>>7)&1u)!=ll->random_address || ((pdu[0]&0x40u) && (pdu[7]>>6)==2u) ||
       !fun_radio_equal(pdu+8,ll->address,6))
        return FUN_RADIO_INVALID;
    uint64_t airtime=fun_ble_ll_airtime_us(bytes),expected=ll->adv_end_us+150u;
    if(!ll->adv_listen_end_us || packet_end<airtime || packet_end>ll->adv_listen_end_us ||
       packet_end-airtime+2u<expected || packet_end-airtime>expected+2u)return FUN_BLE_LL_DEADLINE;
    fun_ble_ll_parameters p;
    p.access_address=fun_radio_le32(pdu+14);
    p.crc_init=(uint32_t)pdu[18]|(uint32_t)pdu[19]<<8|(uint32_t)pdu[20]<<16;
    p.window_size=pdu[21];p.window_offset=fun_radio_le16(pdu+22);
    p.interval=fun_radio_le16(pdu+24);p.latency=fun_radio_le16(pdu+26);p.timeout=fun_radio_le16(pdu+28);
    fun_radio_move(p.map,pdu+30,5);p.hop=pdu[35]&31u;p.sca=pdu[35]>>5;
    p.used=(uint8_t)fun_ble_ll_map_count(p.map);
    if(!fun_ble_ll_access_address_valid(p.access_address) || !fun_ble_ll_parameters_valid(&p) ||
       p.hop<5u || p.hop>16u || p.used<2u || packet_end>UINT64_MAX-100000000u)
        return FUN_RADIO_INVALID;
    ll->parameters=p;fun_radio_move(ll->peer,pdu+2,6);
    ll->state=FUN_BLE_LL_ESTABLISHING;ll->event=0;ll->unmapped=p.hop;
    ll->channel=(uint8_t)fun_ble_ll_channel(p.map,ll->unmapped);
    ll->anchor_min_us=packet_end+1250u+(uint64_t)p.window_offset*1250u;
    ll->anchor_max_us=ll->anchor_min_us+(uint64_t)p.window_size*1250u;
    ll->sync_us=ll->last_valid_us=packet_end;ll->anchor_pending=1;
    ll->tx_sn=ll->rx_sn=ll->tx_active=ll->tx_sent=ll->event_open=ll->reply_pending=0;
    ll->queue_head=ll->queue_count=ll->have_map=ll->have_update=ll->version_sent=ll->remote_terminate=0;
    ll->prepared_token=0;fun_ble_l2cap_reset(&ll->l2cap);return 0;
}

static inline int fun_ble_ll_adv_receive(fun_ble_ll *ll,const uint8_t *pdu,size_t bytes,
    unsigned channel,uint64_t start,uint64_t end,int crc_ok,uint8_t *out,size_t capacity,
    fun_ble_ll_job *job)
{
    if(!ll || !pdu || !out || !job || bytes<2u || end<start)return FUN_RADIO_INVALID;
    if(ll->state!=FUN_BLE_LL_ADVERTISING)return FUN_BLE_LL_STATE;
    if(ll->prepared_token || ll->adv_handled)return FUN_BLE_LL_WAIT;
    if(!crc_ok)return FUN_RADIO_CRC;
    uint64_t expected=ll->adv_end_us+FUN_BLE_LL_IFS_US;
    if(!ll->adv_listen_end_us || channel!=ll->adv_channel ||
       start+FUN_BLE_LL_TOLERANCE_US<expected || start>expected+FUN_BLE_LL_TOLERANCE_US ||
       end>ll->adv_listen_end_us || end-start!=fun_ble_ll_airtime_us(bytes))return FUN_BLE_LL_DEADLINE;
    unsigned type=pdu[0]&15u;
    if(type==5u)return fun_ble_ll_accept_connect(ll,pdu,bytes,end);
    if(type!=3u || bytes!=14u || pdu[1]!=12u || (pdu[0]&0x3fu)!=3u ||
       ((pdu[0]>>7)&1u)!=ll->random_address || !fun_radio_equal(pdu+8,ll->address,6))
        return FUN_RADIO_INVALID;
    int count=fun_ble_adv_build(out,capacity,4,ll->random_address,ll->address,ll->scan,ll->scan_bytes);
    if(count<0)return count;
    fun_ble_ll_job_init(ll,job,FUN_BLE_LL_SCAN_JOB,channel,end+FUN_BLE_LL_IFS_US,
        (unsigned)count,FUN_BLE_ADV_ACCESS_ADDRESS,FUN_BLE_ADV_CRC_INIT);
    ll->adv_handled=1;
    return count;
}

static inline void fun_ble_ll_close_event(fun_ble_ll *ll)
{
    if(ll->state<FUN_BLE_LL_ESTABLISHING)return;
    if(ll->state==FUN_BLE_LL_ESTABLISHING && ll->event==5u) {fun_ble_ll_disconnect(ll,0x3e);return;}
    uint64_t interval=(uint64_t)ll->parameters.interval*1250u;
    ++ll->event;ll->anchor_min_us+=interval;ll->anchor_max_us+=interval;
    ll->event_open=ll->reply_pending=0;ll->next_rx_us=0;ll->prepared_token=0;
    if(ll->have_update && ll->event==ll->update_instant) {
        ll->parameters.interval=ll->update.interval;ll->parameters.latency=ll->update.latency;
        ll->parameters.timeout=ll->update.timeout;ll->parameters.window_offset=ll->update.window_offset;
        ll->parameters.window_size=ll->update.window_size;
        ll->anchor_min_us+=(uint64_t)ll->parameters.window_offset*1250u;
        ll->anchor_max_us=ll->anchor_min_us+(uint64_t)ll->parameters.window_size*1250u;
        ll->anchor_pending=1;ll->have_update=0;
    }
    if(ll->have_map && ll->event==ll->map_instant) {
        fun_radio_move(ll->parameters.map,ll->pending_map,5);
        ll->parameters.used=(uint8_t)fun_ble_ll_map_count(ll->pending_map);ll->have_map=0;
    }
    ll->unmapped=(uint8_t)((ll->unmapped+ll->parameters.hop)%37u);
    ll->channel=(uint8_t)fun_ble_ll_channel(ll->parameters.map,ll->unmapped);
}
static inline int fun_ble_ll_window_next(fun_ble_ll *ll,uint64_t now,fun_ble_ll_window *window)
{
    if(!ll || !window || now>UINT64_MAX-100000000u)return FUN_RADIO_INVALID;
    if(ll->state<FUN_BLE_LL_ESTABLISHING)return FUN_BLE_LL_STATE;
    if(ll->state!=FUN_BLE_LL_ESTABLISHING && now>=ll->last_valid_us &&
       now-ll->last_valid_us>=(uint64_t)ll->parameters.timeout*10000u) {
        fun_ble_ll_disconnect(ll,8);return FUN_BLE_LL_STATE;
    }
    for(unsigned skipped=0;skipped<8192u;++skipped) {
        if(ll->state<FUN_BLE_LL_ESTABLISHING)return FUN_BLE_LL_STATE;
        uint64_t interval=(uint64_t)ll->parameters.interval*1250u;
        if(ll->event_open && now+150u>=ll->anchor_min_us+interval) {
            fun_ble_ll_close_event(ll);continue;
        }
        if(ll->reply_pending)return FUN_BLE_LL_WAIT;
        uint64_t open,last;
        if(ll->event_open && ll->next_rx_us) {
            open=ll->next_rx_us>2u?ll->next_rx_us-2u:0;last=ll->next_rx_us+2u;
        } else {
            static const unsigned central_ppm[8]={500,250,150,100,75,50,30,20};
            uint64_t elapsed=ll->anchor_max_us>=ll->sync_us?ll->anchor_max_us-ll->sync_us:0;
            uint64_t widen=(elapsed*(central_ppm[ll->parameters.sca]+ll->local_ppm)+999999u)/1000000u+16u;
            if(widen+150u>=interval/2u) {fun_ble_ll_disconnect(ll,8);return FUN_BLE_LL_STATE;}
            open=ll->anchor_min_us>widen?ll->anchor_min_us-widen:0;
            last=ll->anchor_max_us+widen;
        }
        if(now>last+fun_ble_ll_airtime_us(29u)) {fun_ble_ll_close_event(ll);continue;}
        window->open_us=open;window->last_start_us=last;window->close_us=last+fun_ble_ll_airtime_us(29u);
        window->channel=ll->channel;window->access_address=ll->parameters.access_address;
        window->crc_init=ll->parameters.crc_init;window->event=ll->event;return 0;
    }
    fun_ble_ll_disconnect(ll,8);return FUN_BLE_LL_STATE;
}

static inline int fun_ble_ll_enqueue(fun_ble_ll *ll,unsigned llid,const uint8_t *data,
    unsigned bytes,unsigned terminate)
{
    if(bytes>27u || ll->queue_count>=FUN_BLE_LL_QUEUE)return FUN_RADIO_CAPACITY;
    fun_ble_ll_frame *frame=&ll->queue[(ll->queue_head+ll->queue_count)%FUN_BLE_LL_QUEUE];
    frame->llid=(uint8_t)llid;frame->bytes=(uint8_t)bytes;frame->terminate=(uint8_t)terminate;
    fun_radio_move(frame->data,data,bytes);++ll->queue_count;return 0;
}
static inline int fun_ble_ll_control(fun_ble_ll *ll,const uint8_t *data,unsigned bytes)
{
    if(!bytes)return FUN_RADIO_INVALID;
    if(ll->state==FUN_BLE_LL_TERMINATING)return FUN_BLE_LL_STATE;
    uint8_t response[9]={7,data[0]};unsigned count=2,op=data[0];
    if(op==2u) {
        if(bytes!=2u || !data[1])return FUN_RADIO_INVALID;
        ll->remote_terminate=1;ll->close_reason=data[1];ll->state=FUN_BLE_LL_TERMINATING;return 0;
    }
    if((op==7u && bytes==2u) || (op==0x0du && bytes==2u) || (op==9u && bytes==9u))return 0;
    if(op==8u && bytes==9u) {
        response[0]=9;for(unsigned n=1;n<9;++n)response[n]=0;count=9;
    } else if(op==0x0cu && bytes==6u) {
        if(ll->version_sent)return 0;
        response[0]=0x0c;response[1]=6;fun_radio_put16(response+2,ll->company);
        fun_radio_put16(response+4,1);count=6;
    } else if(op==3u && bytes==23u) {response[0]=0x0d;response[1]=0x1a;}
    else if(op==1u) {
        if(bytes!=8u || ll->have_map)return FUN_RADIO_INVALID;
        unsigned used=fun_ble_ll_map_count(data+1),instant=fun_radio_le16(data+6);
        unsigned distance=(uint16_t)(instant-ll->event);
        if(!distance || distance>=0x8000u) {fun_ble_ll_disconnect(ll,0x28);return FUN_BLE_LL_STATE;}
        if(used<2u)return FUN_RADIO_INVALID;
        fun_radio_move(ll->pending_map,data+1,5);ll->map_instant=(uint16_t)instant;ll->have_map=1;return 0;
    } else if(op==0u) {
        if(bytes!=12u || ll->have_update)return FUN_RADIO_INVALID;
        fun_ble_ll_parameters p=ll->parameters;
        p.window_size=data[1];p.window_offset=fun_radio_le16(data+2);p.interval=fun_radio_le16(data+4);
        p.latency=fun_radio_le16(data+6);p.timeout=fun_radio_le16(data+8);
        unsigned instant=fun_radio_le16(data+10),distance=(uint16_t)(instant-ll->event);
        if(!distance || distance>=0x8000u) {fun_ble_ll_disconnect(ll,0x28);return FUN_BLE_LL_STATE;}
        if(!fun_ble_ll_update_parameters_valid(&p,ll->parameters.interval))return FUN_RADIO_INVALID;
        ll->update=p;ll->update_instant=(uint16_t)instant;ll->have_update=1;return 0;
    }
    int result=fun_ble_ll_enqueue(ll,3,response,count,0);
    if(!result && op==0x0cu && bytes==6u)ll->version_sent=1;
    return result;
}

/* Require CRC and PDU validation before transitioning ESTABLISHING->CONNECTED
 * or locking/shifting the connection anchor. */
static inline int fun_ble_ll_receive(fun_ble_ll *ll,uint32_t aa,unsigned channel,
    uint64_t start,uint64_t end,const uint8_t *pdu,size_t bytes,int crc_ok)
{
    if(!ll || (!pdu && bytes) || end<start || end>UINT64_MAX-100000000u)return FUN_RADIO_INVALID;
    fun_ble_ll_window window;int result=fun_ble_ll_window_next(ll,start,&window);
    if(result)return result;
    if(aa!=window.access_address || channel!=window.channel)return FUN_RADIO_INVALID;
    if(start<window.open_us || start>window.last_start_us)return FUN_BLE_LL_DEADLINE;
    if(!crc_ok) {ll->event_open=1;fun_ble_ll_close_event(ll);return FUN_RADIO_CRC;}
    if(bytes<2u || bytes>29u || pdu[1]>27u || bytes!=(size_t)pdu[1]+2u ||
       (pdu[0]&0xe0u) || !(pdu[0]&3u) || ((pdu[0]&3u)==3u && !pdu[1]) ||
       end-start!=fun_ble_ll_airtime_us(bytes)) {
        ++ll->malformed;ll->event_open=1;fun_ble_ll_close_event(ll);return FUN_RADIO_INVALID;
    }
    if(!ll->event_open) {
        ll->anchor_min_us=ll->anchor_max_us=start;ll->sync_us=start;ll->anchor_pending=0;
        if(ll->state==FUN_BLE_LL_ESTABLISHING)ll->state=FUN_BLE_LL_CONNECTED;
    }
    ll->event_open=1;
    ll->last_valid_us=end;ll->last_rx_end_us=end;++ll->received;
    ll->peer_md=(pdu[0]>>4)&1u;
    if(ll->tx_active && ll->tx_sent && (((pdu[0]>>2)&1u)!=ll->tx_sn)) {
        unsigned terminate=ll->tx.terminate;ll->tx_active=ll->tx_sent=0;ll->tx_sn^=1u;
        if(terminate) {fun_ble_ll_disconnect(ll,ll->close_reason);return 0;}
    }
    if(ll->state==FUN_BLE_LL_TERMINATING)return 0;
    ll->reply_pending=1;ll->reply_us=end+FUN_BLE_LL_IFS_US;ll->next_rx_us=0;
    if(((pdu[0]>>3)&1u)!=ll->rx_sn) {++ll->duplicates;return FUN_BLE_LL_DUPLICATE;}
    unsigned llid=pdu[0]&3u;
    if(pdu[1] && ll->queue_count>=FUN_BLE_LL_QUEUE && !(llid==3u && pdu[2]==2u))
        return FUN_BLE_LL_BACKPRESSURE;
    if(llid==3u)result=fun_ble_ll_control(ll,pdu+2,pdu[1]);
    else {
        uint8_t response[FUN_BLE_L2CAP_RESPONSE_MAX];
        result=fun_ble_l2cap_push(&ll->l2cap,&ll->att,llid,pdu+2,pdu[1],response,sizeof(response));
        if(result>0)result=fun_ble_ll_enqueue(ll,2,response,(unsigned)result,0);
        else if(result<0) {++ll->malformed;result=0;}
    }
    if(ll->state<FUN_BLE_LL_ESTABLISHING)return FUN_BLE_LL_STATE;
    if(result==FUN_RADIO_CAPACITY)return FUN_BLE_LL_BACKPRESSURE;
    ll->rx_sn^=1u;return 0;
}

static inline int fun_ble_ll_tx_prepare(fun_ble_ll *ll,uint64_t now,uint8_t *out,
    size_t capacity,fun_ble_ll_job *job)
{
    if(!ll || !out || !job)return FUN_RADIO_INVALID;
    if(ll->state<FUN_BLE_LL_CONNECTED || !ll->reply_pending || ll->prepared_token)return FUN_BLE_LL_STATE;
    if(now>ll->reply_us+FUN_BLE_LL_TOLERANCE_US) {
        ++ll->missed_deadlines;fun_ble_ll_close_event(ll);return FUN_BLE_LL_DEADLINE;
    }
    if(capacity<29u)return FUN_RADIO_CAPACITY;
    unsigned candidate=ll->tx_active?ll->tx.bytes:ll->queue_count?ll->queue[ll->queue_head].bytes:0u;
    if(ll->reply_us+fun_ble_ll_airtime_us(candidate+2u)+150u>
       ll->anchor_min_us+(uint64_t)ll->parameters.interval*1250u) {
        ++ll->missed_deadlines;fun_ble_ll_close_event(ll);return FUN_BLE_LL_DEADLINE;
    }
    if(!ll->tx_active) {
        if(ll->queue_count) {
            ll->tx=ll->queue[ll->queue_head];ll->queue_head=(uint8_t)((ll->queue_head+1u)%FUN_BLE_LL_QUEUE);--ll->queue_count;
        } else {ll->tx.llid=1;ll->tx.bytes=ll->tx.terminate=0;}
        ll->tx_active=1;ll->tx_sent=0;
    }
    unsigned md=ll->queue_count!=0;
    ll->prepared_md=(uint8_t)md;
    out[0]=(uint8_t)(ll->tx.llid|(ll->rx_sn<<2)|(ll->tx_sn<<3)|(md<<4));out[1]=ll->tx.bytes;
    fun_radio_move(out+2,ll->tx.data,ll->tx.bytes);
    fun_ble_ll_job_init(ll,job,FUN_BLE_LL_DATA_JOB,ll->channel,ll->reply_us,ll->tx.bytes+2u,
        ll->parameters.access_address,ll->parameters.crc_init);
    return ll->tx.bytes+2;
}

static inline int fun_ble_ll_tx_complete(fun_ble_ll *ll,const fun_ble_ll_job *job,
    uint64_t actual_start,int success)
{
    if(!ll || !job || actual_start>UINT64_MAX-100000000u || !job->token || job->token!=ll->prepared_token ||
       job->kind!=ll->prepared_kind)return FUN_BLE_LL_STATE;
    ll->prepared_token=0;
    if(success && (actual_start+2u<job->start_us || actual_start>job->deadline_us)) {
        ++ll->missed_deadlines;success=0;
    }
    uint64_t end=actual_start+fun_ble_ll_airtime_us(job->bytes);
    if(job->kind==FUN_BLE_LL_ADV_JOB) {
        if(ll->state!=FUN_BLE_LL_ADVERTISING)return FUN_BLE_LL_STATE;
        if(success) {
            ll->adv_channel=job->channel;ll->adv_end_us=end;
            ll->adv_handled=0;
            ll->adv_listen_end_us=end+150u+fun_ble_ll_airtime_us(36u)+2u;
            if(ll->adv_index!=2u)ll->adv_due_us=end+1000u;
            ll->adv_index=(uint8_t)((ll->adv_index+1u)%3u);
        } else ll->adv_due_us=actual_start;
    } else if(job->kind==FUN_BLE_LL_DATA_JOB) {
        ll->reply_pending=0;
        if(success) {
            ll->tx_sent=1;
            if(ll->remote_terminate) {fun_ble_ll_disconnect(ll,ll->close_reason);return 0;}
            if(!ll->peer_md && !ll->prepared_md)fun_ble_ll_close_event(ll);
            else ll->next_rx_us=end+150u;
        } else fun_ble_ll_close_event(ll);
    }
    return success?0:FUN_BLE_LL_DEADLINE;
}

static inline int fun_ble_ll_terminate(fun_ble_ll *ll,unsigned reason)
{
    if(!ll || ll->state!=FUN_BLE_LL_CONNECTED || !reason || reason>255u)return FUN_BLE_LL_STATE;
    uint8_t data[2]={2,(uint8_t)reason};int result=fun_ble_ll_enqueue(ll,3,data,2,1);
    if(!result) {ll->state=FUN_BLE_LL_TERMINATING;ll->close_reason=(uint8_t)reason;}
    return result;
}
#endif

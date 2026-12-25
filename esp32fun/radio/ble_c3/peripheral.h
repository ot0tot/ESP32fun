/* SPDX-License-Identifier: MIT */
/* Source C3 BLE peripheral connection on the engine's format-3 events, where
 * the engine owns SN/NESN,
 * ACKs and retransmission; this file owns anchor tracking, the receive
 * window, the first-window search, and passing new packets to the portable
 * LL control, L2CAP and ATT code (fun_ble_ll.h). The caller schedules and
 * commits the event and waits for its entry to read done (state 3).
 *
 * Measured rules this encodes:
 * - CS +22 starts at unmapped channel 0; the engine adds the hop itself at
 *   each event start, so a skipped event must be stepped by hand.
 * - Both TX descriptors stay armed (next bit15 clear) with an empty PDU and
 *   a valid data pointer; the engine sets bit15 once one is sent.
 * - The receive window opens at the event time and lasts twice CS +26 (us).
 *   Native puts the expected packet start 15 us before the window's middle
 *  : event 0 at the transmit-window start minus widening with
 *   CS +26 = 1318 us, later events at the anchor minus CS +26 plus 15 us.
 *   Centring the event time on the anchor (open=0, the earlier layout)
 *   listens only after the anchor, so it misses early first packets.
 * - RX descriptors can complete after the entry reads done; a packet read
 *   late is projected onto this event by whole intervals.
 * - Only the packet nearest the window centre sets the anchor (the central's
 *   second packet of an event sits ~500 us later); before the first sync the
 *   earliest packet does.
 * - With open=0 wide windows catch only part of first events, so the scan
 *   option steps the window centre -1000..+1000 us in 500 us steps, +-600 us,
 *   until the first packet. With open=1 the first window covers the whole
 *   transmit window and the scan is off by default.
 */
#ifndef FUN_BLE_C3_PERIPHERAL_H
#define FUN_BLE_C3_PERIPHERAL_H
#include "connection.h"
#include "metadata.h"

#define FUN_BLE_C3_PERIPHERAL_SLOT 1u /* slot 0 belongs to advertising */
enum { FUN_BLE_C3_PERIPHERAL_RUN=0,FUN_BLE_C3_PERIPHERAL_SUPERVISION=1,
       FUN_BLE_C3_PERIPHERAL_TERMINATED=2 };

typedef struct {
    fun_ble_ll_parameters p;
    fun_ble_ll ll; /* LL control, L2CAP, ATT and the response queue only */
    fun_ble_c3_clock anchor,last_sync;
    int64_t scan_off; /* half-us: this event's window centre minus anchor */
    unsigned half,unmapped,events,received,misses,synced,ring_pos,rx_sn,scan;
    unsigned open; /* 1: window opens at the event time (native), 0: centred */
    unsigned rx_pdus,tx_pdus,duplicates,last_got,map_updates,parameter_updates;
    int64_t last_offset; /* half-us, the anchor correction of the last sync */
} fun_ble_c3_peripheral;

static inline void fun_ble_c3_clock_add(fun_ble_c3_clock *c,int64_t half_us)
{
    int64_t total=(int64_t)c->half_us+half_us,slots=total/625;
    if(total%625<0)--slots;
    c->half_us=(uint16_t)(total-slots*625);
    c->halfslot=(uint32_t)((int64_t)c->halfslot+slots)&0x0fffffffu;
}

/* CONNECT_IND (header + 34 bytes) addressed to adva. */
static inline int fun_ble_c3_connect_ind_parse(const uint8_t *ind,unsigned bytes,
    const uint8_t adva[6],fun_ble_ll_parameters *p)
{
    if(!ind || !adva || !p || bytes!=36u || (ind[0]&15u)!=5u || ind[1]!=34u ||
       memcmp(ind+8,adva,6))return -1;
    p->access_address=(uint32_t)ind[14]|(uint32_t)ind[15]<<8|(uint32_t)ind[16]<<16|(uint32_t)ind[17]<<24;
    p->crc_init=(uint32_t)ind[18]|(uint32_t)ind[19]<<8|(uint32_t)ind[20]<<16;
    p->window_size=ind[21];p->window_offset=(uint16_t)(ind[22]|ind[23]<<8);
    p->interval=(uint16_t)(ind[24]|ind[25]<<8);p->latency=(uint16_t)(ind[26]|ind[27]<<8);
    p->timeout=(uint16_t)(ind[28]|ind[29]<<8);
    memcpy(p->map,ind+30,5);p->hop=ind[35]&31u;p->sca=ind[35]>>5;
    p->used=(uint8_t)fun_ble_ll_map_count(p->map);
    return fun_ble_ll_parameters_valid(p) && fun_ble_ll_access_address_valid(p->access_address) &&
        p->hop>=5u && p->hop<=16u && p->used>=2u?0:-2;
}

static inline void fun_ble_c3_peripheral_arm_empty(fun_ble_c3_em *m,unsigned slot)
{
    uint8_t *tx=m->bytes+FUN_BLE_C3_TX+14u*slot;
    fun_ble_c3_put16(tx+2u,0x0001u);
    fun_ble_c3_put16(tx+4u,(uint16_t)(FUN_BLE_C3_PAYLOAD+64u*slot));
    FUN_BLE_C3_DMA_FENCE();
    fun_ble_c3_put16(tx,(uint16_t)(fun_ble_c3_le16(tx)&0x7fffu));
    FUN_BLE_C3_DMA_FENCE();
}

/* ind_start: the CONNECT_IND's packet start (metadata). rxptr: the engine's
 * current RX descriptor pointer (0x60031024), where reading resumes. */
static inline int fun_ble_c3_peripheral_start(fun_ble_c3_peripheral *c,fun_ble_c3_em *m,
    const fun_ble_ll_parameters *p,fun_ble_c3_clock ind_start,const uint8_t address[6],
    unsigned random_address,uint32_t rxptr)
{
    if(!c || !m || !p || !address || rxptr<FUN_BLE_C3_RX ||
       rxptr>=FUN_BLE_C3_RX+20u*FUN_BLE_C3_RX_COUNT)return -1;
    memset(c,0,sizeof(*c));
    c->p=*p;c->open=1;c->half=p->window_size*625u+64u;
    int r=fun_ble_ll_init(&c->ll,address,random_address,50u,0xffffu);
    if(r)return r;
    c->ll.state=FUN_BLE_LL_CONNECTED;c->ll.parameters=*p;
    c->ring_pos=(unsigned)((rxptr-FUN_BLE_C3_RX)/20u);
    /* First anchor: window centre = CONNECT_IND end (352 us after its start)
     * + 1.25 ms + WinOffset + half the window. */
    c->anchor=ind_start;c->last_sync=ind_start;
    fun_ble_c3_clock_add(&c->anchor,2*(352+1250+(int64_t)p->window_offset*1250+(int64_t)p->window_size*625));
    r=fun_ble_c3_connected_prepare(m,p,1u,c->half);
    if(r)return r;
    uint8_t *cs=m->bytes+FUN_BLE_C3_CS;
    fun_ble_c3_connected_channel(m,0);
    fun_ble_c3_put16(cs+38u,(uint16_t)(p->hop<<8|p->map[4]));
    for(unsigned slot=0;slot<2u;++slot)fun_ble_c3_peripheral_arm_empty(m,slot);
    return 0;
}

/* Apply an LL instant while the previous event is idle, before programming
 * this event. anchor already advanced by the OLD interval; WinOffset is
 * relative to that anchor. Keep the live channel map if both controls occur.
 * The engine owns the CSA1 remapping and channel sequence; only replace its
 * map fields, never the native sequence-number or in-flight TX state. */
static inline int fun_ble_c3_peripheral_updates(fun_ble_c3_peripheral *c,fun_ble_c3_em *m)
{
    c->ll.event=(uint16_t)c->events;
    if(c->ll.have_map){
        unsigned distance=(uint16_t)(c->ll.map_instant-c->ll.event);
        if(distance>=0x8000u)return -3;
        if(!distance){
            memcpy(c->p.map,c->ll.pending_map,5);c->p.used=(uint8_t)fun_ble_ll_map_count(c->p.map);
            memcpy(c->ll.parameters.map,c->p.map,5);c->ll.parameters.used=c->p.used;
            uint8_t *cs=m->bytes+FUN_BLE_C3_CS;
            fun_ble_c3_put16(cs+34u,fun_ble_c3_le16(c->p.map));
            fun_ble_c3_put16(cs+36u,fun_ble_c3_le16(c->p.map+2u));
            fun_ble_c3_put16(cs+38u,(uint16_t)((fun_ble_c3_le16(cs+38u)&0xff00u)|c->p.map[4]));
            c->ll.have_map=0;++c->map_updates;
        }
    }
    if(c->ll.have_update){
        unsigned distance=(uint16_t)(c->ll.update_instant-c->ll.event);
        if(distance>=0x8000u)return -3;
        if(!distance){
            const fun_ble_ll_parameters *p=&c->ll.update;
            c->p.interval=p->interval;c->p.latency=p->latency;c->p.timeout=p->timeout;
            c->p.window_offset=p->window_offset;c->p.window_size=p->window_size;
            c->ll.parameters=c->p;c->ll.have_update=0;++c->parameter_updates;
            fun_ble_c3_clock_add(&c->anchor,2*((int64_t)p->window_offset*1250+(int64_t)p->window_size*625));
            c->half=p->window_size*625u+64u;c->synced=0;
        }
    }
    return 0;
}

/* Next event. Returns 0 with when and duration_half_us set, or 1 if the
 * event is already too close (the caller retries; the channel was stepped). */
static inline int fun_ble_c3_peripheral_schedule(fun_ble_c3_peripheral *c,fun_ble_c3_em *m,
    fun_ble_c3_clock now,fun_ble_c3_clock *when,unsigned *duration_half_us)
{
    if(!c || !m || !when || !duration_half_us)return -1;
    int result=fun_ble_c3_peripheral_updates(c,m);if(result)return result;
    *when=c->anchor;c->scan_off=0;
    if(c->scan && !c->synced){
        c->scan_off=2*(int64_t)(((int)(c->events%5u)-2)*500);
        fun_ble_c3_clock_add(when,c->scan_off);c->half=600u;
    }
    if(c->open)fun_ble_c3_clock_add(when,-2*((int64_t)c->half-15));
    c->unmapped=(c->unmapped+c->p.hop)%37u;
    fun_ble_c3_put16(m->bytes+FUN_BLE_C3_CS+26u,(uint16_t)c->half);
    if(fun_ble_c3_clock_elapsed(*when,now)<200){
        /* The engine adds the hop only for events it runs. */
        uint8_t *field=m->bytes+FUN_BLE_C3_CS+22u;
        fun_ble_c3_put16(field,(uint16_t)((fun_ble_c3_le16(field)&0xffc0u)|c->unmapped));
        fun_ble_c3_clock_add(&c->anchor,2*(int64_t)c->p.interval*1250);++c->events;
        c->ll.event=(uint16_t)c->events;
        return 1;
    }
    *duration_half_us=(c->half*2u+728u)*2u;
    return 0;
}

static inline void fun_ble_c3_peripheral_receive(fun_ble_c3_peripheral *c,const uint8_t *pdu,int bytes)
{
    if(!c || !pdu || bytes<2 || bytes>29 || pdu[1]!=bytes-2 ||
       (pdu[0]&0xe0u) || !(pdu[0]&3u) || ((pdu[0]&3u)==3u && !pdu[1]))return;
    if(((pdu[0]>>3)&1u)!=c->rx_sn){++c->duplicates;return;} /* retransmission */
    c->rx_sn^=1u;
    if(!pdu[1] || c->ll.state<FUN_BLE_LL_CONNECTED)return;
    ++c->rx_pdus;unsigned llid=pdu[0]&3u;
    if(llid==3u)fun_ble_ll_control(&c->ll,pdu+2,pdu[1]);
    else{
        uint8_t response[FUN_BLE_L2CAP_RESPONSE_MAX];
        int r=fun_ble_l2cap_push(&c->ll.l2cap,&c->ll.att,llid,pdu+2,pdu[1],response,sizeof(response));
        if(r>0)fun_ble_ll_enqueue(&c->ll,2,response,(unsigned)r,0);
    }
}

/* After the event's entry reads done (and RX descriptors have completed):
 * consume the RX ring, publish queued responses into released TX
 * descriptors, and advance the anchor. sync_us: BLE1M sync position. */
static inline int fun_ble_c3_peripheral_complete(fun_ble_c3_peripheral *c,fun_ble_c3_em *m,unsigned sync_us)
{
    static const unsigned central_ppm[8]={500,250,150,100,75,50,30,20};
    if(!c || !m)return -1;
    c->ll.event=(uint16_t)c->events;
    unsigned got=0;int64_t sync_r=0,period=2*(int64_t)c->p.interval*1250;
    unsigned first=c->ring_pos;
    for(unsigned k=0;k<FUN_BLE_C3_RX_COUNT;++k){
        unsigned n=(first+k)%FUN_BLE_C3_RX_COUNT;
        uint8_t *rx=m->bytes+FUN_BLE_C3_RX+20u*n;
        if(!(fun_ble_c3_le16(rx)&0x8000u))break;
        c->ring_pos=(n+1u)%FUN_BLE_C3_RX_COUNT;
        fun_ble_c3_rx_metadata meta;
        if(!(fun_ble_c3_le16(rx+2u)&0x403du) && fun_ble_c3_rx_metadata_get(m,n,0,sync_us,&meta)>0){
            int64_t off=fun_ble_c3_clock_elapsed(meta.start,c->anchor);
            int64_t q=(off>=0?off+period/2:off-period/2)/period,r=off-q*period;
            int64_t dev=r-c->scan_off,mag=dev<0?-dev:dev;
            int better=!got || (c->synced?mag<(sync_r<0?-sync_r:sync_r):r<sync_r);
            if(mag<=2*(int64_t)c->half+200 && better){sync_r=r;got=1;}
            uint8_t pdu[66];uint16_t flags=0;
            fun_ble_c3_peripheral_receive(c,pdu,fun_ble_c3_rx_copy(m,n,0,pdu,sizeof(pdu),&flags));
        }
        fun_ble_c3_rx_release(m,n);
    }
    for(unsigned slot=0;slot<2u;++slot){
        uint8_t *tx=m->bytes+FUN_BLE_C3_TX+14u*slot;
        if(!(fun_ble_c3_le16(tx)&0x8000u))continue; /* still the engine's */
        if(c->ll.queue_count){
            fun_ble_ll_frame *f=&c->ll.queue[c->ll.queue_head];uint8_t out[29];
            out[0]=f->llid;out[1]=f->bytes;memcpy(out+2,f->data,f->bytes);
            if(!fun_ble_c3_connected_tx(m,slot,out,f->bytes+2u)){
                ++c->tx_pdus;c->ll.queue_head=(uint8_t)((c->ll.queue_head+1u)%FUN_BLE_LL_QUEUE);--c->ll.queue_count;
                continue;
            }
        }
        fun_ble_c3_peripheral_arm_empty(m,slot);
    }
    c->last_got=got;c->last_offset=got?sync_r:0;
    if(got){++c->received;c->misses=0;c->synced=1;fun_ble_c3_clock_add(&c->anchor,sync_r);c->last_sync=c->anchor;}
    else ++c->misses;
    ++c->events;
    if(c->ll.state==FUN_BLE_LL_TERMINATING)return FUN_BLE_C3_PERIPHERAL_TERMINATED;
    if((uint64_t)c->misses*c->p.interval*125u>=(uint64_t)c->p.timeout*1000u)return FUN_BLE_C3_PERIPHERAL_SUPERVISION;
    fun_ble_c3_clock_add(&c->anchor,period);
    int64_t since=fun_ble_c3_clock_elapsed(c->anchor,c->last_sync)/2;
    uint64_t wide=((uint64_t)(since<0?0:since)*(central_ppm[c->p.sca]+50u)+999999u)/1000000u+32u;
    if(!c->synced)wide+=c->p.window_size*625u;
    c->half=(unsigned)(wide>0x3fffu?0x3fffu:wide);
    return FUN_BLE_C3_PERIPHERAL_RUN;
}
#endif

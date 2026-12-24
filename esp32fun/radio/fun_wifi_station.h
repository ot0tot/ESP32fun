/* SPDX-License-Identifier: MIT */
/* Original allocation-free 802.11 station management for an external MAC/PHY.
 * Feed only integrity-checked MPDUs without FCS. This module owns no hardware
 * or IP stack. WPA2-PSK/CCMP requires a caller-owned fun_wifi_wpa2 context with
 * a PMK and cryptographic random source; the controlled port stays closed
 * until the four-way handshake completes. WPA1/SAE/PMF are not negotiated.
 */
#ifndef FUN_WIFI_STATION_H
#define FUN_WIFI_STATION_H
#include "fun_wifi_frame.h"
#include "fun_wifi_security.h"

#define FUN_WIFI_STATION_RATES_MAX 16u
#define FUN_WIFI_STATION_SSID_MAX 32u

enum {
    FUN_WIFI_STATION_BAD_STATE=-10, FUN_WIFI_STATION_NOT_READY=-11,
    FUN_WIFI_STATION_REJECTED=-12, FUN_WIFI_STATION_TIMEOUT=-13,
    FUN_WIFI_STATION_BAD_FRAME=-14, FUN_WIFI_STATION_BAD_RATES=-15,
    FUN_WIFI_STATION_SECURITY=-16, FUN_WIFI_STATION_STALE=-17,
    FUN_WIFI_STATION_TX_FAILED=-18
};
typedef enum {
    FUN_WIFI_STATION_IDLE, FUN_WIFI_STATION_AUTHENTICATING,
    FUN_WIFI_STATION_ASSOCIATING, FUN_WIFI_STATION_CONNECTED,
    FUN_WIFI_STATION_DISCONNECTING, FUN_WIFI_STATION_FAILED,
    FUN_WIFI_STATION_SECURITY_BLOCKED, FUN_WIFI_STATION_KEY_EXCHANGE
} fun_wifi_station_state;
enum { FUN_WIFI_SECURITY_OPEN, FUN_WIFI_SECURITY_WPA2_PSK };
enum {
    FUN_WIFI_STATION_EVENT_NONE, FUN_WIFI_STATION_EVENT_CONNECTED,
    FUN_WIFI_STATION_EVENT_DISCONNECTED, FUN_WIFI_STATION_EVENT_FAILED
};

typedef struct {
    uint8_t ssid[32],rates[16],ssid_bytes,rate_count,channel;
    uint8_t ssid_present,rates_present,rsn_present,wpa_present;
    uint8_t pairwise_ccmp,akm_psk,akm_sae,mfp_required,rsn_ie_bytes,rsn_ie[66];
} fun_wifi_management_ies;
typedef struct {
    uint8_t bssid[6],ssid[32],rates[16],ssid_bytes,rate_count,channel;
    uint8_t protected_network,rsn_present,wpa_present,pairwise_ccmp,akm_psk,akm_sae,mfp_required,rsn_ie_bytes,rsn_ie[66];
    uint16_t capability,beacon_interval_tu;
} fun_wifi_bss;

typedef struct { const uint8_t *cursor;size_t remaining; } fun_wifi_ie_cursor;
/* 1 item,0 exact end,negative malformed. A failed cursor remains unchanged. */
static inline int fun_wifi_ie_next(fun_wifi_ie_cursor *cursor,uint8_t *tag,
                                    const uint8_t **data,size_t *bytes)
{
    if(!cursor||!tag||!data||!bytes||(!cursor->cursor&&cursor->remaining))return FUN_RADIO_INVALID;
    if(!cursor->remaining)return 0;
    if(cursor->remaining<2u)return FUN_RADIO_TRUNCATED;
    size_t length=cursor->cursor[1];
    if(length>cursor->remaining-2u)return FUN_RADIO_TRUNCATED;
    *tag=cursor->cursor[0];*data=cursor->cursor+2;*bytes=length;
    cursor->cursor+=2u+length;cursor->remaining-=2u+length;return 1;
}
static inline int fun_wifi_station_unicast(const uint8_t address[6])
{
    uint8_t bits=0;for(unsigned i=0;i<6;++i)bits|=address[i];
    return bits&&!(address[0]&1u);
}
static inline int fun_wifi_station_rate_add(fun_wifi_management_ies *out,uint8_t rate)
{
    if(!(rate&127u))return FUN_WIFI_STATION_BAD_FRAME;
    for(unsigned i=0;i<out->rate_count;++i)
        if((out->rates[i]&127u)==(rate&127u)){out->rates[i]|=rate&128u;return 0;}
    if(out->rate_count==16u)return FUN_RADIO_CAPACITY;
    out->rates[out->rate_count++]=rate;return 0;
}
/* RSN/WPA suite counts are checked against the actual IE before every loop.
 * Parse security requirements; never treat their presence as implemented WPA. */
static inline int fun_wifi_station_rsn(const uint8_t *p,size_t n,int wpa,
                                       fun_wifi_management_ies *out)
{
    const uint8_t oui[3]={0, (uint8_t)(wpa?0x50:0x0f), (uint8_t)(wpa?0xf2:0xac)};
    if(n<8u||fun_radio_le16(p)!=1u)return FUN_WIFI_STATION_BAD_FRAME;
    p+=6;n-=6; /* version and group cipher suite */
    unsigned count=fun_radio_le16(p);p+=2;n-=2;
    if(!count||count>n/4u)return FUN_WIFI_STATION_BAD_FRAME;
    for(unsigned i=0;i<count;++i,p+=4,n-=4)
        if(fun_radio_equal(p,oui,3)&&p[3]==4)out->pairwise_ccmp=1;
    if(n<2u)return FUN_WIFI_STATION_BAD_FRAME;
    count=fun_radio_le16(p);p+=2;n-=2;
    if(!count||count>n/4u)return FUN_WIFI_STATION_BAD_FRAME;
    for(unsigned i=0;i<count;++i,p+=4,n-=4)if(fun_radio_equal(p,oui,3)){
        out->akm_psk|=p[3]==2;out->akm_sae|=p[3]==8;
    }
    if(!n)return 0;
    if(n<2u)return FUN_WIFI_STATION_BAD_FRAME;
    uint16_t capabilities=fun_radio_le16(p);p+=2;n-=2;
    out->mfp_required|=(capabilities>>6)&1u;
    if(!n)return 0;
    if(wpa||n<2u)return FUN_WIFI_STATION_BAD_FRAME;
    count=fun_radio_le16(p);p+=2;n-=2;
    if(count>n/16u)return FUN_WIFI_STATION_BAD_FRAME;
    p+=16u*count;n-=16u*count;
    (void)p;
    return n==0u||n==4u ? 0 : FUN_WIFI_STATION_BAD_FRAME;
}
static inline int fun_wifi_management_ies_parse(const uint8_t *data,size_t bytes,
                                                fun_wifi_management_ies *out)
{
    if(!out||(!data&&bytes))return FUN_RADIO_INVALID;
    fun_wifi_management_ies result={0};fun_wifi_ie_cursor cursor={data,bytes};
    unsigned seen=0;uint8_t tag;const uint8_t *p;size_t n;int status;
    while((status=fun_wifi_ie_next(&cursor,&tag,&p,&n))>0){
        unsigned known=tag==0?1u:tag==1?2u:tag==3?4u:tag==48?8u:tag==50?16u:0u;
        if(known&&(seen&known))return FUN_WIFI_STATION_BAD_FRAME;
        seen|=known;
        if(tag==0){
            if(n>32u)return FUN_WIFI_STATION_BAD_FRAME;
            result.ssid_present=1;result.ssid_bytes=(uint8_t)n;fun_radio_move(result.ssid,p,n);
        }else if(tag==1||tag==50){
            if(!n||(tag==1&&n>8u))return FUN_WIFI_STATION_BAD_FRAME;
            if(tag==1)result.rates_present=1;
            for(size_t i=0;i<n;++i){int error=fun_wifi_station_rate_add(&result,p[i]);if(error)return error;}
        }else if(tag==3){
            if(n!=1u||!p[0])return FUN_WIFI_STATION_BAD_FRAME;
            result.channel=p[0];
        }else if(tag==48){
            result.rsn_present=1;int error=fun_wifi_station_rsn(p,n,0,&result);if(error)return error;
            if(n+2u<=66u){result.rsn_ie[0]=48;result.rsn_ie[1]=(uint8_t)n;
                fun_radio_move(result.rsn_ie+2,p,n);result.rsn_ie_bytes=(uint8_t)(n+2u);}
        }else if(tag==221&&n>=4u&&p[0]==0&&p[1]==0x50&&p[2]==0xf2&&p[3]==1){
            if(result.wpa_present)return FUN_WIFI_STATION_BAD_FRAME;
            result.wpa_present=1;int error=fun_wifi_station_rsn(p+4,n-4u,1,&result);if(error)return error;
        }
    }
    if(status<0)return status;
    *out=result;return 0;
}
static inline int fun_wifi_bss_parse(const uint8_t *packet,size_t bytes,unsigned rx_channel,
                                     fun_wifi_bss *out)
{
    if(!out||rx_channel>255u)return FUN_RADIO_INVALID;
    fun_wifi_frame frame;int error=fun_wifi_frame_parse(packet,bytes,&frame);if(error)return error;
    unsigned subtype=frame.control&0xfcu;
    if((subtype!=0x80u&&subtype!=0x50u)||(frame.control&0xc700u)||(frame.sequence&15u)||
       !fun_wifi_station_unicast(frame.address3)||!fun_radio_equal(frame.address2,frame.address3,6))
        return FUN_WIFI_STATION_BAD_FRAME;
    const uint8_t broadcast[6]={255,255,255,255,255,255};
    if((subtype==0x80u&&!fun_radio_equal(frame.address1,broadcast,6))||
       (subtype==0x50u&&!fun_wifi_station_unicast(frame.address1)))return FUN_WIFI_STATION_BAD_FRAME;
    if(frame.body_bytes<12u)return FUN_RADIO_TRUNCATED;
    fun_wifi_management_ies ies;error=fun_wifi_management_ies_parse(frame.body+12,frame.body_bytes-12u,&ies);
    if(error)return error;
    if(!ies.ssid_present||!ies.rates_present||!ies.rate_count)return FUN_WIFI_STATION_BAD_FRAME;
    if(ies.channel&&rx_channel&&ies.channel!=rx_channel)return FUN_WIFI_STATION_BAD_FRAME;
    fun_wifi_bss result={0};fun_radio_move(result.bssid,frame.address3,6);
    fun_radio_move(result.ssid,ies.ssid,ies.ssid_bytes);fun_radio_move(result.rates,ies.rates,ies.rate_count);
    result.ssid_bytes=ies.ssid_bytes;result.rate_count=ies.rate_count;
    result.channel=ies.channel?ies.channel:(uint8_t)rx_channel;
    result.capability=fun_radio_le16(frame.body+10);result.beacon_interval_tu=fun_radio_le16(frame.body+8);
    result.rsn_present=ies.rsn_present;result.wpa_present=ies.wpa_present;
    result.pairwise_ccmp=ies.pairwise_ccmp;result.akm_psk=ies.akm_psk;result.akm_sae=ies.akm_sae;
    result.mfp_required=ies.mfp_required;result.rsn_ie_bytes=ies.rsn_ie_bytes;
    fun_radio_move(result.rsn_ie,ies.rsn_ie,ies.rsn_ie_bytes);
    result.protected_network=(uint8_t)(!!(result.capability&16u)||ies.rsn_present||ies.wpa_present);
    *out=result;return 0;
}

typedef struct {
    uint8_t address[6],ssid[32],rates[16],ssid_bytes,rate_count,security,attempt_limit;
    uint16_t capability,listen_interval;
    uint32_t response_timeout_ms,retry_delay_ms,join_timeout_ms,beacon_timeout_ms;
} fun_wifi_station_config;
typedef struct {
    uint32_t token;uint16_t sequence;uint8_t subtype,attempt;
} fun_wifi_station_tx_info;
typedef struct {
    fun_wifi_station_config config;fun_wifi_bss bss;fun_wifi_wpa2 *security;
    fun_wifi_station_state state;
    uint8_t initialized,reassociate,previous_valid,previous_bssid[6];
    uint8_t rates[16],rate_count,attempts,inflight,awaiting_response,pending,tx_subtype;
    uint8_t event,last_rx_valid,last_rx_subtype,security_inflight;
    uint16_t next_sequence,tx_sequence,last_rx_sequence,aid,peer_status,disconnect_reason;
    uint32_t token_counter,inflight_token,next_tx_ms,deadline_ms,join_deadline_ms,last_beacon_ms,security_token;
    int error;
} fun_wifi_station;

/* Caller must advertise only rates actually supported by its MAC/PHY.
 * This management module does not qualify those radio modes. */
static inline void fun_wifi_station_config_defaults(fun_wifi_station_config *out)
{
    fun_wifi_station_config result={0};result.attempt_limit=3;result.listen_interval=1;
    result.response_timeout_ms=500;result.retry_delay_ms=100;
    result.join_timeout_ms=4000;result.beacon_timeout_ms=3000;
    if(out)*out=result;
}
static inline int fun_wifi_station_init(fun_wifi_station *out,const fun_wifi_station_config *config)
{
    if(!out||!config||!fun_wifi_station_unicast(config->address)||!config->ssid_bytes||config->ssid_bytes>32u||
       !config->rate_count||config->rate_count>16u||config->security>FUN_WIFI_SECURITY_WPA2_PSK||
       !config->attempt_limit||config->attempt_limit>8u||!config->listen_interval||
       !config->response_timeout_ms||config->response_timeout_ms>60000u||config->retry_delay_ms>60000u||
       !config->join_timeout_ms||config->join_timeout_ms>600000u||config->beacon_timeout_ms>600000u)
        return FUN_RADIO_INVALID;
    for(unsigned i=0;i<config->rate_count;++i){
        if(!(config->rates[i]&127u))return FUN_RADIO_INVALID;
        for(unsigned j=0;j<i;++j)if((config->rates[i]&127u)==(config->rates[j]&127u))return FUN_RADIO_INVALID;
    }
    fun_wifi_station result={0};result.config=*config;result.initialized=1;*out=result;return 0;
}
static inline int fun_wifi_station_ready(const fun_wifi_station *station)
{
    return station&&station->initialized&&station->state==FUN_WIFI_STATION_CONNECTED&&
        (station->config.security==FUN_WIFI_SECURITY_OPEN ? !station->bss.protected_network : fun_wifi_wpa2_ready(station->security));
}
/* Security storage and credentials remain caller-owned for the station lifetime. */
static inline int fun_wifi_station_bind_wpa2(fun_wifi_station *station,fun_wifi_wpa2 *security)
{
    if(!station||!station->initialized||station->config.security!=FUN_WIFI_SECURITY_WPA2_PSK||
       !security||!security->initialized||!fun_radio_equal(station->config.address,security->own,6))return FUN_RADIO_INVALID;
    if(station->state==FUN_WIFI_STATION_AUTHENTICATING||station->state==FUN_WIFI_STATION_ASSOCIATING||
       station->state==FUN_WIFI_STATION_CONNECTED||station->state==FUN_WIFI_STATION_KEY_EXCHANGE)return FUN_WIFI_STATION_BAD_STATE;
    station->security=security;return 0;
}
static inline int fun_wifi_station_due(uint32_t now,uint32_t deadline)
{ return (uint32_t)(now-deadline)<0x80000000u; }
static inline void fun_wifi_station_failure(fun_wifi_station *station,int error)
{
    unsigned disconnect=station->state==FUN_WIFI_STATION_DISCONNECTING;
    station->state=disconnect?FUN_WIFI_STATION_IDLE:FUN_WIFI_STATION_FAILED;
    station->event=disconnect?FUN_WIFI_STATION_EVENT_DISCONNECTED:FUN_WIFI_STATION_EVENT_FAILED;
    station->pending=station->inflight=station->awaiting_response=station->security_inflight=0;station->aid=0;station->error=error;
    if(station->security)fun_wifi_wpa2_stop(station->security);
}
static inline int fun_wifi_station_negotiate(const fun_wifi_station_config *config,
    const uint8_t *rates,unsigned count,uint8_t *out,uint8_t *out_count)
{
    if(!config||!rates||!out||!out_count||!count||count>16u||config->rate_count>16u)return FUN_RADIO_INVALID;
    unsigned common=0;
    for(unsigned i=0;i<count;++i){
        /* Ignore 802.11n/ac/ax BSS Membership Selectors (0xfd..0xff). */
        if(rates[i]>=0xfdu)continue;
        unsigned supported=0;
        for(unsigned j=0;j<config->rate_count;++j)if((rates[i]&127u)==(config->rates[j]&127u))supported=1;
        if(!supported&&(rates[i]&128u))return FUN_WIFI_STATION_BAD_RATES;
        if(supported){if(common>=16u)return FUN_RADIO_CAPACITY;out[common++]=rates[i];}
    }
    if(!common)return FUN_WIFI_STATION_BAD_RATES;
    *out_count=(uint8_t)common;return 0;
}
/* Stateless discovery policy shared with join. A compatible BSS does not
 * imply credentials or a radio channel are configured. No caller state or
 * security keys are changed, including on an unsupported security/rate set. */
static inline int fun_wifi_station_compatible(const fun_wifi_station_config *config,
                                                  const fun_wifi_bss *bss)
{
    if(!config||!bss||!fun_wifi_station_unicast(config->address)||
       !config->ssid_bytes||config->ssid_bytes>32u||!config->rate_count||config->rate_count>16u||
       config->security>FUN_WIFI_SECURITY_WPA2_PSK||
       !fun_wifi_station_unicast(bss->bssid)||fun_radio_equal(bss->bssid,config->address,6)||
       !bss->channel||bss->ssid_bytes!=config->ssid_bytes||bss->ssid_bytes>32u||
       !fun_radio_equal(bss->ssid,config->ssid,bss->ssid_bytes)||!bss->rate_count||bss->rate_count>16u||
       !(bss->capability&1u)||(bss->capability&2u))return FUN_RADIO_INVALID;
    unsigned protected_bss=bss->protected_network||bss->rsn_present||bss->wpa_present||(bss->capability&16u);
    if((config->security==FUN_WIFI_SECURITY_OPEN&&protected_bss)||
       (config->security==FUN_WIFI_SECURITY_WPA2_PSK&&
        (!(bss->capability&16u)||!bss->rsn_present||
         !fun_wifi_wpa2_rsn_compatible(bss->rsn_ie,bss->rsn_ie_bytes))))return FUN_WIFI_STATION_NOT_READY;
    uint8_t rates[16],count=0;
    return fun_wifi_station_negotiate(config,bss->rates,bss->rate_count,rates,&count);
}
static inline void fun_wifi_station_pending(fun_wifi_station *station,uint8_t subtype,uint32_t now)
{
    station->pending=1;station->tx_subtype=subtype;station->attempts=station->inflight=station->awaiting_response=0;
    station->tx_sequence=station->next_sequence;station->next_sequence=(uint16_t)((station->next_sequence+1u)&4095u);
    station->next_tx_ms=now;
}
/* Select a parsed BSS from the caller's scan. Retune the radio to bss.channel
 * before servicing TX. WPA2 requires an initialized bound security context.
 * reassociate=1 requires a previous successful association and sends its AP
 * address in the reassociation request after authenticating the new AP. */
static inline int fun_wifi_station_join(fun_wifi_station *station,const fun_wifi_bss *bss,
                                         unsigned reassociate,uint32_t now)
{
    if(!station||!station->initialized||!bss||reassociate>1u)return FUN_RADIO_INVALID;
    if(station->state==FUN_WIFI_STATION_AUTHENTICATING||station->state==FUN_WIFI_STATION_ASSOCIATING||
       station->state==FUN_WIFI_STATION_DISCONNECTING||station->state==FUN_WIFI_STATION_KEY_EXCHANGE||
       (station->state==FUN_WIFI_STATION_CONNECTED&&!reassociate))return FUN_WIFI_STATION_BAD_STATE;
    if(reassociate&&!station->previous_valid)return FUN_WIFI_STATION_BAD_STATE;
    int compatible=fun_wifi_station_compatible(&station->config,bss);
    if(compatible==FUN_RADIO_INVALID)return compatible;
    unsigned security_ready=station->config.security==FUN_WIFI_SECURITY_WPA2_PSK&&station->security&&
        station->security->initialized;
    if(compatible==FUN_WIFI_STATION_NOT_READY||
       (station->config.security==FUN_WIFI_SECURITY_WPA2_PSK&&!security_ready)){
        if(reassociate&&station->state==FUN_WIFI_STATION_CONNECTED)return FUN_WIFI_STATION_NOT_READY;
        station->bss=*bss;station->event=FUN_WIFI_STATION_EVENT_FAILED;station->peer_status=station->aid=0;
        station->error=FUN_WIFI_STATION_NOT_READY;station->reassociate=(uint8_t)reassociate;station->last_rx_valid=0;
        station->state=FUN_WIFI_STATION_SECURITY_BLOCKED;station->pending=station->inflight=station->awaiting_response=station->security_inflight=0;
        if(station->security)fun_wifi_wpa2_stop(station->security);
        return station->error;
    }
    uint8_t rates[16],rate_count=0;
    int error=fun_wifi_station_negotiate(&station->config,bss->rates,bss->rate_count,rates,&rate_count);
    if(error){
        if(reassociate&&station->state==FUN_WIFI_STATION_CONNECTED)return error;
        station->bss=*bss;station->reassociate=(uint8_t)reassociate;
        fun_wifi_station_failure(station,error);return error;
    }
    station->bss=*bss;station->event=FUN_WIFI_STATION_EVENT_NONE;station->peer_status=station->aid=0;
    station->error=0;station->reassociate=(uint8_t)reassociate;station->last_rx_valid=0;
    fun_radio_move(station->rates,rates,rate_count);station->rate_count=rate_count;
    if(station->security)fun_wifi_wpa2_stop(station->security);
    station->security_inflight=0;
    station->state=FUN_WIFI_STATION_AUTHENTICATING;station->join_deadline_ms=now+station->config.join_timeout_ms;
    fun_wifi_station_pending(station,0xb0u,now);return 0;
}
static inline void fun_wifi_station_retry(fun_wifi_station *station,uint32_t now,int error)
{
    station->inflight=station->awaiting_response=0;
    if(station->attempts>=station->config.attempt_limit)fun_wifi_station_failure(station,error);
    else station->next_tx_ms=now+station->config.retry_delay_ms;
}
static inline int fun_wifi_station_security_poll(fun_wifi_station *station,uint32_t now)
{
    if(station->config.security!=FUN_WIFI_SECURITY_WPA2_PSK||
       (station->state!=FUN_WIFI_STATION_KEY_EXCHANGE&&station->state!=FUN_WIFI_STATION_CONNECTED))return 0;
    if(!station->security){fun_wifi_station_failure(station,FUN_WIFI_STATION_NOT_READY);return station->error;}
    int error=fun_wifi_wpa2_poll(station->security,now);
    if(error){fun_wifi_station_failure(station,error);return error;}
    if(station->security_inflight&&(!station->security->inflight||station->security->tx_token!=station->security_token)){
        station->security_inflight=station->inflight=0;
    }
    if(fun_wifi_wpa2_ready(station->security)){
        if(station->state==FUN_WIFI_STATION_KEY_EXCHANGE){
            station->state=FUN_WIFI_STATION_CONNECTED;station->event=FUN_WIFI_STATION_EVENT_CONNECTED;
            station->previous_valid=1;fun_radio_move(station->previous_bssid,station->bss.bssid,6);station->last_beacon_ms=now;
        }
    }else station->state=FUN_WIFI_STATION_KEY_EXCHANGE;
    return 0;
}
/* Call from the main loop even when no RX/TX completes. Millisecond time must
 * advance monotonically modulo2^32, with calls less than2^31ms apart. */
static inline int fun_wifi_station_poll(fun_wifi_station *station,uint32_t now)
{
    if(!station||!station->initialized)return FUN_RADIO_INVALID;
    if(station->state==FUN_WIFI_STATION_AUTHENTICATING||station->state==FUN_WIFI_STATION_ASSOCIATING){
        if(fun_wifi_station_due(now,station->join_deadline_ms)){
            fun_wifi_station_failure(station,FUN_WIFI_STATION_TIMEOUT);return station->error;
        }
    }
    int security_error=fun_wifi_station_security_poll(station,now);if(security_error)return security_error;
    if(!station->security_inflight&&(station->inflight||station->awaiting_response)&&fun_wifi_station_due(now,station->deadline_ms)){
        fun_wifi_station_retry(station,now,FUN_WIFI_STATION_TIMEOUT);
        if(station->error)return station->error;
    }
    if(station->state==FUN_WIFI_STATION_CONNECTED&&station->config.beacon_timeout_ms&&
       (uint32_t)(now-station->last_beacon_ms)>=station->config.beacon_timeout_ms){
        station->disconnect_reason=4;station->state=FUN_WIFI_STATION_IDLE;station->aid=0;
        station->error=FUN_WIFI_STATION_TIMEOUT;station->event=FUN_WIFI_STATION_EVENT_DISCONNECTED;
        if(station->security)fun_wifi_wpa2_stop(station->security);
        return station->error;
    }
    return 0;
}
/* Positive return is a management MPDU excluding FCS. Queue it once and pass
 * its token to tx_done, including queue rejection. Stale completions cannot
 * advance a later authentication/association transaction. Capacity failure
 * consumes neither an attempt nor a TX token. */
static inline int fun_wifi_station_tx(fun_wifi_station *station,uint32_t now,
    uint8_t *out,size_t capacity,fun_wifi_station_tx_info *info)
{
    if(!station||!out||!info||!station->initialized)return FUN_RADIO_INVALID;
    int error=fun_wifi_station_poll(station,now);if(error)return error;
    if(station->config.security==FUN_WIFI_SECURITY_WPA2_PSK&&station->security&&
       (station->state==FUN_WIFI_STATION_KEY_EXCHANGE||station->state==FUN_WIFI_STATION_CONNECTED)){
        if(!station->security->pending||station->inflight)return 0;
        unsigned protect=station->security->tx_protected&&fun_wifi_wpa2_ready(station->security);
        if(capacity<32u+station->security->tx_bytes+16u*protect)return FUN_RADIO_CAPACITY;
        uint32_t security_token=0;int count=fun_wifi_wpa2_tx(station->security,now,out+32,capacity-32u,&security_token);
        if(count<=0)return count;
        unsigned sequence=station->next_sequence;station->next_sequence=(uint16_t)((sequence+1u)&4095u);
        count=fun_wifi_data_build(out,capacity,1,station->bss.bssid,station->config.address,station->bss.bssid,
            sequence,0x888e,out+32,(unsigned)count);
        if(count<0)return count;
        if(protect){count=fun_wifi_wpa2_seal(station->security,out,(unsigned)count,out,capacity);
            if(count<0){(void)fun_wifi_wpa2_tx_done(station->security,security_token,0,now);return count;}}
        station->inflight=station->security_inflight=1;station->security_token=security_token;
        if(!++station->token_counter)++station->token_counter;
        station->inflight_token=station->token_counter;
        *info=(fun_wifi_station_tx_info){station->inflight_token,(uint16_t)sequence,8,station->security->attempts};return count;
    }
    if(!station->pending||station->inflight||station->awaiting_response||!fun_wifi_station_due(now,station->next_tx_ms))return 0;
    uint8_t subtype=station->tx_subtype;size_t bytes;
    unsigned rate_first=station->rate_count<8u?station->rate_count:8u;
    if(subtype==0xb0u)bytes=30u;
    else if(subtype==0xc0u||subtype==0xa0u)bytes=26u;
    else bytes=24u+(station->reassociate?10u:4u)+2u+station->config.ssid_bytes+2u+rate_first+
               (station->rate_count>8u?2u+station->rate_count-8u:0u)+
               (station->config.security==FUN_WIFI_SECURITY_WPA2_PSK?22u:0u);
    if(capacity<bytes)return FUN_RADIO_CAPACITY;
    uint16_t control=(uint16_t)(subtype|(station->attempts?0x800u:0u));
    fun_wifi_header(out,control,station->bss.bssid,station->config.address,station->bss.bssid,station->tx_sequence);
    if(subtype==0xb0u){fun_radio_put16(out+24,0);fun_radio_put16(out+26,1);fun_radio_put16(out+28,0);}
    else if(subtype==0xc0u||subtype==0xa0u)fun_radio_put16(out+24,station->disconnect_reason);
    else {
        fun_radio_put16(out+24,(uint16_t)(1u|(station->config.capability&0x420u)|
            (station->config.security==FUN_WIFI_SECURITY_WPA2_PSK?16u:0u)));
        fun_radio_put16(out+26,station->config.listen_interval);
        unsigned offset=28;
        if(station->reassociate){fun_radio_move(out+offset,station->previous_bssid,6);offset+=6;}
        out[offset++]=0;out[offset++]=station->config.ssid_bytes;
        fun_radio_move(out+offset,station->config.ssid,station->config.ssid_bytes);offset+=station->config.ssid_bytes;
        out[offset++]=1;out[offset++]=(uint8_t)rate_first;fun_radio_move(out+offset,station->rates,rate_first);offset+=rate_first;
        if(station->rate_count>8u){out[offset++]=50;out[offset++]=(uint8_t)(station->rate_count-8u);
            fun_radio_move(out+offset,station->rates+8,station->rate_count-8u);offset+=station->rate_count-8u;}
        if(station->config.security==FUN_WIFI_SECURITY_WPA2_PSK)fun_radio_move(out+offset,fun_wifi_wpa2_rsn_ie,22);
    }
    ++station->attempts;station->inflight=1;station->deadline_ms=now+station->config.response_timeout_ms;
    if(!++station->token_counter)++station->token_counter;
    station->inflight_token=station->token_counter;
    *info=(fun_wifi_station_tx_info){station->inflight_token,station->tx_sequence,subtype,station->attempts};
    return (int)bytes;
}
static inline int fun_wifi_station_tx_done(fun_wifi_station *station,uint32_t token,int success,uint32_t now)
{
    if(!station||!station->initialized||(success!=0&&success!=1))return FUN_RADIO_INVALID;
    if(!station->inflight||token!=station->inflight_token)return FUN_WIFI_STATION_STALE;
    int error=fun_wifi_station_poll(station,now);if(error)return error;
    if(!station->inflight)return FUN_WIFI_STATION_STALE;
    station->inflight=0;
    if(station->security_inflight){
        station->security_inflight=0;
        error=fun_wifi_wpa2_tx_done(station->security,station->security_token,success,now);
        if(error){fun_wifi_station_failure(station,error);return error;}
        return fun_wifi_station_security_poll(station,now);
    }
    if(!success){fun_wifi_station_retry(station,now,FUN_WIFI_STATION_TX_FAILED);return station->error;}
    if(station->state==FUN_WIFI_STATION_DISCONNECTING){
        station->state=FUN_WIFI_STATION_IDLE;station->pending=0;station->event=FUN_WIFI_STATION_EVENT_DISCONNECTED;return 0;
    }
    station->awaiting_response=1;station->deadline_ms=now+station->config.response_timeout_ms;return 0;
}
static inline int fun_wifi_station_rx_ex(fun_wifi_station *station,const uint8_t *packet,size_t bytes,
    int was_protected,uint32_t now)
{
    if(!station||!station->initialized)return FUN_RADIO_INVALID;
    int error=fun_wifi_station_poll(station,now);if(error)return error;
    fun_wifi_frame frame;error=fun_wifi_frame_parse(packet,bytes,&frame);if(error)return error;
    if((frame.control&12u)==8u){
        if(station->config.security!=FUN_WIFI_SECURITY_WPA2_PSK||!station->security||
           (station->state!=FUN_WIFI_STATION_KEY_EXCHANGE&&station->state!=FUN_WIFI_STATION_CONNECTED)||
           (frame.control&0x4300u)!=0x200u||!fun_radio_equal(frame.address2,station->bss.bssid,6)||
           !fun_radio_equal(frame.address1,station->config.address,6))return 0;
        fun_wifi_msdu msdu;error=fun_wifi_data_parse(packet,bytes,&msdu);if(error)return error;
        if(msdu.ether_type!=0x888eu)return 0;
        error=fun_wifi_wpa2_receive_ex(station->security,msdu.payload,msdu.bytes,was_protected,now);if(error)return error;
        error=fun_wifi_station_security_poll(station,now);return error?error:1;
    }
    if((frame.control&0xcu)||(frame.control&0xc700u)||(frame.sequence&15u))return FUN_WIFI_STATION_BAD_FRAME;
    if(!fun_radio_equal(frame.address2,station->bss.bssid,6)||!fun_radio_equal(frame.address3,station->bss.bssid,6))return 0;
    unsigned subtype=frame.control&0xf0u;
    if(subtype==0x80u||subtype==0x50u){
        if(station->state!=FUN_WIFI_STATION_CONNECTED)return 0;
        if(subtype==0x50u&&!fun_radio_equal(frame.address1,station->config.address,6))return 0;
        fun_wifi_bss bss;error=fun_wifi_bss_parse(packet,bytes,station->bss.channel,&bss);if(error)return error;
        if(bss.ssid_bytes!=station->config.ssid_bytes||!fun_radio_equal(bss.ssid,station->config.ssid,bss.ssid_bytes))return 0;
        if(station->config.security==FUN_WIFI_SECURITY_OPEN&&bss.protected_network){
            fun_wifi_station_failure(station,FUN_WIFI_STATION_SECURITY);return station->error;}
        /* Ignore RSN mismatches in unauthenticated Beacons/Probe Responses
         * while connected to WPA2; rely on authenticated EAPOL/timeout/roam. */
        if(station->config.security==FUN_WIFI_SECURITY_WPA2_PSK&&
           !fun_wifi_wpa2_rsn_compatible(bss.rsn_ie,bss.rsn_ie_bytes))return 0;
        station->last_beacon_ms=now;return 2;
    }
    const uint8_t broadcast[6]={255,255,255,255,255,255};
    if(!fun_radio_equal(frame.address1,station->config.address,6)&&
       !((subtype==0xa0u||subtype==0xc0u)&&fun_radio_equal(frame.address1,broadcast,6)))return 0;
    if(station->last_rx_valid&&(frame.control&0x800u)&&station->last_rx_subtype==subtype&&
       station->last_rx_sequence==(frame.sequence>>4))return 0;
    if(subtype==0xa0u||subtype==0xc0u){
        if(frame.body_bytes!=2u)return FUN_WIFI_STATION_BAD_FRAME;
        if(station->state!=FUN_WIFI_STATION_CONNECTED&&station->state!=FUN_WIFI_STATION_AUTHENTICATING&&
           station->state!=FUN_WIFI_STATION_ASSOCIATING&&station->state!=FUN_WIFI_STATION_KEY_EXCHANGE)return 0;
        station->disconnect_reason=fun_radio_le16(frame.body);
        if(!station->disconnect_reason)return FUN_WIFI_STATION_BAD_FRAME;
        station->state=FUN_WIFI_STATION_IDLE;station->aid=0;station->pending=station->inflight=station->awaiting_response=0;
        station->security_inflight=0;if(station->security)fun_wifi_wpa2_stop(station->security);
        station->event=FUN_WIFI_STATION_EVENT_DISCONNECTED;station->error=0;
    }else if(subtype==0xb0u){
        if(station->state!=FUN_WIFI_STATION_AUTHENTICATING||!station->attempts)return 0;
        if(frame.body_bytes<6u)return FUN_WIFI_STATION_BAD_FRAME;
        if(fun_radio_le16(frame.body)!=0u||fun_radio_le16(frame.body+2)!=2u)return 0;
        station->peer_status=fun_radio_le16(frame.body+4);
        if(station->peer_status){fun_wifi_station_failure(station,FUN_WIFI_STATION_REJECTED);return station->error;}
        station->state=FUN_WIFI_STATION_ASSOCIATING;
        fun_wifi_station_pending(station,(uint8_t)(station->reassociate?0x20u:0u),now);
    }else if(subtype==0x10u||subtype==0x30u){
        if(station->state!=FUN_WIFI_STATION_ASSOCIATING||!station->attempts||
           subtype!=(station->reassociate?0x30u:0x10u))return 0;
        if(frame.body_bytes<6u)return FUN_WIFI_STATION_BAD_FRAME;
        station->peer_status=fun_radio_le16(frame.body+2);
        if(station->peer_status){fun_wifi_station_failure(station,FUN_WIFI_STATION_REJECTED);return station->error;}
        uint16_t aid=fun_radio_le16(frame.body+4);
        if((aid&0xc000u)!=0xc000u||!(aid&0x3fffu)||(aid&0x3fffu)>2007u)return FUN_WIFI_STATION_BAD_FRAME;
        fun_wifi_management_ies ies;error=fun_wifi_management_ies_parse(frame.body+6,frame.body_bytes-6u,&ies);if(error)return error;
        unsigned protected_response=!!(fun_radio_le16(frame.body)&16u);
        if((station->config.security==FUN_WIFI_SECURITY_OPEN&&(protected_response||ies.rsn_present||ies.wpa_present))||
           (station->config.security==FUN_WIFI_SECURITY_WPA2_PSK&&(!protected_response||
             (ies.rsn_present&&!fun_wifi_wpa2_rsn_compatible(ies.rsn_ie,ies.rsn_ie_bytes))))){
            fun_wifi_station_failure(station,FUN_WIFI_STATION_SECURITY);return station->error;
        }
        if(!ies.rates_present)return FUN_WIFI_STATION_BAD_FRAME;
        uint8_t rates[16],count;error=fun_wifi_station_negotiate(&station->config,ies.rates,ies.rate_count,rates,&count);if(error)return error;
        fun_radio_move(station->rates,rates,count);station->rate_count=count;
        station->aid=aid&0x3fffu;station->pending=station->inflight=station->awaiting_response=0;station->last_beacon_ms=now;
        if(station->config.security==FUN_WIFI_SECURITY_WPA2_PSK){
            error=fun_wifi_wpa2_start(station->security,station->bss.bssid,station->bss.rsn_ie,station->bss.rsn_ie_bytes,now);
            if(error){fun_wifi_station_failure(station,error);return error;}
            station->state=FUN_WIFI_STATION_KEY_EXCHANGE;station->event=FUN_WIFI_STATION_EVENT_NONE;
        }else{
            station->state=FUN_WIFI_STATION_CONNECTED;station->previous_valid=1;
            fun_radio_move(station->previous_bssid,station->bss.bssid,6);station->event=FUN_WIFI_STATION_EVENT_CONNECTED;
        }
        station->error=0;
    }else return 0;
    station->last_rx_valid=1;station->last_rx_subtype=(uint8_t)subtype;
    station->last_rx_sequence=frame.sequence>>4;return 1;
}
static inline int fun_wifi_station_rx(fun_wifi_station *station,const uint8_t *packet,size_t bytes,uint32_t now)
{return fun_wifi_station_rx_ex(station,packet,bytes,0,now);}
static inline int fun_wifi_station_disconnect(fun_wifi_station *station,unsigned reason,int deauthenticate,uint32_t now)
{
    if(!station||!station->initialized||!reason||reason>65535u||(deauthenticate!=0&&deauthenticate!=1))return FUN_RADIO_INVALID;
    if(station->state!=FUN_WIFI_STATION_CONNECTED&&station->state!=FUN_WIFI_STATION_AUTHENTICATING&&
       station->state!=FUN_WIFI_STATION_ASSOCIATING&&station->state!=FUN_WIFI_STATION_KEY_EXCHANGE)return FUN_WIFI_STATION_BAD_STATE;
    station->disconnect_reason=(uint16_t)reason;station->aid=0;station->error=0;
    station->state=FUN_WIFI_STATION_DISCONNECTING;station->security_inflight=0;
    if(station->security)fun_wifi_wpa2_stop(station->security);
    fun_wifi_station_pending(station,(uint8_t)(deauthenticate?0xc0u:0xa0u),now);return 0;
}
/* When a protected EAPOL/group-key packet arrives, decrypt into caller scratch
 * then feed the management/security state machine. Plain initial EAPOL uses rx. */
static inline int fun_wifi_station_rx_secure(fun_wifi_station *station,const uint8_t *packet,size_t bytes,
    uint8_t *scratch,size_t capacity,uint32_t now)
{
    if(!station||!packet||bytes<2u)return FUN_RADIO_INVALID;
    if(!(packet[1]&0x40u))return fun_wifi_station_rx_ex(station,packet,bytes,0,now);
    if(!station->security)return FUN_WIFI_STATION_NOT_READY;
    fun_wifi_frame frame;int error=fun_wifi_frame_parse(packet,bytes,&frame);if(error)return error;
    unsigned h=(unsigned)frame.header_bytes;
    if((frame.control&0x300u)!=0x200u||!fun_radio_equal(frame.address2,station->security->ap,6)||frame.body_bytes<16u)
        return FUN_WIFI_CRYPTO_INVALID;
    unsigned key_id=packet[h+3]>>6,group=frame.address1[0]&1u;
    unsigned tid=(frame.control&0x80u)?packet[24]&15u:16u;
    if(group&&!(station->security->gtk_valid&(1u<<key_id)))return FUN_WIFI_CRYPTO_NOT_READY;
    uint64_t *real_pn=group?&station->security->gtk_rx_pn[key_id][tid]:&station->security->rx_pn[tid];
    uint64_t trial_pn=*real_pn;
    int count=fun_wifi_wpa2_open_with_pn(station->security,packet,bytes,scratch,capacity,&trial_pn);
    if(count<0)return count;
    /* Do not consume rx_pn for non-EAPOL frames discarded by rx_secure. */
    fun_wifi_msdu msdu;error=fun_wifi_data_parse(scratch,(unsigned)count,&msdu);
    if(error||msdu.ether_type!=0x888eu)return 0;
    *real_pn=trial_pn;
    return fun_wifi_station_rx_ex(station,scratch,(unsigned)count,1,now);
}
static inline int fun_wifi_station_data_tx(fun_wifi_station *station,const uint8_t destination[6],uint16_t ether_type,
    const uint8_t *payload,size_t bytes,uint8_t *out,size_t capacity)
{
    if(!station||!destination||(!payload&&bytes)||!out)return FUN_RADIO_INVALID;
    if(!fun_wifi_station_ready(station))return FUN_WIFI_STATION_NOT_READY;
    unsigned encrypted=station->config.security==FUN_WIFI_SECURITY_WPA2_PSK;
    if(bytes>1500u||capacity<32u+bytes+16u*encrypted)return FUN_RADIO_CAPACITY;
    int count=fun_wifi_data_build(out,capacity,1,destination,station->config.address,station->bss.bssid,
        station->next_sequence,ether_type,payload,bytes);
    if(count<0)return count;
    station->next_sequence=(uint16_t)((station->next_sequence+1u)&4095u);
    return encrypted?fun_wifi_wpa2_seal(station->security,out,(unsigned)count,out,capacity):count;
}
/* The returned MSDU borrows scratch for WPA2 or packet for open mode. Its
 * lifetime ends when that caller-owned buffer is reused. Decrypted EAPOL is
 * dispatched exactly once to the security state machine and returns UNSUPPORTED
 * to the IP caller. out is zero on every nonzero return; never retry a protected
 * frame through rx_secure after this function has authenticated its CCMP PN. */
static inline int fun_wifi_station_data_rx(fun_wifi_station *station,const uint8_t *packet,size_t bytes,
    uint8_t *scratch,size_t capacity,fun_wifi_msdu *out,uint32_t now)
{
    if(out){fun_wifi_msdu empty={0};*out=empty;}
    if(!station||!out)return FUN_RADIO_INVALID;
    if(!fun_wifi_station_ready(station))return FUN_WIFI_STATION_NOT_READY;
    fun_wifi_frame frame;int error=fun_wifi_frame_parse(packet,bytes,&frame);if(error)return error;
    if((frame.control&0x300u)!=0x200u||!fun_radio_equal(frame.address2,station->bss.bssid,6)||
       (!(frame.address1[0]&1u)&&!fun_radio_equal(frame.address1,station->config.address,6)))return FUN_WIFI_STATION_BAD_FRAME;
    const uint8_t *plain=packet;size_t n=bytes;
    if(station->config.security==FUN_WIFI_SECURITY_WPA2_PSK){
        /* M3 may be retransmitted unprotected after our M4 was queued but
         * lost. Keep it in the MIC/replay-checked EAPOL state machine; never
         * open the controlled port to plaintext IP/ARP. */
        if(!(frame.control&0x4000u)){
            fun_wifi_msdu eapol;error=fun_wifi_data_parse(packet,bytes,&eapol);if(error)return error;
            if(eapol.ether_type!=0x888eu)return FUN_WIFI_STATION_SECURITY;
            error=fun_wifi_station_rx_ex(station,packet,bytes,0,now);
            return error<0?error:FUN_RADIO_UNSUPPORTED;
        }
        int count=fun_wifi_wpa2_open(station->security,packet,bytes,scratch,capacity);if(count<0)return count;
        plain=scratch;n=(unsigned)count;
    }
    fun_wifi_msdu parsed;error=fun_wifi_data_parse(plain,n,&parsed);if(error)return error;
    if(parsed.ether_type==0x888eu){
        error=fun_wifi_station_rx_ex(station,plain,n,station->config.security==FUN_WIFI_SECURITY_WPA2_PSK,now);
        return error<0?error:FUN_RADIO_UNSUPPORTED;
    }
    *out=parsed;station->last_beacon_ms=now;return 0;
}
/* Events are a single bounded latch, not an unbounded queue. Consume after
 * each driver operation. State/error/reason remain available afterward. */
static inline unsigned fun_wifi_station_take_event(fun_wifi_station *station)
{
    if(!station)return FUN_WIFI_STATION_EVENT_NONE;
    unsigned event=station->event;station->event=FUN_WIFI_STATION_EVENT_NONE;return event;
}
#endif

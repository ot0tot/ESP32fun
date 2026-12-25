/* SPDX-License-Identifier: MIT */
/* Caller-owned, source-radio CSI acquisition and native sample contract.
 * No allocator, RTOS, SDK ABI or implicit radio initialization is required.
 * One producer and one consumer; configure/lifecycle calls require quiescence.
 * Hardware capability is distinct from hardware qualification. */
#ifndef FUN_WIFI_CSI_H
#define FUN_WIFI_CSI_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

#define FUN_WIFI_CSI_VERSION 1u
#define FUN_WIFI_CSI_MAX_BYTES 1024u
#define FUN_WIFI_CSI_MAX_PARTS 3u
#define FUN_WIFI_CSI_NORMALIZED_BYTES 128u

enum { FUN_CSI_OK=0, FUN_CSI_EMPTY=1, FUN_CSI_INVALID=-1, FUN_CSI_UNSUPPORTED=-2,
       FUN_CSI_BUSY=-3, FUN_CSI_IO=-4, FUN_CSI_FULL=-5, FUN_CSI_STATE=-6,
       FUN_CSI_FORMAT=-7, FUN_CSI_FILTERED=-8 };
enum { FUN_CSI_ESP32=1,FUN_CSI_S2,FUN_CSI_S3,FUN_CSI_C2,FUN_CSI_C3,FUN_CSI_C5,FUN_CSI_C6 };
enum { FUN_CSI_LLTF=1u, FUN_CSI_HT=2u, FUN_CSI_STBC_HT=4u, FUN_CSI_VHT=8u,
       FUN_CSI_HE_SU=16u,FUN_CSI_HE_MU=32u,FUN_CSI_HE_DCM=64u,FUN_CSI_HE_BF=128u };
enum { FUN_CSI_QI8=1, FUN_CSI_IQ8=2, FUN_CSI_QI12_LE=3, FUN_CSI_IQ12_LE=4,
       FUN_CSI_QI12_WORD_LE=5, FUN_CSI_IQ12_WORD_LE=6 };
enum { FUN_CSI_CLASSIC=1, FUN_CSI_CENTERED=2, FUN_CSI_COMPACT=3, FUN_CSI_UNMAPPED=4,
       FUN_CSI_EVEN_NO_DC=5 };
enum { FUN_CSI_VALID=1u, FUN_CSI_FIRST_WORD_INVALID=2u, FUN_CSI_HARDWARE_ERROR=4u,
       FUN_CSI_RETRY=8u, FUN_CSI_ACK=16u, FUN_CSI_TIMESTAMP_HW=32u,
       FUN_CSI_NOISE_PRESENT=64u, FUN_CSI_GAIN_PRESENT=128u,
       FUN_CSI_CFO_PRESENT=256u, FUN_CSI_SEQUENCE_PRESENT=512u,
       FUN_CSI_SOURCE_PRESENT=1024u, FUN_CSI_DEST_PRESENT=2048u,
       FUN_CSI_SCALED=4096u, FUN_CSI_CLIPPED=8192u, FUN_CSI_ACK_CORRELATED=16384u, FUN_CSI_FIRST_WORD_UNVERIFIED=32768u,
       FUN_CSI_PHY_SIG_PRESENT=65536u, FUN_CSI_ANTENNA_PRESENT=131072u,
       FUN_CSI_CHANNEL_CONFIGURED=262144u, FUN_CSI_SUSPECT_PATTERN=524288u,
       FUN_CSI_ESTIMATE_FLAG_PRESENT=1048576u, FUN_CSI_ESTIMATE_FLAG_VALID=2097152u,
       FUN_CSI_MCS_PRESENT=4194304u };
enum { FUN_CSI_RESOURCE_STATION=1u,FUN_CSI_RESOURCE_CAPTURE=2u,FUN_CSI_RESOURCE_IQ=4u };

typedef struct {
    uint32_t profiles;
    uint16_t max_bytes;
    uint8_t target,bands,bandwidths,precisions,ack_capture;
    uint8_t source_implemented,hardware_validated;
} fun_wifi_csi_caps;

static inline int fun_wifi_csi_target_caps(unsigned target,fun_wifi_csi_caps *out)
{
    if(!out || target<FUN_CSI_ESP32 || target>FUN_CSI_C6)return FUN_CSI_INVALID;
    memset(out,0,sizeof(*out));out->target=(uint8_t)target;
    /* C2 has no SOC_WIFI_CSI_SUPPORT and its native MAC enable returns -1.
     * Common PHY entry points alone are not an exposed capture capability. */
    if(target==FUN_CSI_C2)return FUN_CSI_UNSUPPORTED;
    out->profiles=FUN_CSI_LLTF|FUN_CSI_HT|FUN_CSI_STBC_HT;out->max_bytes=1024;
    out->bands=1;out->bandwidths=3;out->precisions=1;out->ack_capture=1;
    out->source_implemented=1;out->hardware_validated=0;
    if(target==FUN_CSI_C5 || target==FUN_CSI_C6){
        out->profiles=FUN_CSI_LLTF|FUN_CSI_HT|FUN_CSI_HE_SU|FUN_CSI_HE_MU|FUN_CSI_HE_DCM|FUN_CSI_HE_BF;
        if(target==FUN_CSI_C5){out->profiles|=FUN_CSI_VHT;out->bands=3;out->precisions=3;}
    }
    return 0;
}

typedef struct {
    uint32_t profiles;
    uint8_t bandwidth_mhz,sample_bits,lltf_bits,manual_scale,scale;
    uint8_t merge,channel_filter,ack_capture,he_stbc,keep_errors;
    uint8_t source_filter,dest_filter;
    uint8_t source[6],destination[6];
} fun_wifi_csi_config;

/* Native bytes remain unchanged. first_subcarrier applies to COMPACT order;
 * CLASSIC is bin k mod N, CENTERED is k+N/2. EVEN_NO_DC means the 26 even
 * LLTF tones -26..-2,+2..+26. offset is relative to native[]. */
typedef struct {
    uint16_t offset,bytes,tones;
    int16_t first_subcarrier;
    uint8_t profile,stream,format,layout;
} fun_wifi_csi_part;

typedef struct {
    uint32_t sequence,epoch,timestamp_us,flags,profiles;
    int32_t cfo_hz;
    uint32_t phy_sig1;
    uint16_t phy_sig2;
    uint8_t he_stbc_selection;
    uint16_t frequency_mhz,frame_sequence,frame_bytes,native_bytes,trigger_sequence;
    int8_t rssi,noise_floor;
    uint8_t version,target,channel,bandwidth_mhz,phy,rate,mcs,antenna;
    uint8_t gain,scale,rx_state,rxend_state,part_count,frame_control[2],tid,fragment;
    uint8_t source[6],destination[6];
    fun_wifi_csi_part parts[FUN_WIFI_CSI_MAX_PARTS];
} fun_wifi_csi_metadata;

typedef struct {
    fun_wifi_csi_metadata meta;
    uint8_t native[FUN_WIFI_CSI_MAX_BYTES];
} fun_wifi_csi_record;

typedef struct {
    uint32_t input,accepted,hardware_errors,malformed,filtered,duplicates;
    uint32_t queue_drops,export_drops,epoch_drops,callbacks,high_water;
} fun_wifi_csi_stats;

typedef struct {
    /* configure must either restore its writes on failure or retain ownership
     * until disable succeeds. enable(0) must restore all owned register bits. */
    int (*configure)(void *,const fun_wifi_csi_config *);
    int (*enable)(void *,int);
    void *context;
} fun_wifi_csi_ops;
typedef void (*fun_wifi_csi_callback)(void *,const fun_wifi_csi_record *);

/* Lifecycle/resource mutation belongs to the radio's owning task/core.
 * Shared callers supply the same critical section (including SMP locking
 * when needed). No libatomic compare/exchange dependency on RV32IMC targets. */
typedef struct {
    uint32_t owners;
    uintptr_t (*enter)(void *);
    void (*leave)(void *,uintptr_t);
    void *context;
} fun_wifi_csi_resources;
typedef struct { uint8_t source[6],tid,fragment;uint16_t sequence;uint32_t timestamp;uint8_t used; } fun_wifi_csi_identity;
typedef struct {
    fun_wifi_csi_caps caps;
    fun_wifi_csi_config config;
    fun_wifi_csi_ops ops;
    fun_wifi_csi_resources *resources;
    fun_wifi_csi_record *queue;
    uint32_t capacity,head,tail,epoch,next_sequence;
    fun_wifi_csi_stats stats;
    fun_wifi_csi_callback callback;
    void *callback_context;
    fun_wifi_csi_identity recent[16];
    uint8_t recent_next;
    uint32_t ack_started,ack_timeout;
    uint16_t ack_trigger_sequence;
    uint8_t ack_receiver[6],ack_armed;
    uint8_t operating_channel;
    uint8_t configured,running,in_callback,poisoned;
} fun_wifi_csi;

static inline uint32_t fun_wifi_csi_load(const uint32_t *p)
{ return __atomic_load_n(p,__ATOMIC_ACQUIRE); }
static inline void fun_wifi_csi_store(uint32_t *p,uint32_t n)
{ __atomic_store_n(p,n,__ATOMIC_RELEASE); }

static inline int fun_wifi_csi_resource_claim(fun_wifi_csi_resources *r,uint32_t owner)
{
    if(!r || (owner!=FUN_CSI_RESOURCE_STATION && owner!=FUN_CSI_RESOURCE_CAPTURE && owner!=FUN_CSI_RESOURCE_IQ))return FUN_CSI_INVALID;
    if((r->enter==NULL)!=(r->leave==NULL))return FUN_CSI_INVALID;
    uintptr_t saved=r->enter?r->enter(r->context):0;
    uint32_t current=r->owners;
    int result=((current&owner) || ((owner==FUN_CSI_RESOURCE_IQ)?(current!=0):(current&FUN_CSI_RESOURCE_IQ)))?FUN_CSI_BUSY:0;
    if(!result)r->owners=current|owner;
    if(r->leave)r->leave(r->context,saved);
    return result;
}
static inline void fun_wifi_csi_resource_release(fun_wifi_csi_resources *r,uint32_t owner)
{
    if(!r || ((r->enter==NULL)!=(r->leave==NULL)))return;
    uintptr_t saved=r->enter?r->enter(r->context):0;r->owners&=~owner;
    if(r->leave)r->leave(r->context,saved);
}

static inline fun_wifi_csi_config fun_wifi_csi_default_config(void)
{
    fun_wifi_csi_config c;
    memset(&c,0,sizeof(c));c.profiles=FUN_CSI_HT;c.bandwidth_mhz=20;
    c.sample_bits=c.lltf_bits=8;
    return c;
}

static inline int fun_wifi_csi_config_valid(const fun_wifi_csi_caps *caps,const fun_wifi_csi_config *c)
{
    if(!caps || !c || !c->profiles || c->profiles>255u || c->scale>15u || c->he_stbc>2u ||
       c->manual_scale>1 || c->merge>1 || c->channel_filter>1 || c->ack_capture>1 ||
       c->keep_errors>1 || c->source_filter>1 || c->dest_filter>1)return FUN_CSI_INVALID;
    if((c->profiles&~caps->profiles) || !(caps->bandwidths&((c->bandwidth_mhz==20)?1u:(c->bandwidth_mhz==40)?2u:0u)) ||
       (c->sample_bits!=8 && c->sample_bits!=12) || (c->lltf_bits!=8 && c->lltf_bits!=12) ||
       !(caps->precisions&(c->sample_bits==8?1u:2u)) || !(caps->precisions&(c->lltf_bits==8?1u:2u)) ||
       (c->ack_capture && (!caps->ack_capture || !(c->profiles&FUN_CSI_LLTF))))return FUN_CSI_UNSUPPORTED;
    if((caps->target==FUN_CSI_C5 && c->scale>8u) || (caps->target==FUN_CSI_C6 && c->scale>3u))return FUN_CSI_INVALID;
    if(caps->target==FUN_CSI_C5 && c->scale>1u)return FUN_CSI_UNSUPPORTED; /* 0x600a790cu currently encodes only 1 scale bit (bit 3). */
    if(caps->target==FUN_CSI_C6 && c->scale)return FUN_CSI_UNSUPPORTED; /* SDK MAC path does not apply val_scale_cfg; explicit sample conversion remains available. */
    if(caps->target==FUN_CSI_C5 && c->sample_bits!=8)return FUN_CSI_UNSUPPORTED;
    if((caps->target==FUN_CSI_C5 || caps->target==FUN_CSI_C6) && (c->manual_scale || c->merge || c->channel_filter))return FUN_CSI_UNSUPPORTED;
    return 0;
}

static inline int fun_wifi_csi_init(fun_wifi_csi *s,fun_wifi_csi_caps caps,fun_wifi_csi_ops ops,
                                  fun_wifi_csi_resources *resources,fun_wifi_csi_record *queue,unsigned depth)
{
    if(!s || !queue || !resources || !ops.configure || !ops.enable || !depth || depth>32u ||
       (depth&(depth-1u)) || !caps.max_bytes || caps.max_bytes>FUN_WIFI_CSI_MAX_BYTES)return FUN_CSI_INVALID;
    memset(s,0,sizeof(*s));s->caps=caps;s->ops=ops;s->resources=resources;
    s->queue=queue;s->capacity=depth;s->epoch=1;
    return 0;
}

static inline int fun_wifi_csi_set_callback(fun_wifi_csi *s,fun_wifi_csi_callback cb,void *context)
{
    if(!s)return FUN_CSI_INVALID;
    if(s->running || s->in_callback)return FUN_CSI_BUSY;
    s->callback=cb;s->callback_context=context;return 0;
}

static inline int fun_wifi_csi_configure(fun_wifi_csi *s,const fun_wifi_csi_config *c)
{
    if(!s)return FUN_CSI_INVALID;
    if(s->running || s->in_callback || s->poisoned)return FUN_CSI_BUSY;
    int result=fun_wifi_csi_config_valid(&s->caps,c);if(result)return result;
    s->config=*c;s->configured=1;return 0;
}

/* The producer and consumer must be quiescent for an epoch/lifecycle change.
 * Flushed records count as epoch_drops, not unexplained transport loss. */
static inline int fun_wifi_csi_new_epoch(fun_wifi_csi *s)
{
    if(!s || s->in_callback)return FUN_CSI_BUSY;
    uint32_t head=fun_wifi_csi_load(&s->head),tail=fun_wifi_csi_load(&s->tail);
    s->stats.epoch_drops+=head-tail;fun_wifi_csi_store(&s->tail,head);
    memset(s->recent,0,sizeof(s->recent));s->recent_next=0;
    s->ack_armed=0;
    if(++s->epoch==0)s->epoch=1;
    return 0;
}

static inline int fun_wifi_csi_start(fun_wifi_csi *s)
{
    if(!s || !s->configured)return FUN_CSI_STATE;
    if(s->running || s->in_callback || s->poisoned)return FUN_CSI_BUSY;
    int result=fun_wifi_csi_resource_claim(s->resources,FUN_CSI_RESOURCE_CAPTURE);if(result)return result;
    result=s->ops.configure(s->ops.context,&s->config);
    if(!result)result=s->ops.enable(s->ops.context,1);
    if(result){
        if(s->ops.enable(s->ops.context,0)){s->poisoned=1;return FUN_CSI_IO;}
        fun_wifi_csi_resource_release(s->resources,FUN_CSI_RESOURCE_CAPTURE);return result;
    }
    (void)fun_wifi_csi_new_epoch(s);s->running=1;return 0;
}

static inline int fun_wifi_csi_stop(fun_wifi_csi *s)
{
    if(!s)return FUN_CSI_INVALID;
    if(s->in_callback)return FUN_CSI_BUSY;
    if(!s->running && !s->poisoned)return 0;
    if(s->ops.enable(s->ops.context,0)){s->poisoned=1;return FUN_CSI_IO;}
    s->running=s->poisoned=0;(void)fun_wifi_csi_new_epoch(s);
    fun_wifi_csi_resource_release(s->resources,FUN_CSI_RESOURCE_CAPTURE);return 0;
}

static inline unsigned fun_wifi_csi_stride(unsigned format)
{ return format<=FUN_CSI_IQ8?2u:format<=FUN_CSI_IQ12_LE?3u:4u; }

static inline int fun_wifi_csi_part_valid(const fun_wifi_csi_part *p,unsigned bytes)
{
    if(!p || !p->tones || p->tones>512 || !p->profile || (p->profile&(p->profile-1u)) ||
       p->offset>bytes || p->bytes>bytes-p->offset || p->layout<FUN_CSI_CLASSIC || p->layout>FUN_CSI_EVEN_NO_DC ||
       p->format<FUN_CSI_QI8 || p->format>FUN_CSI_IQ12_WORD_LE ||
       (p->layout==FUN_CSI_EVEN_NO_DC && (p->tones!=26 || p->first_subcarrier!=-26 || p->profile!=FUN_CSI_LLTF)))return 0;
    unsigned need=p->tones*fun_wifi_csi_stride(p->format);
    return p->bytes==need;
}
static inline int fun_wifi_csi_metadata_valid(const fun_wifi_csi_metadata *m)
{
    if(!m || m->version!=1 || m->target<FUN_CSI_ESP32 || m->target>FUN_CSI_C6 || m->target==FUN_CSI_C2 ||
       (m->flags&~0x7fffffu) || !m->native_bytes || m->native_bytes>FUN_WIFI_CSI_MAX_BYTES ||
       !m->part_count || m->part_count>3 || (m->bandwidth_mhz!=20 && m->bandwidth_mhz!=40) ||
       m->tid>15 || m->fragment>15 || m->frame_sequence>4095 || m->trigger_sequence>4095 || m->he_stbc_selection>2 ||
       ((m->flags&(FUN_CSI_FIRST_WORD_INVALID|FUN_CSI_FIRST_WORD_UNVERIFIED))==(FUN_CSI_FIRST_WORD_INVALID|FUN_CSI_FIRST_WORD_UNVERIFIED)) ||
       ((m->flags&FUN_CSI_SUSPECT_PATTERN) && (!(m->flags&FUN_CSI_HARDWARE_ERROR) || (m->flags&FUN_CSI_VALID))) ||
       ((m->flags&FUN_CSI_ESTIMATE_FLAG_VALID) && !(m->flags&FUN_CSI_ESTIMATE_FLAG_PRESENT)) ||
       ((m->flags&FUN_CSI_ACK_CORRELATED) && (!(m->flags&FUN_CSI_ACK) || !(m->flags&FUN_CSI_VALID) || !(m->flags&FUN_CSI_DEST_PRESENT))))return 0;
    uint32_t profiles=0;
    for(unsigned n=0;n<m->part_count;++n){
        const fun_wifi_csi_part *p=m->parts+n;
        if(!fun_wifi_csi_part_valid(p,m->native_bytes))return 0;
        profiles|=p->profile;
        for(unsigned j=0;j<n;++j)if(p->offset<m->parts[j].offset+m->parts[j].bytes && m->parts[j].offset<p->offset+p->bytes)return 0;
    }
    return profiles==m->profiles;
}

/* Called immediately before a sensing Null Data transmission. Ordinary TX
 * calls cancel the previous window. ACKs contain no sequence/source address;
 * trigger_sequence is explicitly the initiating TX sequence, not an invented
 * on-air ACK field. Arrival clock must use the same monotonic us domain. */
static inline int fun_wifi_csi_note_tx(fun_wifi_csi *s,const uint8_t *frame,unsigned bytes,uint32_t now_us,unsigned timeout_us)
{
    if(!s)return FUN_CSI_INVALID;
    s->ack_armed=0;
    if(!s->running || !s->config.ack_capture)return FUN_CSI_STATE;
    if(!frame || bytes<24 || (frame[4]&1u) || (frame[0]&0xfcu)!=0x48u || !timeout_us || timeout_us>5000u)return FUN_CSI_FILTERED;
    memcpy(s->ack_receiver,frame+10,6);s->ack_started=now_us;s->ack_timeout=timeout_us;
    s->ack_trigger_sequence=(uint16_t)(((unsigned)frame[22]|((unsigned)frame[23]<<8))>>4);s->ack_armed=1;
    return 0;
}
static inline int fun_wifi_csi_correlate_ack(fun_wifi_csi *s,fun_wifi_csi_metadata *m,uint32_t arrival_us)
{
    if(!s || !m)return FUN_CSI_INVALID;
    if(s->ack_armed && (uint32_t)(arrival_us-s->ack_started)>s->ack_timeout)s->ack_armed=0;
    if(!(m->flags&FUN_CSI_ACK))return 0;
    if(!s->config.ack_capture || !s->ack_armed || !(m->flags&FUN_CSI_VALID) ||
       (m->flags&FUN_CSI_HARDWARE_ERROR) || !(m->flags&FUN_CSI_DEST_PRESENT) ||
       memcmp(m->destination,s->ack_receiver,6) ||
       (uint32_t)(arrival_us-s->ack_started)>s->ack_timeout)return FUN_CSI_FILTERED;
    s->ack_armed=0;m->flags|=FUN_CSI_ACK_CORRELATED;m->trigger_sequence=s->ack_trigger_sequence;return 0;
}

/* Called once per completed native RX before descriptor release. Callback
 * sees a queue-owned copy before publication and may not reenter this object.
 * Consumers never borrow DMA storage. An overflow consumes a sequence number. */
static inline int fun_wifi_csi_submit(fun_wifi_csi *s,const fun_wifi_csi_metadata *meta,const uint8_t *native)
{
    if(!s || !s->running || !meta || !native)return FUN_CSI_STATE;
    if(s->in_callback)return FUN_CSI_BUSY;
    ++s->stats.input;
    if(!fun_wifi_csi_metadata_valid(meta) || meta->target!=s->caps.target || !meta->native_bytes ||
       meta->native_bytes>s->caps.max_bytes || !meta->part_count || meta->part_count>FUN_WIFI_CSI_MAX_PARTS ||
       meta->epoch!=s->epoch){++s->stats.malformed;return FUN_CSI_FORMAT;}
    uint32_t profiles=0;
    for(unsigned i=0;i<meta->part_count;++i){
        if(!fun_wifi_csi_part_valid(meta->parts+i,meta->native_bytes)){++s->stats.malformed;return FUN_CSI_FORMAT;}
        profiles|=meta->parts[i].profile;
        for(unsigned j=0;j<i;++j)if(meta->parts[i].offset<meta->parts[j].offset+meta->parts[j].bytes &&
           meta->parts[j].offset<meta->parts[i].offset+meta->parts[i].bytes){++s->stats.malformed;return FUN_CSI_FORMAT;}
    }
    if(profiles!=meta->profiles){++s->stats.malformed;return FUN_CSI_FORMAT;}
    unsigned invalid_estimate=(meta->flags&FUN_CSI_ESTIMATE_FLAG_PRESENT) && !(meta->flags&FUN_CSI_ESTIMATE_FLAG_VALID);
    unsigned invalid=!(meta->flags&FUN_CSI_VALID) || (meta->flags&FUN_CSI_HARDWARE_ERROR) || invalid_estimate;
    if(invalid){
        ++s->stats.hardware_errors;if(!s->config.keep_errors)return FUN_CSI_FILTERED;
    }
    if(meta->bandwidth_mhz>s->config.bandwidth_mhz || !(meta->profiles&s->config.profiles) ||
       (s->config.source_filter && (!(meta->flags&FUN_CSI_SOURCE_PRESENT) || memcmp(meta->source,s->config.source,6))) ||
       (s->config.dest_filter && (!(meta->flags&FUN_CSI_DEST_PRESENT) || memcmp(meta->destination,s->config.destination,6)))){
        ++s->stats.filtered;return FUN_CSI_FILTERED;
    }
    unsigned identity=FUN_CSI_SEQUENCE_PRESENT|FUN_CSI_SOURCE_PRESENT;
    if((meta->flags&identity)==identity){
        for(unsigned j=0;j<16;++j){const fun_wifi_csi_identity *v=s->recent+j;
            if((meta->flags&FUN_CSI_RETRY) && v->used && v->sequence==meta->frame_sequence &&
               v->tid==meta->tid && v->fragment==meta->fragment && !memcmp(v->source,meta->source,6) &&
               (uint32_t)(meta->timestamp_us-v->timestamp)<=1000000u){++s->stats.duplicates;return FUN_CSI_FILTERED;}
        }
        fun_wifi_csi_identity *v=s->recent+(s->recent_next++&15u);
        memcpy(v->source,meta->source,6);v->tid=meta->tid;v->fragment=meta->fragment;
        v->sequence=meta->frame_sequence;v->timestamp=meta->timestamp_us;v->used=1;
    }
    uint32_t sequence=s->next_sequence++;
    uint32_t head=fun_wifi_csi_load(&s->head),tail=fun_wifi_csi_load(&s->tail);
    if(head-tail>=s->capacity){++s->stats.queue_drops;return FUN_CSI_FULL;}
    fun_wifi_csi_record *r=s->queue+(head&(s->capacity-1u));r->meta=*meta;r->meta.sequence=sequence;
    if(invalid)r->meta.flags=(r->meta.flags&~FUN_CSI_VALID)|FUN_CSI_HARDWARE_ERROR;
    memcpy(r->native,native,meta->native_bytes);
    if(s->callback){s->in_callback=1;s->callback(s->callback_context,r);s->in_callback=0;++s->stats.callbacks;}
    fun_wifi_csi_store(&s->head,head+1u);++s->stats.accepted;
    if(head-tail+1u>s->stats.high_water)s->stats.high_water=head-tail+1u;
    return 0;
}

static inline int fun_wifi_csi_pop(fun_wifi_csi *s,fun_wifi_csi_record *out)
{
    if(!s || !out)return FUN_CSI_INVALID;
    uint32_t tail=fun_wifi_csi_load(&s->tail),head=fun_wifi_csi_load(&s->head);
    if(tail==head)return FUN_CSI_EMPTY;
    const fun_wifi_csi_record *r=s->queue+(tail&(s->capacity-1u));
    out->meta=r->meta;memcpy(out->native,r->native,r->meta.native_bytes);
    fun_wifi_csi_store(&s->tail,tail+1u);return 0;
}

static inline int16_t fun_wifi_csi_signed12(unsigned n)
{ return (int16_t)((n&2048u)?(int)n-4096:(int)n); }

/* Native sample value, with no scaling or interpolation. The public accessor
 * always returns real I and imaginary Q independently of stored byte order. */
static inline int fun_wifi_csi_sample(const fun_wifi_csi_record *r,unsigned part,unsigned tone,int16_t *i,int16_t *q)
{
    if(!r || !i || !q || part>=r->meta.part_count || r->meta.part_count>FUN_WIFI_CSI_MAX_PARTS ||
       r->meta.native_bytes>FUN_WIFI_CSI_MAX_BYTES)return FUN_CSI_INVALID;
    const fun_wifi_csi_part *p=r->meta.parts+part;
    if(!fun_wifi_csi_part_valid(p,r->meta.native_bytes) || tone>=p->tones)return FUN_CSI_FORMAT;
    const uint8_t *v=r->native+p->offset;int16_t a,b;
    if(p->format<=FUN_CSI_IQ8){v+=2u*tone;a=(int8_t)v[0];b=(int8_t)v[1];}
    else if(p->format<=FUN_CSI_IQ12_LE){v+=3u*tone;a=fun_wifi_csi_signed12((unsigned)v[0]|((unsigned)(v[1]&15u)<<8));
          b=fun_wifi_csi_signed12(((unsigned)v[1]>>4)|((unsigned)v[2]<<4));}
    else {v+=4u*tone;a=fun_wifi_csi_signed12((unsigned)v[0]|((unsigned)(v[1]&15u)<<8));
          b=fun_wifi_csi_signed12((unsigned)v[2]|((unsigned)(v[3]&15u)<<8));}
    if(p->format==FUN_CSI_QI8 || p->format==FUN_CSI_QI12_LE || p->format==FUN_CSI_QI12_WORD_LE){*q=a;*i=b;}else{*i=a;*q=b;}
    return 0;
}

typedef struct { uint64_t valid_bins;uint16_t clipped,missing;uint8_t right_shift; } fun_wifi_csi_normalization;
static inline int8_t fun_wifi_csi_quantize(int16_t n,unsigned shift,uint16_t *clipped)
{
    int value=n;
    if(shift){int rounding=1<<(shift-1u);value=value<0?-((-value+rounding)>>shift):(value+rounding)>>shift;}
    if(value>127){value=127;++*clipped;}else if(value<-128){value=-128;++*clipped;}
    return (int8_t)value;
}

/* Centered HT20 Q,I pairs, compatible with ESPectre. Explicit conversion only:
 * caller chooses 0..4 right shift for native12; native8 requires zero shift.
 * valid_bins distinguishes measured zero from absent/invalid data. No filling. */
static inline int fun_wifi_csi_normalize(const fun_wifi_csi_record *r,unsigned part,unsigned right_shift,
                                       int8_t out[128],fun_wifi_csi_normalization *info)
{
    if(!r || !out || !info || part>=r->meta.part_count || part>=FUN_WIFI_CSI_MAX_PARTS || right_shift>4)return FUN_CSI_INVALID;
    const fun_wifi_csi_part *p=r->meta.parts+part;
    if(!(r->meta.flags&FUN_CSI_VALID) || (r->meta.flags&FUN_CSI_HARDWARE_ERROR) ||
       ((r->meta.flags&FUN_CSI_ESTIMATE_FLAG_PRESENT) && !(r->meta.flags&FUN_CSI_ESTIMATE_FLAG_VALID)) || r->meta.bandwidth_mhz!=20 ||
       (p->profile!=FUN_CSI_LLTF && p->profile!=FUN_CSI_HT && p->profile!=FUN_CSI_VHT && p->profile!=FUN_CSI_STBC_HT) ||
       !fun_wifi_csi_part_valid(p,r->meta.native_bytes) || p->tones>64 || p->layout==FUN_CSI_UNMAPPED ||
       (p->format<=FUN_CSI_IQ8 && right_shift))return FUN_CSI_UNSUPPORTED;
    memset(out,0,128);memset(info,0,sizeof(*info));info->right_shift=(uint8_t)right_shift;
    for(unsigned n=0;n<p->tones;++n){
        int sc=(p->layout==FUN_CSI_EVEN_NO_DC)?-26+2*(int)n+(n>=13u?2:0):
            (p->layout==FUN_CSI_COMPACT)?p->first_subcarrier+(int)n:
            (p->layout==FUN_CSI_CENTERED)?(int)n-(int)p->tones/2:
            (n<((p->tones+1u)/2u))?(int)n:(int)n-(int)p->tones;
        if(sc<-32 || sc>31)continue;
        if(sc==0 || sc<-(p->profile==FUN_CSI_LLTF?26:28) || sc>(p->profile==FUN_CSI_LLTF?26:28))continue;
        unsigned bin=(unsigned)(sc+32);
        unsigned absolute=p->offset+n*fun_wifi_csi_stride(p->format);
        if((r->meta.flags&(FUN_CSI_FIRST_WORD_INVALID|FUN_CSI_FIRST_WORD_UNVERIFIED)) && absolute<4u)continue;
        int16_t i,q;int result=fun_wifi_csi_sample(r,part,n,&i,&q);if(result)return result;
        out[bin*2u]=fun_wifi_csi_quantize(q,right_shift,&info->clipped);
        out[bin*2u+1u]=fun_wifi_csi_quantize(i,right_shift,&info->clipped);
        info->valid_bins|=(uint64_t)1u<<bin;
    }
    for(unsigned b=0;b<64;++b)if(!(info->valid_bins&((uint64_t)1u<<b)))++info->missing;
    return 0;
}

#ifdef __cplusplus
}
#endif
#endif

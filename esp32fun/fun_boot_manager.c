/* SPDX-License-Identifier: MIT */
#include "fun_boot_manager.h"
#define CONFIGURED UINT32_C(0x424d4731)
static int separate(const void *p,size_t n,const void *q,size_t k)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return p && q && n<=UINTPTR_MAX-a && k<=UINTPTR_MAX-b && (a+n<=b || b+k<=a);
}
static int equal(const uint8_t *a,const uint8_t *b,unsigned n)
{unsigned difference=0;for(unsigned i=0;i<n;++i)difference|=a[i]^b[i];return !difference;}
static int enter(fun_boot_manager *m,uint32_t *budget)
{
    if(!m || m->configured!=CONFIGURED || !budget || !separate(m,sizeof(*m),budget,sizeof(*budget)))return FUN_RUNTIME_INVALID;
    if(m->busy)return FUN_RUNTIME_BUSY;
    if(m->slots.in_isr(m->slots.context))return FUN_RUNTIME_STATE;
    m->busy=1;return 0;
}
static int leave(fun_boot_manager *m,int result){m->busy=0;return result;}
static int read_image(void *p,uint32_t offset,void *out,uint32_t bytes,uint32_t *budget)
{
    fun_boot_manager *m=p;
    return m->slots.read(m->slots.context,m->reading_slot,offset,out,bytes,budget);
}
static int in_isr(void *p)
{fun_boot_manager *m=p;return m->slots.in_isr(m->slots.context);}
static fun_boot_reader reader(fun_boot_manager *m)
{return (fun_boot_reader){read_image,in_isr,m};}
static int identify(fun_boot_manager *m,unsigned slot,uint32_t bytes,fun_boot_slot *identity,uint32_t *budget)
{
    m->reading_slot=slot;fun_boot_reader r=reader(m);
    int result=fun_boot_image_verify(&m->image,&r,bytes,&m->policy,budget);
    if(result)return result;
    const fun_boot_image_info *info=fun_boot_image_get_info(&m->image);
    if(!info)return FUN_RUNTIME_STATE;
    *identity=(fun_boot_slot){.bytes=bytes,.version=info->version};
    crypto_sha512(identity->header_id,m->image.header,FUN_BOOT_HEADER_BYTES);
    return 0;
}
static int identity_equal(const fun_boot_slot *a,const fun_boot_slot *b)
{return a->bytes==b->bytes && a->version==b->version && equal(a->header_id,b->header_id,64);}
static int verify_slot(fun_boot_manager *m,const fun_boot_state *s,unsigned slot,uint32_t *budget)
{
    if(slot>1 || !s->slots[slot].bytes)return FUN_BOOT_RECOVERY;
    fun_boot_slot observed;int result=identify(m,slot,s->slots[slot].bytes,&observed,budget);
    if(result)return result;
    return identity_equal(s->slots+slot,&observed) ? 0:FUN_BOOT_IDENTITY;
}
static int permanent(int result)
{
    return result==FUN_BOOT_FORMAT || result==FUN_BOOT_AUTH || result==FUN_BOOT_RANGE ||
           result==FUN_BOOT_VERSION || result==FUN_BOOT_DIGEST || result==FUN_BOOT_IDENTITY;
}
static fun_boot_choice choice(fun_boot_manager *m,const fun_boot_state *s,unsigned slot,unsigned trial)
{
    fun_boot_choice out={.slot=slot,.trial=trial,.bytes=s->slots[slot].bytes,
        .entry=m->image.info.entry,.sequence=m->metadata.sequence,.version=s->slots[slot].version};
    for(unsigned i=0;i<64;++i)out.header_id[i]=s->slots[slot].header_id[i];
    return out;
}
static int choice_equal(const fun_boot_choice *a,const fun_boot_choice *b)
{
    return a->slot==b->slot && a->trial==b->trial && a->bytes==b->bytes && a->entry==b->entry &&
           a->sequence==b->sequence && a->version==b->version && equal(a->header_id,b->header_id,64);
}
static int commit(fun_boot_manager *m,const fun_boot_state *s,uint32_t *budget)
{
    m->selected_valid=0;
    int result=fun_boot_metadata_commit(&m->metadata,s,m->metadata.sequence,budget);
    if(!m->metadata.ready)m->mounted=0;
    return result;
}
int fun_boot_manager_init(fun_boot_manager *m,const fun_boot_metadata_io *io,const fun_boot_slots *slots,
                         const fun_boot_image_policy *policy,uint32_t limit,uint32_t erase_limit)
{
    if(!m || !io || !slots || !policy || !slots->read || !slots->in_isr || !limit || limit>8 ||
       !separate(m,sizeof(*m),io,sizeof(*io)) || !separate(m,sizeof(*m),slots,sizeof(*slots)) ||
       !separate(m,sizeof(*m),policy,sizeof(*policy)))return FUN_RUNTIME_INVALID;
    if(m->configured || m->busy)return FUN_RUNTIME_BUSY;
    int result=fun_boot_metadata_init(&m->metadata,io,policy->chip_id,policy->memory_id,policy->max_image_bytes,erase_limit);
    if(result)return result;
    result=fun_boot_image_init(&m->image);if(result)return result;
    m->slots=*slots;m->policy=*policy;m->trial_limit=limit;m->configured=CONFIGURED;
    return 0;
}
int fun_boot_manager_mount(fun_boot_manager *m,uint32_t *budget)
{
    int result=enter(m,budget);if(result)return result;
    m->mounted=m->selected_valid=0;
    result=fun_boot_metadata_mount(&m->metadata,budget);
    if(!result || result==FUN_BOOT_META_EMPTY)m->mounted=1;
    return leave(m,result);
}
int fun_boot_manager_stage(fun_boot_manager *m,unsigned slot,uint32_t bytes,uint32_t *budget)
{
    int result=enter(m,budget);if(result)return result;
    if(!m->mounted || !m->metadata.ready)return leave(m,FUN_RUNTIME_STATE);
    const fun_boot_state *old=fun_boot_metadata_get_state(&m->metadata);
    if(slot>1 || (old && old->confirmed==slot))return leave(m,FUN_RUNTIME_INVALID);
    if(old && (old->phase==FUN_BOOT_PENDING || old->phase==FUN_BOOT_TRIAL))return leave(m,FUN_RUNTIME_BUSY);
    fun_boot_slot identity;result=identify(m,slot,bytes,&identity,budget);if(result)return leave(m,result);
    if(old && old->confirmed!=FUN_BOOT_SLOT_NONE && identity.version<=old->slots[old->confirmed].version)
        return leave(m,FUN_BOOT_VERSION);
    fun_boot_state next=old ? *old:(fun_boot_state){.confirmed=FUN_BOOT_SLOT_NONE};
    next.phase=FUN_BOOT_PENDING;next.candidate=slot;next.attempts=0;next.limit=m->trial_limit;next.last_error=0;
    next.slots[slot]=identity;
    return leave(m,commit(m,&next,budget));
}
int fun_boot_manager_select(fun_boot_manager *m,fun_boot_choice *out,uint32_t *budget)
{
    if(!out || (m && !separate(m,sizeof(*m),out,sizeof(*out))) ||
       (budget && !separate(out,sizeof(*out),budget,sizeof(*budget))))return FUN_RUNTIME_INVALID;
    int result=enter(m,budget);if(result)return result;
    m->selected_valid=0;*out=(fun_boot_choice){0};
    const fun_boot_state *current=fun_boot_metadata_get_state(&m->metadata);
    if(!m->mounted || !m->metadata.ready)return leave(m,FUN_RUNTIME_STATE);
    if(!current)return leave(m,FUN_BOOT_RECOVERY);
    fun_boot_state next=*current;
    if(next.phase==FUN_BOOT_PENDING || next.phase==FUN_BOOT_TRIAL){
        uint32_t limit=next.limit<m->trial_limit ? next.limit:m->trial_limit;
        if(next.attempts>=limit)result=FUN_BOOT_ATTEMPTS;
        else result=verify_slot(m,&next,next.candidate,budget);
        if(result && result!=FUN_BOOT_ATTEMPTS && !permanent(result))return leave(m,result);
        if(result){
            next.phase=FUN_BOOT_INVALID;next.last_error=result;
            result=commit(m,&next,budget);if(result)return leave(m,result);
        }else{
            next.phase=FUN_BOOT_TRIAL;++next.attempts;
            result=commit(m,&next,budget);if(result)return leave(m,result);
            m->selected=choice(m,&next,next.candidate,1);m->selected_valid=1;*out=m->selected;
            return leave(m,0);
        }
    }
    result=verify_slot(m,&next,next.confirmed,budget);if(result)return leave(m,result);
    m->selected=choice(m,&next,next.confirmed,0);m->selected_valid=1;*out=m->selected;
    return leave(m,0);
}
int fun_boot_manager_load(fun_boot_manager *m,const fun_boot_choice *ticket,const fun_boot_writer *writer,uint32_t *budget)
{
    if(!ticket || !writer || (m && (!separate(m,sizeof(*m),ticket,sizeof(*ticket)) ||
       !separate(m,sizeof(*m),writer,sizeof(*writer)))) ||
       (budget && (!separate(ticket,sizeof(*ticket),budget,sizeof(*budget)) ||
       !separate(writer,sizeof(*writer),budget,sizeof(*budget)))))return FUN_RUNTIME_INVALID;
    int result=enter(m,budget);if(result)return result;
    if(!m->mounted || !m->selected_valid || !choice_equal(ticket,&m->selected) || ticket->sequence!=m->metadata.sequence)
        return leave(m,FUN_BOOT_META_STALE);
    m->reading_slot=ticket->slot;fun_boot_reader r=reader(m);
    result=fun_boot_image_load(&m->image,&r,ticket->bytes,&m->policy,writer,budget);
    if(!result){
        uint8_t header_id[64];crypto_sha512(header_id,m->image.header,FUN_BOOT_HEADER_BYTES);
        if(!equal(header_id,ticket->header_id,64))result=FUN_BOOT_IDENTITY;
    }
    if(result){m->selected_valid=0;m->image.valid=0;m->image.info.loaded=0;}
    return leave(m,result);
}
int fun_boot_manager_confirm(fun_boot_manager *m,const fun_boot_choice *ticket,uint32_t *budget)
{
    if(!ticket || (m && !separate(m,sizeof(*m),ticket,sizeof(*ticket))) ||
       (budget && !separate(ticket,sizeof(*ticket),budget,sizeof(*budget))))return FUN_RUNTIME_INVALID;
    int result=enter(m,budget);if(result)return result;
    const fun_boot_state *current=fun_boot_metadata_get_state(&m->metadata);
    if(!m->mounted || !current)return leave(m,FUN_RUNTIME_STATE);
    if(ticket->slot>1 || ticket->trial>1)return leave(m,FUN_RUNTIME_INVALID);
    int stable=!ticket->trial && (current->phase==FUN_BOOT_CONFIRMED || current->phase==FUN_BOOT_INVALID) &&
               current->confirmed==ticket->slot && m->metadata.sequence==ticket->sequence;
    int retry=current->phase==FUN_BOOT_CONFIRMED && current->confirmed==ticket->slot &&
              ticket->sequence!=UINT64_MAX && m->metadata.sequence==ticket->sequence+1;
    if(!stable && (!ticket->trial || (!retry && (current->phase!=FUN_BOOT_TRIAL ||
       current->candidate!=ticket->slot || ticket->sequence!=m->metadata.sequence))))
        return leave(m,FUN_BOOT_META_STALE);
    fun_boot_slot expected={.bytes=ticket->bytes,.version=ticket->version};
    for(unsigned i=0;i<64;++i)expected.header_id[i]=ticket->header_id[i];
    if(!identity_equal(&expected,current->slots+ticket->slot))return leave(m,FUN_BOOT_IDENTITY);
    result=verify_slot(m,current,ticket->slot,budget);if(result)return leave(m,result);
    if(ticket->entry!=m->image.info.entry)return leave(m,FUN_BOOT_IDENTITY);
    if(retry || stable)return leave(m,0);
    fun_boot_state next=*current;next.phase=FUN_BOOT_CONFIRMED;next.confirmed=ticket->slot;
    next.candidate=FUN_BOOT_SLOT_NONE;next.attempts=0;next.last_error=0;
    return leave(m,commit(m,&next,budget));
}

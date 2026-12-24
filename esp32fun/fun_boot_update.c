/* SPDX-License-Identifier: MIT */
#include "fun_boot_update.h"
#define CONFIGURED UINT32_C(0x42555031)
#define CHUNK(f) ((uint8_t *)(f)->chunk_words)
#define WORK(f) ((uint8_t *)(f)->work_words)
static int separate(const void *p,size_t n,const void *q,size_t k)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return p && q && n<=UINTPTR_MAX-a && k<=UINTPTR_MAX-b && (a+n<=b || b+k<=a);
}
static int normalize(int result){return result>0 ? FUN_BOOT_IO:result;}
static void count(uint64_t *value){if(*value!=UINT64_MAX)++*value;}
static int enter(fun_boot_update *f,uint32_t *budget)
{
    if(!f || f->configured!=CONFIGURED || !budget || !separate(f,sizeof(*f),budget,sizeof(*budget)))return FUN_RUNTIME_INVALID;
    if(f->busy)return FUN_RUNTIME_BUSY;
    if(f->backend.in_isr(f->backend.context))return FUN_RUNTIME_STATE;
    f->busy=1;return 0;
}
static int leave(fun_boot_update *f,int result)
{f->last_result=normalize(result);f->busy=0;return f->last_result;}
static int before(fun_boot_update *f,uint32_t *budget,uint32_t *saved)
{if(!*budget){f->ready=0;return FUN_RUNTIME_TIMEOUT;}*saved=--*budget;return 0;}
static int after(fun_boot_update *f,int result,uint32_t saved,uint32_t *budget)
{
    if(*budget>saved){*budget=0;result=FUN_RUNTIME_STATE;}
    if(result)f->ready=0;
    return normalize(result);
}
static int sync_device(fun_boot_update *f,uint32_t *budget)
{
    uint32_t saved;int result=before(f,budget,&saved);if(result)return result;
    result=f->backend.sync(f->backend.context,budget);return after(f,result,saved,budget);
}
static int read_device(fun_boot_update *f,uint32_t at,void *out,uint32_t bytes,uint32_t *budget)
{
    uint32_t saved;int result=before(f,budget,&saved);if(result)return result;
    count(&f->read_calls);result=f->backend.read(f->backend.context,at,out,bytes,budget);
    return after(f,result,saved,budget);
}
static int program_device(fun_boot_update *f,uint32_t at,const void *data,uint32_t bytes,uint32_t *budget)
{
    uint32_t saved;int result=before(f,budget,&saved);if(result)return result;
    count(&f->program_calls);result=f->backend.program(f->backend.context,at,data,bytes,budget);
    return after(f,result,saved,budget);
}
static int erase_device(fun_boot_update *f,uint32_t at,uint32_t *budget)
{
    uint32_t saved;int result=before(f,budget,&saved);if(result)return result;
    count(&f->erase_calls);result=f->backend.erase(f->backend.context,at,4096,budget);
    return after(f,result,saved,budget);
}
static int protect_slots(fun_boot_update *f,unsigned mask)
{
    fun_flash_exclusion exclusions[2];unsigned n=0;
    for(unsigned slot=0;slot<2;++slot)if(mask&(1u<<slot)){
        const fun_flash_partition *p=f->layout->partitions+1+slot;
        exclusions[n++]=(fun_flash_exclusion){p->offset,p->size};
    }
    int result=normalize(f->protect(f->backend.context,exclusions,n));
    if(result)f->ready=0;
    return result;
}
static int protect_state(fun_boot_update *f)
{
    unsigned mask=0;const fun_boot_state *s=fun_boot_metadata_get_state(&f->manager.metadata);
    if(s){
        if(s->confirmed<2)mask|=1u<<s->confirmed;
        if((s->phase==FUN_BOOT_PENDING || s->phase==FUN_BOOT_TRIAL) && s->candidate<2)mask|=1u<<s->candidate;
    }
    return protect_slots(f,mask);
}
static int quarantine(fun_boot_update *f,int result)
{
    f->active=0;f->ready=0;f->manager.selected_valid=0;
    (void)protect_slots(f,3); /* Original error wins; no further writes allowed. */
    return normalize(result);
}
static int meta_read(void *p,uint32_t at,void *out,uint32_t n,uint32_t *budget)
{
    fun_boot_update *f=p;
    if(!f->busy || !n || n>64 || at>8192-n)return FUN_RUNTIME_INVALID;
    return read_device(f,f->layout->partitions[3].offset+at,out,n,budget);
}
static int meta_program(void *p,uint32_t at,const void *src,uint32_t n,uint32_t *budget)
{
    fun_boot_update *f=p;
    if(!f->busy || !n || n>64 || ((at|n)&3u) || at>8192-n)return FUN_RUNTIME_INVALID;
    /* The metadata core programs aligned chunks, but a legal NOR can have
     * pages smaller than 64 bytes. Split each complete hook accordingly. */
    for(uint32_t i=0;i<n;){
        uint32_t address=f->layout->partitions[3].offset+at+i;
        uint32_t bytes=f->geometry.page_size-address%f->geometry.page_size;if(bytes>n-i)bytes=n-i;
        int result=program_device(f,address,(const uint8_t *)src+i,bytes,budget);if(result)return result;i+=bytes;
    }
    return 0;
}
static int meta_erase(void *p,uint32_t at,uint32_t n,uint32_t *budget)
{
    fun_boot_update *f=p;
    if(!f->busy || n!=4096 || (at!=0 && at!=4096))return FUN_RUNTIME_INVALID;
    return erase_device(f,f->layout->partitions[3].offset+at,budget);
}
static int meta_sync(void *p,uint32_t *budget)
{fun_boot_update *f=p;return f->busy ? sync_device(f,budget):FUN_RUNTIME_STATE;}
static int in_isr(void *p)
{fun_boot_update *f=p;return f->backend.in_isr(f->backend.context);}
static int slot_read(void *p,unsigned slot,uint32_t at,void *out,uint32_t n,uint32_t *budget)
{
    fun_boot_update *f=p;
    if(!f->busy || slot>1 || !n || n>256)return FUN_RUNTIME_INVALID;
    const fun_flash_partition *partition=f->layout->partitions+1+slot;
    if(at>partition->size || n>partition->size-at)return FUN_RUNTIME_INVALID;
    for(uint32_t i=0;i<n;i+=64){
        uint32_t bytes=n-i;if(bytes>64)bytes=64;
        int result=read_device(f,partition->offset+at+i,(uint8_t *)out+i,bytes,budget);if(result)return result;
    }
    return 0;
}
static int rescan(fun_boot_update *f,uint32_t *budget)
{
    f->ready=0;
    int result=sync_device(f,budget);if(result)return result;
    if(!f->identified){
        uint32_t saved;result=before(f,budget,&saved);if(result)return result;
        result=f->backend.identify(f->backend.context,&f->geometry,budget);result=after(f,result,saved,budget);if(result)return result;
        const fun_flash_geometry *g=&f->geometry;
        if(g->capacity<f->layout->capacity || g->capacity>0x1000000u || g->erase_size!=4096 ||
           g->read_alignment!=1 || g->program_alignment!=1 || g->page_size<4 || g->page_size>4096 ||
           (g->page_size&(g->page_size-1)) || g->protected_offset || g->protected_size!=65536)return FUN_RUNTIME_STATE;
        f->identified=1;
    }
    result=protect_slots(f,3);if(result)return result;
    result=fun_boot_manager_mount(&f->manager,budget);
    if(result && result!=FUN_BOOT_META_EMPTY)return result;
    int protection=protect_state(f);if(protection)return protection;
    f->ready=1;return result;
}
int fun_boot_update_init(fun_boot_update *f,const fun_flash_backend *backend,fun_boot_update_protect protect,
    uint32_t capacity,const fun_boot_image_policy *policy,uint32_t trials,uint32_t meta_limit,uint32_t slot_limit,uint32_t *budget)
{
    const fun_flash_layout *layout=fun_flash_reference_layout(capacity);
    if(!f || !backend || !policy || !protect || !layout || !slot_limit || !budget ||
       !backend->identify || !backend->read || !backend->program || !backend->erase || !backend->sync || !backend->in_isr ||
       !separate(f,sizeof(*f),backend,sizeof(*backend)) || !separate(f,sizeof(*f),policy,sizeof(*policy)) ||
       !separate(f,sizeof(*f),budget,sizeof(*budget)) || policy->max_image_bytes!=layout->partitions[1].size)return FUN_RUNTIME_INVALID;
    if(f->configured || f->busy)return FUN_RUNTIME_BUSY;
    if(backend->in_isr(backend->context))return FUN_RUNTIME_STATE;
    f->backend=*backend;f->protect=protect;f->layout=layout;f->erase_limit=slot_limit;
    fun_boot_metadata_io meta={meta_read,meta_program,meta_erase,meta_sync,in_isr,f};
    fun_boot_slots slots={slot_read,in_isr,f};
    int result=fun_boot_manager_init(&f->manager,&meta,&slots,policy,trials,meta_limit);if(result)return result;
    f->configured=CONFIGURED;f->busy=1;f->slot=FUN_BOOT_SLOT_NONE;
    return leave(f,rescan(f,budget));
}
int fun_boot_update_rescan(fun_boot_update *f,uint32_t *budget)
{
    int result=enter(f,budget);if(result)return result;
    if(f->active)return leave(f,FUN_RUNTIME_BUSY);
    return leave(f,rescan(f,budget));
}
int fun_boot_update_begin(fun_boot_update *f,unsigned slot,uint32_t bytes,unsigned factory,uint32_t *budget)
{
    int result=enter(f,budget);if(result)return result;
    if(!f->ready)return leave(f,FUN_RUNTIME_STATE);
    if(f->active)return leave(f,FUN_RUNTIME_BUSY);
    const fun_boot_state *s=fun_boot_metadata_get_state(&f->manager.metadata);
    if(slot>1 || factory>1 || bytes<=512 || (bytes&3u) || bytes>f->layout->partitions[1].size ||
       (s && s->confirmed==slot))return leave(f,FUN_RUNTIME_INVALID);
    if(s && (s->phase==FUN_BOOT_PENDING || s->phase==FUN_BOOT_TRIAL))return leave(f,FUN_RUNTIME_BUSY);
    if(f->manager.metadata.sequence==UINT64_MAX)return leave(f,FUN_RUNTIME_OVERFLOW);
    unsigned needs_factory=!s || s->confirmed==FUN_BOOT_SLOT_NONE;
    if(factory!=needs_factory)return leave(f,needs_factory ? FUN_BOOT_RECOVERY:FUN_RUNTIME_INVALID);
    uint32_t blocks=(bytes+4095u)/4096u;
    if(blocks>f->erase_limit-f->erase_attempts[slot])return leave(f,FUN_FLASH_WEAR_LIMIT);
    f->ready=0;f->active=1;f->slot=slot;f->total=bytes;f->received=0;
    result=protect_state(f);if(result)return leave(f,quarantine(f,result));
    for(uint32_t i=0;i<blocks;++i){
        ++f->erase_attempts[slot];
        result=erase_device(f,f->layout->partitions[slot+1].offset+i*4096,budget);if(result)return leave(f,quarantine(f,result));
    }
    result=sync_device(f,budget);if(result)return leave(f,quarantine(f,result));
    f->ready=1;return leave(f,0);
}
static uint32_t crc32(const uint8_t *p,uint32_t n)
{
    uint32_t crc=UINT32_MAX;
    for(uint32_t i=0;i<n;++i){crc^=p[i];for(unsigned b=0;b<8;++b)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));}
    return ~crc;
}
int fun_boot_update_write(fun_boot_update *f,uint32_t at,const void *data,uint32_t n,uint32_t crc,uint32_t *budget)
{
    if(!data || !n || n>256 || (f && !separate(f,sizeof(*f),data,n)) ||
       (budget && !separate(data,n,budget,sizeof(*budget))))return FUN_RUNTIME_INVALID;
    int result=enter(f,budget);if(result)return result;
    if(!f->ready || !f->active)return leave(f,FUN_RUNTIME_STATE);
    if(at>f->total || n>f->total-at)return leave(f,FUN_RUNTIME_INVALID);
    if(at>f->received || (at<f->received && n>f->received-at))return leave(f,FUN_RUNTIME_STATE);
    for(uint32_t i=0;i<n;++i)CHUNK(f)[i]=((const uint8_t *)data)[i];
    if(crc32(CHUNK(f),n)!=crc)return leave(f,FUN_BOOT_CHUNK_CRC);
    uint32_t address=f->layout->partitions[f->slot+1].offset+at;
    for(uint32_t i=0;i<n;i+=64){
        uint32_t bytes=n-i;if(bytes>64)bytes=64;
        result=read_device(f,address+i,WORK(f),bytes,budget);if(result)return leave(f,quarantine(f,result));
        for(uint32_t j=0;j<bytes;++j){
            if(at<f->received && WORK(f)[j]!=CHUNK(f)[i+j])return leave(f,FUN_BOOT_DUPLICATE);
            if(at==f->received && WORK(f)[j]!=255)return leave(f,quarantine(f,FUN_FLASH_NEEDS_ERASE));
        }
    }
    if(at<f->received)return leave(f,0);
    for(uint32_t i=0;i<n;){
        uint32_t bytes=f->geometry.page_size-(address+i)%f->geometry.page_size;
        if(bytes>64)bytes=64;
        if(bytes>n-i)bytes=n-i;
        result=program_device(f,address+i,CHUNK(f)+i,bytes,budget);if(result)return leave(f,quarantine(f,result));
        result=read_device(f,address+i,WORK(f),bytes,budget);if(result)return leave(f,quarantine(f,result));
        for(uint32_t j=0;j<bytes;++j)if(WORK(f)[j]!=CHUNK(f)[i+j])return leave(f,quarantine(f,FUN_FLASH_VERIFY));
        i+=bytes;
    }
    f->received+=n;return leave(f,0);
}
int fun_boot_update_finish(fun_boot_update *f,uint32_t *budget)
{
    int result=enter(f,budget);if(result)return result;
    if(!f->ready || !f->active || f->received!=f->total)return leave(f,FUN_RUNTIME_STATE);
    f->ready=0;result=sync_device(f,budget);
    if(!result)result=protect_slots(f,3);
    if(!result)result=fun_boot_manager_stage(&f->manager,f->slot,f->total,budget);
    f->active=0;
    if(result)return leave(f,quarantine(f,result));
    result=protect_state(f);if(result)return leave(f,quarantine(f,result));
    f->ready=1;return leave(f,0);
}
int fun_boot_update_abort(fun_boot_update *f,uint32_t *budget)
{
    int result=enter(f,budget);if(result)return result;
    if(!f->active && f->ready)return leave(f,FUN_RUNTIME_STATE);
    f->active=0;result=rescan(f,budget);
    return leave(f,result==FUN_BOOT_META_EMPTY ? 0:result);
}
int fun_boot_update_get_status(fun_boot_update *f,fun_boot_update_status *out)
{
    if(!f || f->configured!=CONFIGURED || !out || !separate(f,sizeof(*f),out,sizeof(*out)))return FUN_RUNTIME_INVALID;
    if(f->busy)return FUN_RUNTIME_BUSY;
    if(f->backend.in_isr(f->backend.context))return FUN_RUNTIME_STATE;
    const fun_boot_state *s=fun_boot_metadata_get_state(&f->manager.metadata);
    *out=(fun_boot_update_status){.ready=f->ready,.active=f->active,.slot=f->slot,.total=f->total,.received=f->received,
        .phase=s ? s->phase:0,.confirmed=s ? s->confirmed:FUN_BOOT_SLOT_NONE,.candidate=s ? s->candidate:FUN_BOOT_SLOT_NONE,
        .last_result=f->last_result,.sequence=s ? f->manager.metadata.sequence:0,
        .read_calls=f->read_calls,.program_calls=f->program_calls,.erase_calls=f->erase_calls};
    return 0;
}
int fun_boot_update_select(fun_boot_update *f,fun_boot_choice *out,uint32_t *budget)
{
    if(!out || (f && !separate(f,sizeof(*f),out,sizeof(*out))) ||
       (budget && !separate(out,sizeof(*out),budget,sizeof(*budget))))return FUN_RUNTIME_INVALID;
    int result=enter(f,budget);if(result)return result;
    if(!f->ready || f->active)return leave(f,f->active ? FUN_RUNTIME_BUSY:FUN_RUNTIME_STATE);
    result=fun_boot_manager_select(&f->manager,out,budget);
    if(result && result!=FUN_BOOT_RECOVERY)return leave(f,quarantine(f,result));
    int protection=protect_state(f);
    return leave(f,protection ? quarantine(f,protection):result);
}
int fun_boot_update_load(fun_boot_update *f,const fun_boot_choice *ticket,const fun_boot_writer *writer,uint32_t *budget)
{
    if(!ticket || !writer || (f && (!separate(f,sizeof(*f),ticket,sizeof(*ticket)) ||
       !separate(f,sizeof(*f),writer,sizeof(*writer)))))return FUN_RUNTIME_INVALID;
    int result=enter(f,budget);if(result)return result;
    if(!f->ready || f->active)return leave(f,f->active ? FUN_RUNTIME_BUSY:FUN_RUNTIME_STATE);
    result=fun_boot_manager_load(&f->manager,ticket,writer,budget);
    return leave(f,result ? quarantine(f,result):0);
}
int fun_boot_update_confirm(fun_boot_update *f,const fun_boot_choice *ticket,uint32_t *budget)
{
    if(!ticket || (f && !separate(f,sizeof(*f),ticket,sizeof(*ticket))))return FUN_RUNTIME_INVALID;
    int result=enter(f,budget);if(result)return result;
    if(!f->ready || f->active)return leave(f,f->active ? FUN_RUNTIME_BUSY:FUN_RUNTIME_STATE);
    result=fun_boot_manager_confirm(&f->manager,ticket,budget);
    if(result)return leave(f,quarantine(f,result));
    result=protect_state(f);return leave(f,result ? quarantine(f,result):0);
}
int fun_boot_update_deinit(fun_boot_update *f,uint32_t *budget)
{
    int result=enter(f,budget);if(result)return result;
    if(f->active)return leave(f,FUN_RUNTIME_BUSY);
    result=sync_device(f,budget);if(!result){f->ready=0;f->configured=0;}
    return leave(f,result);
}

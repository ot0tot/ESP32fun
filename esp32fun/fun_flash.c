/* SPDX-License-Identifier: MIT */
#include "fun_flash.h"

static int power_two(uint32_t n) { return n && !(n & (n-1u)); }
static fun_critical_token enter(fun_flash *f)
{ return f->critical.enter ? f->critical.enter(f->critical.context) : 0; }
static void leave(fun_flash *f, fun_critical_token token)
{ if(f->critical.leave)f->critical.leave(f->critical.context,token); }
static int lock(fun_flash *f)
{
    if(!f || !f->configured)return FUN_RUNTIME_STATE;
    if(f->backend.in_isr && f->backend.in_isr(f->backend.context))return FUN_RUNTIME_BUSY;
    fun_critical_token token=enter(f);int result=FUN_RUNTIME_BUSY;
    if(!f->busy){f->busy=1;result=0;}
    leave(f,token);return result;
}
static int unlock(fun_flash *f,int result)
{
    fun_critical_token token=enter(f);f->busy=0;leave(f,token);return result;
}
static int step(uint32_t *budget)
{ if(!*budget)return FUN_RUNTIME_TIMEOUT;--*budget;return 0; }
static int backend_result(fun_flash *f,int result)
{
    if(result){f->needs_sync=1;return result<0 ? result : FUN_FLASH_IO;}
    return 0;
}
static int read_chunk(fun_flash *f,uint32_t address,uint32_t length,uint32_t *budget)
{
    int result=step(budget);if(result)return result;
    return backend_result(f,f->backend.read(f->backend.context,address,f->read_words,length,budget));
}
static int do_sync(fun_flash *f,uint32_t *budget)
{
    int result=step(budget);if(result)return result;
    result=backend_result(f,f->backend.sync(f->backend.context,budget));
    if(!result)f->needs_sync=0;
    return result;
}
static int name_valid(const char *name)
{
    if(!name[0])return 0;
    for(unsigned i=0;i<FUN_FLASH_NAME_BYTES;++i){
        unsigned char c=(unsigned char)name[i];
        if(!c)return 1;
        if(c<33u || c>126u)return 0;
    }
    return 0;
}
static int name_equal(const char *a,const char *b)
{
    for(unsigned i=0;i<FUN_FLASH_NAME_BYTES;++i){
        if(a[i]!=b[i])return 0;
        if(!a[i])return 1;
    }
    return 1;
}
static int layout_valid(fun_flash *f)
{
    fun_flash_geometry g=f->geometry;
    if(!g.jedec_id || g.jedec_id>=0xffffffu || !g.capacity ||
       !power_two(g.page_size) || !power_two(g.erase_size) ||
       !power_two(g.read_alignment) || !power_two(g.program_alignment) ||
       g.page_size>g.erase_size || g.program_alignment>g.page_size ||
       g.read_alignment>g.program_alignment || g.program_alignment>FUN_FLASH_WORK_BYTES ||
       g.capacity%g.erase_size || g.protected_offset>g.capacity ||
       g.protected_size>g.capacity-g.protected_offset || f->layout_capacity>g.capacity ||
       f->layout_capacity%g.erase_size)return FUN_RUNTIME_INVALID;
    for(unsigned i=0;i<f->count;++i){
        const fun_flash_partition *p=&f->partitions[i];
        if(!name_valid(p->name) || !p->size || p->offset>f->layout_capacity ||
           p->size>f->layout_capacity-p->offset || p->offset%g.erase_size ||
           p->size%g.erase_size || p->kind>FUN_FLASH_SCRATCH || p->writable>1u ||
           (p->writable && (p->kind<=FUN_FLASH_METADATA || !p->erase_budget ||
             (g.protected_size && p->offset<g.protected_offset+g.protected_size &&
              g.protected_offset<p->offset+p->size))))return FUN_RUNTIME_INVALID;
        for(unsigned j=0;j<i;++j){
            const fun_flash_partition *q=&f->partitions[j];
            if(name_equal(p->name,q->name) ||
               (p->offset<q->offset+q->size && q->offset<p->offset+p->size))return FUN_RUNTIME_INVALID;
        }
    }
    return 0;
}
int fun_flash_probe(fun_flash *f,uint32_t budget)
{
    int result=lock(f);if(result)return result;
    if(f->needs_sync){result=do_sync(f,&budget);if(result)return unlock(f,result);}
    /* Never replace geometry on a ready object: callers may have outstanding
     * partition-relative assumptions and wear counts. */
    if(f->ready)return unlock(f,FUN_RUNTIME_BUSY);
    result=step(&budget);
    if(!result)result=backend_result(f,f->backend.identify(f->backend.context,&f->geometry,&budget));
    if(!result)result=layout_valid(f);
    if(!result)f->ready=1;
    return unlock(f,result);
}
int fun_flash_init(fun_flash *f,const fun_flash_backend *backend,const fun_critical_section *critical,
                   uint32_t version,uint32_t capacity,const fun_flash_partition *partitions,
                   uint32_t count,uint32_t budget)
{
    if(!f || !backend || !backend->identify || !backend->read || !backend->program ||
       !backend->erase || !backend->sync || !partitions || !count || count>FUN_FLASH_MAX_PARTITIONS ||
       version!=FUN_FLASH_LAYOUT_VERSION || !capacity || !budget ||
       (critical && (!!critical->enter!=!!critical->leave)))return FUN_RUNTIME_INVALID;
    if(f->configured || f->busy)return FUN_RUNTIME_BUSY;
    *f=(fun_flash){0};f->backend=*backend;if(critical)f->critical=*critical;
    f->count=count;f->layout_capacity=capacity;
    for(unsigned i=0;i<count;++i)f->partitions[i]=partitions[i];
    f->configured=1;
    return fun_flash_probe(f,budget);
}
int fun_flash_sync(fun_flash *f,uint32_t budget)
{
    int result=lock(f);if(result)return result;
    result=do_sync(f,&budget);return unlock(f,result);
}
int fun_flash_deinit(fun_flash *f,uint32_t budget)
{
    int result=lock(f);if(result)return result;
    result=do_sync(f,&budget);
    if(!result){f->ready=0;f->configured=0;}
    return unlock(f,result);
}
static int range(fun_flash *f,unsigned partition,uint32_t offset,uint32_t length,
                 int writing,uint32_t alignment,uint32_t *address)
{
    if(!f->ready || f->needs_sync)return FUN_RUNTIME_STATE;
    if(partition>=f->count || !length)return FUN_RUNTIME_INVALID;
    const fun_flash_partition *p=&f->partitions[partition];
    if(offset>p->size || length>p->size-offset || offset%alignment || length%alignment)
        return FUN_RUNTIME_INVALID;
    if(writing && (!p->writable || p->kind<=FUN_FLASH_METADATA))return FUN_FLASH_PROTECTED;
    *address=p->offset+offset;return 0;
}
static int buffer_valid(fun_flash *f,const void *data,uint32_t length)
{
    uintptr_t p=(uintptr_t)data,q=(uintptr_t)f;
    if(!data || length>UINTPTR_MAX-p)return 0;
    return p+length<=q || p>=q+sizeof(*f);
}
static uint32_t chunk(fun_flash *f,uint32_t address,uint32_t length)
{
    uint32_t n=f->geometry.page_size-address%f->geometry.page_size;
    if(n>FUN_FLASH_WORK_BYTES)n=FUN_FLASH_WORK_BYTES;
    return n<length ? n : length;
}
int fun_flash_read(fun_flash *f,unsigned partition,uint32_t offset,void *data,
                   uint32_t length,uint32_t budget,uint32_t *transferred)
{
    if(transferred)*transferred=0;
    int result=lock(f);if(result)return result;
    uint32_t address=0;
    result=range(f,partition,offset,length,0,f->geometry.read_alignment,&address);
    if(!result && !buffer_valid(f,data,length))result=FUN_RUNTIME_INVALID;
    unsigned char *out=data;uint32_t done=0;
    while(!result && done<length){
        uint32_t n=chunk(f,address+done,length-done);
        result=read_chunk(f,address+done,n,&budget);
        if(!result){
            const unsigned char *p=(const unsigned char *)f->read_words;
            for(uint32_t i=0;i<n;++i)out[done+i]=p[i];
            done+=n;
        }
    }
    if(transferred)*transferred=done;
    return unlock(f,result);
}
int fun_flash_program(fun_flash *f,unsigned partition,uint32_t offset,const void *data,
                      uint32_t length,uint32_t budget,uint32_t *transferred)
{
    if(transferred)*transferred=0;
    int result=lock(f);if(result)return result;
    uint32_t address=0;
    result=range(f,partition,offset,length,1,f->geometry.program_alignment,&address);
    if(!result && !buffer_valid(f,data,length))result=FUN_RUNTIME_INVALID;
    const unsigned char *in=data;uint32_t done=0;
    /* Validate the whole range first so a forbidden bit in a later page cannot
     * produce an earlier partial program. Caller must keep input immutable. */
    for(uint32_t checked=0;!result && checked<length;){
        uint32_t n=chunk(f,address+checked,length-checked);
        result=read_chunk(f,address+checked,n,&budget);
        const unsigned char *p=(const unsigned char *)f->read_words;
        for(uint32_t i=0;!result && i<n;++i)
            if((p[i]&in[checked+i])!=in[checked+i])result=FUN_FLASH_NEEDS_ERASE;
        checked+=n;
    }
    while(!result && done<length){
        uint32_t n=chunk(f,address+done,length-done);unsigned char *p=(unsigned char *)f->program_words;
        for(uint32_t i=0;i<n;++i)p[i]=in[done+i];
        result=step(&budget);
        if(!result){f->needs_sync=1;result=backend_result(f,f->backend.program(f->backend.context,address+done,p,n,&budget));}
        if(!result)result=read_chunk(f,address+done,n,&budget);
        const unsigned char *read=(const unsigned char *)f->read_words;
        for(uint32_t i=0;!result && i<n;++i)if(read[i]!=p[i])result=FUN_FLASH_VERIFY;
        if(!result)done+=n;
    }
    if(!result)result=do_sync(f,&budget);
    if(transferred)*transferred=done;
    return unlock(f,result);
}
int fun_flash_erase(fun_flash *f,unsigned partition,uint32_t offset,uint32_t length,
                    uint32_t budget,uint32_t *transferred)
{
    if(transferred)*transferred=0;
    int result=lock(f);if(result)return result;
    uint32_t address=0;
    result=range(f,partition,offset,length,1,f->geometry.erase_size,&address);
    uint32_t blocks=result ? 0 : length/f->geometry.erase_size,done=0;
    if(!result && blocks>f->partitions[partition].erase_budget-f->erases[partition])result=FUN_FLASH_WEAR_LIMIT;
    while(!result && done<length){
        result=step(&budget);
        if(!result){
            ++f->erases[partition];f->needs_sync=1;
            result=backend_result(f,f->backend.erase(f->backend.context,address+done,f->geometry.erase_size,&budget));
        }
        for(uint32_t checked=0;!result && checked<f->geometry.erase_size;checked+=FUN_FLASH_WORK_BYTES){
            uint32_t n=f->geometry.erase_size-checked;
            if(n>FUN_FLASH_WORK_BYTES)n=FUN_FLASH_WORK_BYTES;
            result=read_chunk(f,address+done+checked,n,&budget);
            const unsigned char *p=(const unsigned char *)f->read_words;
            for(uint32_t i=0;!result && i<n;++i)if(p[i]!=255u)result=FUN_FLASH_VERIFY;
        }
        if(!result)done+=f->geometry.erase_size;
    }
    if(!result)result=do_sync(f,&budget);
    if(transferred)*transferred=done;
    return unlock(f,result);
}

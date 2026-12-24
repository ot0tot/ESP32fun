/* SPDX-License-Identifier: MIT */
#include "fun_settings.h"

enum { BANK_HEADER=36, RECORD_HEADER=28 };
#define BANK_MAGIC 0x31534e46u
#define RECORD_MAGIC 0x31524e46u
static void copy(void *dst,const void *src,uint32_t n)
{ uint8_t *d=dst;const uint8_t *p=src;for(uint32_t i=0;i<n;++i)d[i]=p[i]; }
static int equal(const void *a,const void *b,uint32_t n)
{ const uint8_t *x=a,*y=b;for(uint32_t i=0;i<n;++i)if(x[i]!=y[i])return 0;return 1; }
static int disjoint(const void *a,uint32_t n,const void *b,uint32_t m)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n<=UINTPTR_MAX-x && m<=UINTPTR_MAX-y && (x+n<=y || y+m<=x);
}
static int buffer(fun_settings *s,const void *p,uint32_t n)
{
    return !n || (p && disjoint(p,n,s,sizeof *s) &&
        disjoint(p,n,s->entries,s->capacity*sizeof *s->entries) && disjoint(p,n,s->flash,sizeof *s->flash));
}
static uint32_t get32(const uint8_t *p)
{ return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static void put32(uint8_t *p,uint32_t n)
{ for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(n>>(8*i)); }
static uint32_t crc(uint32_t c,const uint8_t *p,uint32_t n)
{
    for(uint32_t i=0;i<n;++i){c^=p[i];for(unsigned j=0;j<8;++j)c=(c>>1)^(0xedb88320u& (0u-(c&1u)));}
    return c;
}
static uint32_t record_crc(const uint8_t *p,uint32_t payload)
{ return ~crc(crc(~0u,p+4,20),p+RECORD_HEADER,payload); }
static uint32_t span(uint32_t key,uint32_t value)
{ return RECORD_HEADER+((key+value+3u)&~3u); }
static int begin(fun_settings *s,int mounted,uint32_t budget)
{
    if(!s || !s->configured || (mounted && !s->mounted))return FUN_RUNTIME_STATE;
    if(s->busy || (s->flash->backend.in_isr &&
       s->flash->backend.in_isr(s->flash->backend.context)))return FUN_RUNTIME_BUSY;
    if(!budget)return FUN_RUNTIME_INVALID;
    s->busy=1;return 0;
}
static int end(fun_settings *s,int result,int io)
{ if(result && io)s->mounted=0;s->busy=0;return result; }
static int rd(fun_settings *s,uint32_t offset,void *p,uint32_t n,uint32_t budget)
{
    uint32_t done=0;int r=fun_flash_read(s->flash,s->partition,offset,p,n,budget,&done);
    return r ? r : done==n ? 0 : FUN_FLASH_IO;
}
static int wr(fun_settings *s,uint32_t offset,const void *p,uint32_t n,uint32_t budget)
{
    uint32_t done=0;int r=fun_flash_program(s->flash,s->partition,offset,p,n,budget,&done);
    return r ? r : done==n ? 0 : FUN_FLASH_IO;
}
static int erase_bank(fun_settings *s,uint32_t base,uint32_t budget)
{
    uint32_t done=0;int r=fun_flash_erase(s->flash,s->partition,base,s->bank_bytes,budget,&done);
    return r ? r : done==s->bank_bytes ? 0 : FUN_FLASH_IO;
}
static int commit(fun_settings *s,uint32_t offset,uint32_t budget)
{
    uint32_t zero=0;int r=fun_flash_sync(s->flash,budget);
    if(!r)r=wr(s,offset,&zero,4,budget);
    if(!r)r=fun_flash_sync(s->flash,budget);
    return r;
}
static int bank_header(fun_settings *s,uint32_t base,uint32_t schema,uint32_t generation,uint32_t budget)
{
    uint8_t *p=(uint8_t *)s->words;
    for(unsigned i=0;i<BANK_HEADER;++i)p[i]=255;
    put32(p+4,BANK_MAGIC);put32(p+8,1);put32(p+12,schema);put32(p+16,generation);
    put32(p+20,s->bank_bytes);put32(p+24,(FUN_SETTINGS_KEY_MAX<<16)|FUN_SETTINGS_VALUE_MAX);
    /* +32 is an independently programmed retirement word, excluded from CRC. */
    put32(p+28,~crc(~0u,p+4,24));
    return wr(s,base+4,p+4,BANK_HEADER-4,budget);
}
static int find(fun_settings *s,const void *key,uint32_t n)
{
    for(uint32_t i=0;i<s->count;++i)
        if(s->entries[i].key_length==n && equal(s->entries[i].key,key,n))return (int)i;
    return -1;
}
static int scan(fun_settings *s,uint32_t budget)
{
    uint32_t pos=BANK_HEADER,base=s->active*s->bank_bytes;int result;
    uint8_t *p=(uint8_t *)s->words;s->count=s->sequence=s->dirty=0;
    while(pos<=s->bank_bytes-4){
        result=rd(s,base+pos,p,4,budget);if(result)return result;
        if(get32(p)!=0){
            /* A noncommitted tail can contain partial headers or partial erases.
             * Check all remaining bytes before allowing a future append. */
            for(uint32_t q=pos;q<s->bank_bytes;){
                uint32_t n=s->bank_bytes-q;if(n>sizeof s->words)n=sizeof s->words;
                result=rd(s,base+q,p,n,budget);if(result)return result;
                for(uint32_t j=0;j<n;++j)if(p[j]!=255)s->dirty=1;
                q+=n;
            }
            s->tail=pos;return 0;
        }
        if(s->bank_bytes-pos<RECORD_HEADER)return FUN_SETTINGS_CORRUPT;
        result=rd(s,base+pos,p,RECORD_HEADER,budget);if(result)return result;
        uint32_t seq=get32(p+8),k=get32(p+12),v=get32(p+16),flag=get32(p+20);
        if(get32(p+4)!=RECORD_MAGIC || !k || k>FUN_SETTINGS_KEY_MAX ||
           v>FUN_SETTINGS_VALUE_MAX || flag>1 || (flag && v) ||
           !seq || seq!=s->sequence+1 || span(k,v)>s->bank_bytes-pos)return FUN_SETTINGS_CORRUPT;
        uint32_t n=span(k,v);
        result=rd(s,base+pos,p,n,budget);if(result)return result;
        if(get32(p+24)!=record_crc(p,k+v))return FUN_SETTINGS_CORRUPT;
        int index=find(s,p+RECORD_HEADER,k);
        if(flag){
            if(index<0)return FUN_SETTINGS_CORRUPT;
            s->entries[index]=s->entries[--s->count];
        }else{
            if(index<0){if(s->count==s->capacity)return FUN_RUNTIME_FULL;index=(int)s->count++;}
            fun_settings_entry *e=&s->entries[index];copy(e->key,p+RECORD_HEADER,k);
            e->key_length=k;e->value_length=v;e->offset=base+pos;
        }
        s->sequence=seq;pos+=n;
    }
    s->tail=pos;return 0;
}
static int mount(fun_settings *s,uint32_t expected,uint32_t budget)
{
    uint32_t gen[2]={0,0},schema[2]={0,0};int bank_err=0;uint8_t *p=(uint8_t *)s->words;
    s->mounted=0;
    for(unsigned bank=0;bank<2;++bank){
        int r=rd(s,bank*s->bank_bytes,p,BANK_HEADER,budget);if(r)return r;
        if(get32(p)!=0 || get32(p+32)!=UINT32_MAX)continue;
        if(get32(p+4)!=BANK_MAGIC || get32(p+28)!=~crc(~0u,p+4,24)){
            bank_err=FUN_SETTINGS_CORRUPT;continue;
        }
        if(get32(p+8)!=1 || get32(p+24)!=((FUN_SETTINGS_KEY_MAX<<16)|FUN_SETTINGS_VALUE_MAX)){
            if(!bank_err)bank_err=FUN_SETTINGS_VERSION;
            continue;
        }
        if(get32(p+20)!=s->bank_bytes || !get32(p+16)){
            bank_err=FUN_SETTINGS_CORRUPT;continue;
        }
        gen[bank]=get32(p+16);schema[bank]=get32(p+12);
    }
    if(!gen[0] && !gen[1])return bank_err ? bank_err : FUN_RUNTIME_EMPTY;
    if(gen[0]==gen[1])return FUN_SETTINGS_CORRUPT;
    s->active=gen[1]>gen[0];s->generation=gen[s->active];s->schema=schema[s->active];
    if(s->schema!=expected)return FUN_SETTINGS_VERSION;
    int r=scan(s,budget);if(!r)s->mounted=1;return r;
}
int fun_settings_init(fun_settings *s,fun_flash *f,unsigned part,fun_settings_entry *entries,uint32_t capacity)
{
    if(!s || !f || !f->ready || !entries || !capacity || capacity>UINT32_MAX/sizeof *entries ||
       capacity>INT32_MAX || part>=f->count || !disjoint(s,sizeof *s,f,sizeof *f) ||
       !disjoint(s,sizeof *s,entries,capacity*sizeof *entries) ||
       !disjoint(entries,capacity*sizeof *entries,f,sizeof *f))
        return FUN_RUNTIME_INVALID;
    if(s->configured)return FUN_RUNTIME_BUSY;
    const fun_flash_partition *p=&f->partitions[part];
    if(p->kind!=FUN_FLASH_SETTINGS || !p->writable || p->size%2 ||
       p->size/2%f->geometry.erase_size || p->size/2<BANK_HEADER+FUN_SETTINGS_RECORD_BYTES ||
       f->geometry.read_alignment>4 || f->geometry.program_alignment>4)return FUN_RUNTIME_INVALID;
    *s=(fun_settings){0};s->flash=f;s->partition=part;s->bank_bytes=p->size/2;
    s->entries=entries;s->capacity=capacity;s->configured=1;return 0;
}
int fun_settings_mount(fun_settings *s,uint32_t schema,uint32_t budget)
{ int r=begin(s,0,budget);if(r)return r;r=mount(s,schema,budget);return end(s,r,1); }
int fun_settings_format(fun_settings *s,uint32_t schema,uint32_t budget)
{
    int r=begin(s,0,budget);if(r)return r;s->mounted=0;
    r=erase_bank(s,0,budget);if(!r)r=erase_bank(s,s->bank_bytes,budget);
    if(!r)r=bank_header(s,0,schema,1,budget);
    if(!r)r=commit(s,0,budget);
    if(!r)r=mount(s,schema,budget);
    return end(s,r,1);
}
static int key_valid(const void *key,uint32_t n)
{ return key && n && n<=FUN_SETTINGS_KEY_MAX; }
static int load(fun_settings *s,fun_settings_entry *e,uint32_t budget)
{
    uint8_t *p=(uint8_t *)s->words;uint32_t n=span(e->key_length,e->value_length);
    int r=rd(s,e->offset,p,n,budget);if(r)return r;
    if(get32(p)!=0 || get32(p+4)!=RECORD_MAGIC || get32(p+12)!=e->key_length ||
       get32(p+16)!=e->value_length || get32(p+20) ||
       !equal(e->key,p+RECORD_HEADER,e->key_length) ||
       get32(p+24)!=record_crc(p,e->key_length+e->value_length))return FUN_SETTINGS_CORRUPT;
    return 0;
}
int fun_settings_get(fun_settings *s,const void *key,uint32_t n,void *value,uint32_t cap,uint32_t *length,uint32_t budget)
{
    if(!length || !key_valid(key,n) || (!value && cap))return FUN_RUNTIME_INVALID;
    int r=begin(s,1,budget);if(r)return r;
    if(!buffer(s,key,n) || !buffer(s,value,cap) || !buffer(s,length,sizeof *length) ||
       !disjoint(length,sizeof *length,key,n) || !disjoint(length,sizeof *length,value,cap))
        return end(s,FUN_RUNTIME_INVALID,0);
    *length=0;int index=find(s,key,n);
    if(index<0)return end(s,FUN_SETTINGS_NOT_FOUND,0);
    fun_settings_entry *e=&s->entries[index];*length=e->value_length;
    if(cap<e->value_length)return end(s,FUN_SETTINGS_BUFFER,0);
    r=load(s,e,budget);if(!r && e->value_length)copy(value,(uint8_t *)s->words+RECORD_HEADER+n,e->value_length);
    return end(s,r,1);
}
static int append(fun_settings *s,uint32_t base,uint32_t pos,uint32_t seq,const void *key,uint32_t k,
                  const void *value,uint32_t v,uint32_t flag,uint32_t budget)
{
    uint8_t *p=(uint8_t *)s->words;uint32_t n=span(k,v);
    for(uint32_t i=0;i<n;++i)p[i]=255;
    put32(p+4,RECORD_MAGIC);put32(p+8,seq);put32(p+12,k);put32(p+16,v);put32(p+20,flag);
    copy(p+RECORD_HEADER,key,k);if(v)copy(p+RECORD_HEADER+k,value,v);
    put32(p+24,record_crc(p,k+v));
    int r=wr(s,base+pos+4,p+4,n-4,budget);if(!r)r=commit(s,base+pos,budget);return r;
}
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int rebuild_convert_append(fun_settings *s,uint32_t base,uint32_t *pos,uint32_t *seq,
    const uint8_t *saved_key,uint32_t ek,const uint8_t *old,uint32_t ev,
    fun_settings_convert convert,void *context,uint32_t budget)
{
    uint8_t out[FUN_SETTINGS_VALUE_MAX];uint32_t nv=FUN_SETTINGS_VALUE_MAX;
    int r=convert(context,saved_key,ek,old,ev,out,&nv);
    if(r)return r;
    if(nv>FUN_SETTINGS_VALUE_MAX)return FUN_RUNTIME_INVALID;
    uint32_t n=span(ek,nv);if(n>s->bank_bytes-*pos)return FUN_RUNTIME_FULL;
    r=append(s,base,*pos,++*seq,saved_key,ek,out,nv,0,budget);
    if(!r)*pos+=n;
    return r;
}
/* Copy only current live records, optionally replacing/deleting one key or
 * transforming values. Destination activation is the sole transaction commit.
 * The old bank is retained. Retire its header before reuse so interrupted
 * prefix erases cannot present its partially erased header as committed. */
static int rebuild(fun_settings *s,const void *key,uint32_t k,const void *value,uint32_t v,int deleting,
                    uint32_t schema,fun_settings_convert convert,void *context,uint32_t budget)
{
    uint32_t base=(1u-s->active)*s->bank_bytes,pos=BANK_HEADER,seq=0;
    if(s->generation==UINT32_MAX)return FUN_RUNTIME_OVERFLOW;
    uint32_t needed=BANK_HEADER;
    for(uint32_t i=0;i<s->count;++i){fun_settings_entry *e=&s->entries[i];
        if(k && e->key_length==k && equal(e->key,key,k))continue;
        if(span(e->key_length,e->value_length)>s->bank_bytes-needed)return FUN_RUNTIME_FULL;
        needed+=span(e->key_length,e->value_length);
    }
    if(k && !deleting && span(k,v)>s->bank_bytes-needed)return FUN_RUNTIME_FULL;
    uint32_t retired=0;
    int r=wr(s,base+32,&retired,4,budget);if(r)return r;
    r=fun_flash_sync(s->flash,budget);if(r)return r;
    r=erase_bank(s,base,budget);if(r)return r;
    r=bank_header(s,base,schema,s->generation+1,budget);if(r)return r;
    uint8_t old[FUN_SETTINGS_VALUE_MAX],saved_key[FUN_SETTINGS_KEY_MAX];
    for(uint32_t i=0;i<s->count;++i){
        fun_settings_entry *e=&s->entries[i];uint32_t ek=e->key_length,ev=e->value_length;
        if(k && ek==k && equal(e->key,key,k))continue;
        copy(saved_key,e->key,ek);r=load(s,e,budget);if(r)return r;
        copy(old,(uint8_t *)s->words+RECORD_HEADER+ek,ev);
        if(convert){
            r=rebuild_convert_append(s,base,&pos,&seq,saved_key,ek,old,ev,convert,context,budget);
            if(r)return r;
        }else{
            uint32_t n=span(ek,ev);if(n>s->bank_bytes-pos)return FUN_RUNTIME_FULL;
            r=append(s,base,pos,++seq,saved_key,ek,old,ev,0,budget);if(r)return r;pos+=n;
        }
    }
    if(k && !deleting){uint32_t n=span(k,v);if(n>s->bank_bytes-pos)return FUN_RUNTIME_FULL;
        r=append(s,base,pos,++seq,key,k,value,v,0,budget);if(r)return r;}
    r=commit(s,base,budget);if(!r)r=mount(s,schema,budget);return r;
}
static int change(fun_settings *s,const void *key,uint32_t k,const void *value,uint32_t v,int deleting,uint32_t budget)
{
    if(!key_valid(key,k) || v>FUN_SETTINGS_VALUE_MAX || (!value && v))return FUN_RUNTIME_INVALID;
    int r=begin(s,1,budget);if(r)return r;
    if(!buffer(s,key,k) || !buffer(s,value,v))return end(s,FUN_RUNTIME_INVALID,0);
    int index=find(s,key,k);
    if(deleting && index<0)return end(s,FUN_SETTINGS_NOT_FOUND,0);
    if(!deleting && index<0 && s->count==s->capacity)return end(s,FUN_RUNTIME_FULL,0);
    uint32_t n=span(k,v);
    if(s->dirty || n>s->bank_bytes-s->tail || s->sequence==UINT32_MAX){
        r=rebuild(s,key,k,value,v,deleting,s->schema,0,0,budget);
        return end(s,r,1);
    }
    uint32_t base=s->active*s->bank_bytes,pos=s->tail;
    r=append(s,base,pos,s->sequence+1,key,k,value,v,(uint32_t)deleting,budget);
    if(!r){
        if(deleting){
            s->entries[index]=s->entries[--s->count];
        }else{
            if(index<0)index=(int)s->count++;
            fun_settings_entry *e=&s->entries[index];
            copy(e->key,key,k);e->key_length=k;e->value_length=v;e->offset=base+pos;
        }
        ++s->sequence;s->tail=pos+n;
    }
    return end(s,r,1);
}
int fun_settings_put(fun_settings *s,const void *key,uint32_t k,const void *value,uint32_t v,uint32_t budget)
{ return change(s,key,k,value,v,0,budget); }
int fun_settings_delete(fun_settings *s,const void *key,uint32_t k,uint32_t budget)
{ return change(s,key,k,0,0,1,budget); }
int fun_settings_compact(fun_settings *s,uint32_t budget)
{
    int r=begin(s,1,budget);if(r)return r;
    r=rebuild(s,0,0,0,0,0,s->schema,0,0,budget);return end(s,r,1);
}
int fun_settings_migrate(fun_settings *s,uint32_t schema,fun_settings_convert convert,void *context,uint32_t budget)
{
    if(!convert)return FUN_RUNTIME_INVALID;
    int r=begin(s,1,budget);if(r)return r;
    if(schema==s->schema)return end(s,FUN_RUNTIME_INVALID,0);
    r=rebuild(s,0,0,0,0,0,schema,convert,context,budget);return end(s,r,1);
}

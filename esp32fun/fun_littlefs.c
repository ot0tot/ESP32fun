/* SPDX-License-Identifier: MIT */
#include "fun_littlefs.h"

static int separate(const void *a,uint32_t n,const void *b,uint32_t m)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n<=UINTPTR_MAX-x && m<=UINTPTR_MAX-y && (x+n<=y || y+m<=x);
}
static int buffer(fun_littlefs *s,const void *p,uint32_t n)
{
    return !n || (p && separate(p,n,s,sizeof *s) && separate(p,n,s->_flash,sizeof *s->_flash) &&
        separate(p,n,s->_config.read_buffer,s->_config.cache_size) &&
        separate(p,n,s->_config.prog_buffer,s->_config.cache_size) &&
        separate(p,n,s->_config.lookahead_buffer,s->_config.lookahead_size));
}
static int path_ok(const char *p)
{ if(!p || !*p)return 0;for(unsigned i=0;i<FUN_LITTLEFS_PATH_MAX;++i)if(!p[i])return 1;return 0; }
static int begin(fun_littlefs *s,int mounted,int allow_fault)
{
    if(!s || !s->_configured)return FUN_LITTLEFS_STATE;
    fun_flash *f=s->_flash;
    if(f->backend.in_isr && f->backend.in_isr(f->backend.context))return FUN_LITTLEFS_BUSY;
    fun_critical_token token=f->critical.enter ? f->critical.enter(f->critical.context) : 0;
    int r=0;
    if(s->_busy)r=FUN_LITTLEFS_BUSY;
    else if(s->_faulted && !allow_fault)r=FUN_LITTLEFS_FAULT;
    else if(mounted && !s->_mounted)r=FUN_LITTLEFS_STATE;
    else s->_busy=1;
    if(f->critical.leave)f->critical.leave(f->critical.context,token);
    return r;
}
static int finish(fun_littlefs *s,int r)
{
    if(r>=0 && s->_faulted)r=LFS_ERR_IO;
    fun_flash *f=s->_flash;
    fun_critical_token token=f->critical.enter ? f->critical.enter(f->critical.context) : 0;
    s->_busy=0;
    if(f->critical.leave)f->critical.leave(f->critical.context,token);
    return r;
}
static int flash_result(fun_littlefs *s,int r)
{ if(r){s->_faulted=1;s->last_flash_error=r;return LFS_ERR_IO;}return 0; }
static int valid_range(const struct lfs_config *c,lfs_block_t b,lfs_off_t off,lfs_size_t n,uint32_t align)
{ return b<c->block_count && off<=c->block_size && n<=c->block_size-off && !(off%align) && !(n%align); }
static int read_block(const struct lfs_config *c,lfs_block_t b,lfs_off_t off,void *data,lfs_size_t n)
{
    fun_littlefs *s=c->context;uint32_t done=0;
    if(!s->_busy || s->_faulted || !valid_range(c,b,off,n,c->read_size))return LFS_ERR_IO;
    if(!n)return 0;
    ++s->read_calls;int r=fun_flash_read(s->_flash,s->_partition,b*c->block_size+off,data,n,s->_budget,&done);
    s->read_bytes+=done;return flash_result(s,r ? r : done==n ? 0 : FUN_FLASH_IO);
}
static int program_block(const struct lfs_config *c,lfs_block_t b,lfs_off_t off,const void *data,lfs_size_t n)
{
    fun_littlefs *s=c->context;uint32_t done=0;
    if(!s->_busy || s->_faulted || !valid_range(c,b,off,n,c->prog_size))return LFS_ERR_IO;
    if(!n)return 0;
    ++s->program_calls;int r=fun_flash_program(s->_flash,s->_partition,b*c->block_size+off,data,n,s->_budget,&done);
    s->program_bytes+=done;return flash_result(s,r ? r : done==n ? 0 : FUN_FLASH_IO);
}
static int erase_block(const struct lfs_config *c,lfs_block_t b)
{
    fun_littlefs *s=c->context;uint32_t done=0;
    if(!s->_busy || s->_faulted || b>=c->block_count)return LFS_ERR_IO;
    ++s->erase_calls;int r=fun_flash_erase(s->_flash,s->_partition,b*c->block_size,c->block_size,s->_budget,&done);
    return flash_result(s,r ? r : done==c->block_size ? 0 : FUN_FLASH_IO);
}
static int sync_flash(const struct lfs_config *c)
{
    fun_littlefs *s=c->context;
    if(!s->_busy || s->_faulted)return LFS_ERR_IO;
    ++s->sync_calls;return flash_result(s,fun_flash_sync(s->_flash,s->_budget));
}
int fun_littlefs_init(fun_littlefs *s,fun_flash *f,unsigned partition,void *read,void *program,
    uint32_t cache,void *look,uint32_t look_bytes,uint32_t budget)
{
    if(!s || !f || !f->ready || partition>=f->count || !read || !program || !look || !budget ||
       !look_bytes || look_bytes%8 || !separate(s,sizeof *s,f,sizeof *f))return FUN_LITTLEFS_INVALID;
    if(s->_configured)return FUN_LITTLEFS_BUSY;
    const fun_flash_partition *p=&f->partitions[partition];
    if(p->kind!=FUN_FLASH_FILESYSTEM || !p->writable || cache<64 ||
       !f->geometry.erase_size || f->geometry.erase_size%cache ||
       cache%f->geometry.read_alignment || cache%f->geometry.program_alignment ||
       f->geometry.erase_size<128 || p->size/f->geometry.erase_size<2 ||
       !separate(read,cache,program,cache) || !separate(read,cache,look,look_bytes) ||
       !separate(program,cache,look,look_bytes))return FUN_LITTLEFS_INVALID;
    void *buffers[]={read,program,look};uint32_t sizes[]={cache,cache,look_bytes};
    for(unsigned i=0;i<3;++i)if(!separate(buffers[i],sizes[i],s,sizeof *s) ||
        !separate(buffers[i],sizes[i],f,sizeof *f))return FUN_LITTLEFS_INVALID;
    *s=(fun_littlefs){0};s->_flash=f;s->_partition=partition;s->_budget=budget;s->_configured=1;s->_epoch=1;
    s->_config=(struct lfs_config){.context=s,.read=read_block,.prog=program_block,.erase=erase_block,.sync=sync_flash,
        .read_size=f->geometry.read_alignment,.prog_size=f->geometry.program_alignment,
        .block_size=f->geometry.erase_size,.block_count=p->size/f->geometry.erase_size,
        .block_cycles=100,.cache_size=cache,.lookahead_size=look_bytes,
        .read_buffer=read,.prog_buffer=program,.lookahead_buffer=look};
    return 0;
}
static int prepare(fun_littlefs *s)
{
    if(s->_mounted || s->_handles)return FUN_LITTLEFS_BUSY;
    s->_faulted=0;
    int r=flash_result(s,fun_flash_sync(s->_flash,s->_budget));
    if(!r)s->_lfs=(lfs_t){0};
    return r;
}
int fun_littlefs_mount(fun_littlefs *s)
{
    int r=begin(s,0,1);if(r)return r;
    r=prepare(s);if(!r)r=lfs_mount(&s->_lfs,&s->_config);
    if(!r)s->_mounted=1;
    return finish(s,r);
}
int fun_littlefs_format(fun_littlefs *s)
{
    int r=begin(s,0,1);if(r)return r;
    r=prepare(s);if(!r)r=lfs_format(&s->_lfs,&s->_config);return finish(s,r);
}
int fun_littlefs_unmount(fun_littlefs *s)
{
    int r=begin(s,1,0);if(r)return r;
    if(s->_handles)return finish(s,FUN_LITTLEFS_BUSY);
    r=lfs_unmount(&s->_lfs);if(!r)s->_mounted=0;return finish(s,r);
}
int fun_littlefs_abandon(fun_littlefs *s)
{
    int r=begin(s,0,1);if(r)return r;
    if(s->_epoch==UINT32_MAX)return finish(s,FUN_LITTLEFS_OVERFLOW);
    ++s->_epoch;s->_mounted=s->_handles=s->_faulted=0;s->_files=0;s->_lfs=(lfs_t){0};return finish(s,0);
}
static int file_begin(fun_littlefs *s,fun_littlefs_file *h)
{
    int r=begin(s,1,0);if(r)return r;
    if(!h || !h->_opened || h->_owner!=s || h->_epoch!=s->_epoch)return finish(s,FUN_LITTLEFS_STATE);
    return 0;
}
int fun_littlefs_file_open(fun_littlefs *s,fun_littlefs_file *h,const char *path,int flags,void *cache,uint32_t n)
{
    if(!h || !path_ok(path))return FUN_LITTLEFS_INVALID;
    int r=begin(s,1,0);if(r)return r;
    if(h->_opened)return finish(s,FUN_LITTLEFS_BUSY);
    if(n!=s->_config.cache_size || !buffer(s,cache,n) || !buffer(s,h,sizeof *h) ||
       !separate(cache,n,h,sizeof *h))return finish(s,FUN_LITTLEFS_INVALID);
    for(fun_littlefs_file *p=s->_files;p;p=p->_next)
        if(!separate(cache,n,p->_config.buffer,n) || !separate(h,sizeof *h,p,sizeof *p) ||
           !separate(cache,n,p,sizeof *p) || !separate(h,sizeof *h,p->_config.buffer,n))
            return finish(s,FUN_LITTLEFS_INVALID);
    int access=flags&3;
    if(access<LFS_O_RDONLY || access>LFS_O_RDWR || flags&~(3|LFS_O_CREAT|LFS_O_EXCL|LFS_O_TRUNC|LFS_O_APPEND) ||
       (access==LFS_O_RDONLY && flags&(LFS_O_TRUNC|LFS_O_APPEND)))return finish(s,FUN_LITTLEFS_INVALID);
    if(s->_handles==UINT32_MAX)return finish(s,FUN_LITTLEFS_OVERFLOW);
    *h=(fun_littlefs_file){0};h->_config.buffer=cache;
    r=lfs_file_opencfg(&s->_lfs,&h->_file,path,flags,&h->_config);
    if(!r){h->_owner=s;h->_epoch=s->_epoch;h->_opened=1;h->_next=s->_files;s->_files=h;++s->_handles;}
    return finish(s,r);
}
int fun_littlefs_file_close(fun_littlefs *s,fun_littlefs_file *h)
{
    int r=file_begin(s,h);if(r)return r;
    r=lfs_file_close(&s->_lfs,&h->_file);
    fun_littlefs_file **p=&s->_files;while(*p && *p!=h)p=&(*p)->_next;
    if(*p)*p=h->_next;
    h->_opened=0;--s->_handles;return finish(s,r);
}
int fun_littlefs_file_sync(fun_littlefs *s,fun_littlefs_file *h)
{ int r=file_begin(s,h);if(r)return r;r=lfs_file_sync(&s->_lfs,&h->_file);return finish(s,r); }
lfs_ssize_t fun_littlefs_file_read(fun_littlefs *s,fun_littlefs_file *h,void *p,uint32_t n)
{
    int r=file_begin(s,h);if(r)return r;
    if(n>INT32_MAX || !buffer(s,p,n) || !separate(p,n,h,sizeof *h) ||
       !separate(p,n,h->_config.buffer,s->_config.cache_size))return finish(s,FUN_LITTLEFS_INVALID);
    if((h->_file.flags&3)==LFS_O_WRONLY)return finish(s,LFS_ERR_BADF);
    r=lfs_file_read(&s->_lfs,&h->_file,p,n);return finish(s,r);
}
lfs_ssize_t fun_littlefs_file_write(fun_littlefs *s,fun_littlefs_file *h,const void *p,uint32_t n)
{
    int r=file_begin(s,h);if(r)return r;
    if(n>INT32_MAX || !buffer(s,p,n) || !separate(p,n,h,sizeof *h) ||
       !separate(p,n,h->_config.buffer,s->_config.cache_size))return finish(s,FUN_LITTLEFS_INVALID);
    if((h->_file.flags&3)==LFS_O_RDONLY)return finish(s,LFS_ERR_BADF);
    r=lfs_file_write(&s->_lfs,&h->_file,p,n);return finish(s,r);
}
lfs_soff_t fun_littlefs_file_seek(fun_littlefs *s,fun_littlefs_file *h,int32_t offset,int whence)
{
    if(whence<LFS_SEEK_SET || whence>LFS_SEEK_END)return FUN_LITTLEFS_INVALID;
    int r=file_begin(s,h);if(r)return r;r=lfs_file_seek(&s->_lfs,&h->_file,offset,whence);return finish(s,r);
}
int fun_littlefs_file_truncate(fun_littlefs *s,fun_littlefs_file *h,uint32_t n)
{
    int r=file_begin(s,h);if(r)return r;
    if((h->_file.flags&3)==LFS_O_RDONLY)return finish(s,LFS_ERR_BADF);
    if(n>INT32_MAX)return finish(s,FUN_LITTLEFS_INVALID);
    r=lfs_file_truncate(&s->_lfs,&h->_file,n);return finish(s,r);
}
int fun_littlefs_mkdir(fun_littlefs *s,const char *p)
{ if(!path_ok(p))return FUN_LITTLEFS_INVALID;int r=begin(s,1,0);if(r)return r;r=lfs_mkdir(&s->_lfs,p);return finish(s,r); }
int fun_littlefs_remove(fun_littlefs *s,const char *p)
{ if(!path_ok(p))return FUN_LITTLEFS_INVALID;int r=begin(s,1,0);if(r)return r;r=lfs_remove(&s->_lfs,p);return finish(s,r); }
int fun_littlefs_rename(fun_littlefs *s,const char *a,const char *b)
{ if(!path_ok(a)||!path_ok(b))return FUN_LITTLEFS_INVALID;int r=begin(s,1,0);if(r)return r;r=lfs_rename(&s->_lfs,a,b);return finish(s,r); }
int fun_littlefs_stat(fun_littlefs *s,const char *p,struct lfs_info *info)
{
    if(!path_ok(p)||!info)return FUN_LITTLEFS_INVALID;
    int r=begin(s,1,0);if(r)return r;
    if(!buffer(s,info,sizeof *info))return finish(s,FUN_LITTLEFS_INVALID);
    r=lfs_stat(&s->_lfs,p,info);return finish(s,r);
}
int fun_littlefs_fs_stat(fun_littlefs *s,struct lfs_fsinfo *info)
{
    if(!info)return FUN_LITTLEFS_INVALID;
    int r=begin(s,1,0);if(r)return r;
    if(!buffer(s,info,sizeof *info))return finish(s,FUN_LITTLEFS_INVALID);
    r=lfs_fs_stat(&s->_lfs,info);return finish(s,r);
}
lfs_ssize_t fun_littlefs_fs_size(fun_littlefs *s)
{ int r=begin(s,1,0);if(r)return r;r=lfs_fs_size(&s->_lfs);return finish(s,r); }
static int dir_begin(fun_littlefs *s,fun_littlefs_dir *h)
{
    int r=begin(s,1,0);if(r)return r;
    if(!h || !h->_opened || h->_owner!=s || h->_epoch!=s->_epoch)return finish(s,FUN_LITTLEFS_STATE);
    return 0;
}
int fun_littlefs_dir_open(fun_littlefs *s,fun_littlefs_dir *h,const char *p)
{
    if(!h || !path_ok(p))return FUN_LITTLEFS_INVALID;
    int r=begin(s,1,0);if(r)return r;
    if(h->_opened)return finish(s,FUN_LITTLEFS_BUSY);
    if(!buffer(s,h,sizeof *h))return finish(s,FUN_LITTLEFS_INVALID);
    if(s->_handles==UINT32_MAX)return finish(s,FUN_LITTLEFS_OVERFLOW);
    *h=(fun_littlefs_dir){0};r=lfs_dir_open(&s->_lfs,&h->_dir,p);
    if(!r){h->_owner=s;h->_epoch=s->_epoch;h->_opened=1;++s->_handles;}
    return finish(s,r);
}
int fun_littlefs_dir_read(fun_littlefs *s,fun_littlefs_dir *h,struct lfs_info *info)
{
    if(!info)return FUN_LITTLEFS_INVALID;
    int r=dir_begin(s,h);if(r)return r;
    if(!buffer(s,info,sizeof *info) || !separate(info,sizeof *info,h,sizeof *h))return finish(s,FUN_LITTLEFS_INVALID);
    r=lfs_dir_read(&s->_lfs,&h->_dir,info);return finish(s,r);
}
int fun_littlefs_dir_close(fun_littlefs *s,fun_littlefs_dir *h)
{
    int r=dir_begin(s,h);if(r)return r;r=lfs_dir_close(&s->_lfs,&h->_dir);
    if(!r){h->_opened=0;--s->_handles;}return finish(s,r);
}

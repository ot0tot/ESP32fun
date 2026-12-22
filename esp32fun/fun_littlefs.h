/* SPDX-License-Identifier: MIT */
#ifndef FUN_LITTLEFS_H
#define FUN_LITTLEFS_H
#include "fun_flash.h"
#include "fun_littlefs_config.h"
#include "third_party/littlefs/lfs.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Adapter errors do not collide with the upstream LFS_ERR_* namespace. */
enum { FUN_LITTLEFS_STATE=-1000, FUN_LITTLEFS_BUSY=-1001,
       FUN_LITTLEFS_INVALID=-1002, FUN_LITTLEFS_FAULT=-1003,
       FUN_LITTLEFS_OVERFLOW=-1004 };
#define FUN_LITTLEFS_PATH_MAX 512u
typedef struct fun_littlefs fun_littlefs;
typedef struct fun_littlefs_file {
    lfs_file_t _file;
    struct lfs_file_config _config;
    struct fun_littlefs_file *_next;
    fun_littlefs *_owner;
    uint32_t _epoch, _opened;
} fun_littlefs_file;
typedef struct {
    lfs_dir_t _dir;
    fun_littlefs *_owner;
    uint32_t _epoch, _opened;
} fun_littlefs_dir;
struct fun_littlefs {
    lfs_t _lfs;
    struct lfs_config _config;
    fun_flash *_flash;
    fun_littlefs_file *_files;
    uint32_t _partition, _budget, _configured, _mounted, _busy, _faulted;
    uint32_t _epoch, _handles;
    int last_flash_error;
    uint64_t read_bytes, program_bytes;
    uint32_t read_calls, program_calls, erase_calls, sync_calls;
};
/* Zero-initialize all objects. Caller retains them and the distinct read,
 * program, lookahead and file buffers until unmount/close. No heap or implicit
 * formatting. Only a writable FILESYSTEM partition is accepted. Cache size
 * must divide an erase block, be >=64 and divisible by flash read/program
 * alignment. Lookahead length is a nonzero multiple of 8. Main context only.
 * Operations use a nonblocking volume guard and return BUSY on reentry/ISR.
 * Other callers of the partition, other cores, and raw upstream lfs_* calls
 * must be excluded by the application. Fields prefixed '_' are private. */
int fun_littlefs_init(fun_littlefs *,fun_flash *,unsigned partition,
    void *read_buffer,void *program_buffer,uint32_t cache_bytes,
    void *lookahead_buffer,uint32_t lookahead_bytes,uint32_t io_budget);
int fun_littlefs_mount(fun_littlefs *);
int fun_littlefs_format(fun_littlefs *); /* Explicitly destructive; unmounted only. */
int fun_littlefs_unmount(fun_littlefs *); /* BUSY while a handle is open. */
/* Drop RAM state without flushing or touching flash. Invalidates all handles.
 * Zero old file/dir objects before reopening them. Mount then syncs the flash
 * transport before reading; recovery never formats. */
int fun_littlefs_abandon(fun_littlefs *);
int fun_littlefs_file_open(fun_littlefs *,fun_littlefs_file *,const char *,int flags,
    void *cache_buffer,uint32_t cache_bytes);
int fun_littlefs_file_close(fun_littlefs *,fun_littlefs_file *);
int fun_littlefs_file_sync(fun_littlefs *,fun_littlefs_file *);
lfs_ssize_t fun_littlefs_file_read(fun_littlefs *,fun_littlefs_file *,void *,uint32_t);
lfs_ssize_t fun_littlefs_file_write(fun_littlefs *,fun_littlefs_file *,const void *,uint32_t);
lfs_soff_t fun_littlefs_file_seek(fun_littlefs *,fun_littlefs_file *,int32_t,int whence);
int fun_littlefs_file_truncate(fun_littlefs *,fun_littlefs_file *,uint32_t);
int fun_littlefs_mkdir(fun_littlefs *,const char *);
int fun_littlefs_remove(fun_littlefs *,const char *);
int fun_littlefs_rename(fun_littlefs *,const char *,const char *);
int fun_littlefs_stat(fun_littlefs *,const char *,struct lfs_info *);
int fun_littlefs_fs_stat(fun_littlefs *,struct lfs_fsinfo *);
lfs_ssize_t fun_littlefs_fs_size(fun_littlefs *);
int fun_littlefs_dir_open(fun_littlefs *,fun_littlefs_dir *,const char *);
int fun_littlefs_dir_read(fun_littlefs *,fun_littlefs_dir *,struct lfs_info *);
int fun_littlefs_dir_close(fun_littlefs *,fun_littlefs_dir *);
/* Files commit only on successful sync/close; rename/remove are metadata
 * transactions. A failed I/O quarantines the volume: abandon RAM state and
 * remount before reuse. The returned error may follow an already durable
 * change; inspect recovered contents rather than assuming it was rolled back.
 * last_flash_error retains the underlying flash error; other errors use LFS_ERR.
 * io_budget bounds each flash call, not total filesystem duration. Metadata
 * has CRCs; file data needs application checksums for corruption detection. */
#ifdef __cplusplus
}
#endif
#endif

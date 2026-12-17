#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "pxa/posix/pxa_scoped_fs.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#if defined(__linux__) && !defined(ESP_PLATFORM)
#include <sys/syscall.h>
#endif
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
typedef struct {
    int parent, owned, replace;
    struct stat original;
    uint64_t written;
    char temp[32];
#ifdef ESP_PLATFORM
    char *target,*temp_path;
#endif
} staged_file_t;

#define SCOPED_MAGIC UINT32_C(0x50585346)
#define SCOPED_ALIGN 16u
typedef struct {
    uint64_t epoch, grant_revision;
    uint16_t grant_index;
    int fd;
    staged_file_t *stage;
    DIR *directory;
    uint8_t occupied, kind;
    char relative[PXA_SCOPED_FS_PATH_BYTES];
} scoped_entry_t;
struct pxa_scoped_fs {
    uint32_t magic, next_stage;
    pxa_scoped_fs_config_t config;
    /* Owner-serialized scratch follows the workspace's allocation policy,
     * rather than consuming another kilobyte of an ESP task's SRAM stack. */
    char native_path[2*PXA_SCOPED_FS_PATH_BYTES+2];
    scoped_entry_t entries[];
};
static pxa_status_t os_error(void) {
    switch (errno) {
    case EEXIST: return PXA_STATUS_BUSY;
    case ENOSPC: return PXA_STATUS_QUOTA_EXCEEDED;
    case ENOENT: return PXA_STATUS_NOT_FOUND;
    case EACCES: case EPERM: case ELOOP: case EROFS: return PXA_STATUS_DENIED;
    case EMFILE: case ENFILE: case ENOMEM: return PXA_STATUS_RESOURCE_LIMIT;
    case ENAMETOOLONG: return PXA_STATUS_LIMIT_EXCEEDED;
    default: return PXA_STATUS_IO_ERROR;
    }
}
static int path_valid(const char *p) {
    size_t n = strnlen(p,PXA_SCOPED_FS_PATH_BYTES);
    if(n>=PXA_SCOPED_FS_PATH_BYTES)return 0;
    /* The wire limit applies to each Guest request, not to the Host-selected
     * prefix plus that request. Preserve the exact scoped segment grammar. */
    for(size_t offset=0;offset<n;) {
        const char *slash=strchr(p+offset,'/');
        size_t size=slash?(size_t)(slash-(p+offset)):n-offset;
        if(!pxa_fs_scoped_path_is_valid((pxa_bytes_t){(const uint8_t *)p+offset,size}))return 0;
        if(!slash)break;
        offset+=size+1;
        if(offset==n)return 0;
    }
    return 1;
}
static int host_path_absolute(const char *path) {
#ifdef _WIN32
    return (((path[0]>='A' && path[0]<='Z') || (path[0]>='a' && path[0]<='z')) &&
            path[1]==':' && (path[2]=='/' || path[2]=='\\')) ||
           (path[0]=='/' && path[1]=='/') || (path[0]=='\\' && path[1]=='\\');
#else
    return path[0]=='/';
#endif
}
static const pxa_scoped_fs_mount_t *mount_for(pxa_scoped_fs_t *fs,uint64_t epoch) {
    uint16_t i;
    if (!epoch) return NULL;
    for (i=0;i<fs->config.mount_count;++i)
        if (fs->config.mounts[i].mount_epoch==epoch) return &fs->config.mounts[i];
    return NULL;
}
static pxa_status_t ready(pxa_scoped_fs_t *fs,uint64_t epoch,
    pxa_volume_info_t *info) {
    pxa_status_t s = pxa_volume_get(fs->config.volumes,epoch,info);
    if (s!=PXA_STATUS_OK || info->state!=PXA_VOLUME_READY || info->ambiguous)
        return PXA_STATUS_UNAVAILABLE;
    return info->capabilities & PXA_VOLUME_READ ? PXA_STATUS_OK : PXA_STATUS_DENIED;
}
static pxa_status_t check_entry(pxa_scoped_fs_t *fs,scoped_entry_t *e) {
    pxa_volume_info_t info;
    const pxa_scoped_fs_grant_t *g;
    if (!e || e<fs->entries || e>=fs->entries+fs->config.max_open_resources ||
        !e->occupied) return PXA_STATUS_NOT_FOUND;
    if(e->grant_index!=UINT16_MAX) {
        if(e->grant_index>=fs->config.grant_count)return PXA_STATUS_DENIED;
        g=&fs->config.grants[e->grant_index];
        if (!g->active || g->revision!=e->grant_revision) return PXA_STATUS_DENIED;
    }
    return ready(fs,e->epoch,&info);
}
static scoped_entry_t *allocate_entry(pxa_scoped_fs_t *fs) {
    uint16_t i;
    for (i=0;i<fs->config.max_open_resources;++i) if (!fs->entries[i].occupied) {
        scoped_entry_t *e=&fs->entries[i];
        memset(e,0,sizeof(*e)); e->fd=-1; e->occupied=1; return e;
    }
    return NULL;
}
static void close_entry(void *context,void *resource,uint8_t kind) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=resource;
    (void)kind;
    if (!e || e<fs->entries || e>=fs->entries+fs->config.max_open_resources ||
        !e->occupied) return;
    if (e->directory) closedir(e->directory);
    else if (e->fd>=0) close(e->fd);
    if (e->stage) {
        staged_file_t *w=e->stage;
#ifdef ESP_PLATFORM
        pxa_volume_info_t info;
        if (w->owned && ready(fs,e->epoch,&info)==PXA_STATUS_OK) unlink(w->temp_path);
        free(w->target);
        free(w->temp_path);
#else
        if (w->owned) unlinkat(w->parent,w->temp,0);
        if (w->parent>=0) close(w->parent);
#endif
        free(w);
    }
    memset(e,0,sizeof(*e));
}
#if !defined(ESP_PLATFORM)
static pxa_status_t open_below_fd(int parent,const char *path,int directory,
    int *fd,DIR **stream,struct stat *info) {
    char copy[PXA_SCOPED_FS_PATH_BYTES]; char *part,*next;
    struct stat root; int current=dup(parent);
    *fd=-1; *stream=NULL;
    if (current<0) return os_error();
    if (fstat(current,&root)!=0) { pxa_status_t s=os_error(); close(current); return s; }
    strcpy(copy,path); part=copy;
    while (*part) {
        int child,flags=O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK;
        next=strchr(part,'/'); if (next) *next=0;
        if (next || directory) flags|=O_DIRECTORY;
        child=openat(current,part,flags); close(current);
        if (child<0) return os_error();
        current=child;
        if (fstat(current,info)!=0) { pxa_status_t s=os_error(); close(current); return s; }
        if (info->st_dev!=root.st_dev) { close(current); return PXA_STATUS_DENIED; }
        if (!next) break;
        part=next+1;
    }
    if (fstat(current,info)!=0) { pxa_status_t s=os_error(); close(current); return s; }
    if ((directory && !S_ISDIR(info->st_mode)) ||
        (!directory && (!S_ISREG(info->st_mode) || info->st_nlink!=1))) {
        close(current); return PXA_STATUS_DENIED;
    }
    if (directory) {
        *stream=fdopendir(current);
        if (!*stream) { pxa_status_t s=os_error(); close(current); return s; }
    } else *fd=current;
    return PXA_STATUS_OK;
}
#endif
static int path_prefix(const char *prefix,const char *path) {
    size_t i=0;
    for(;prefix[i];++i) {
        unsigned char a=(unsigned char)prefix[i],b=(unsigned char)path[i];
        if(a>='A' && a<='Z')a+='a'-'A';
        if(b>='A' && b<='Z')b+='a'-'A';
        if(a!=b)return 0;
    }
    return !path[i] || path[i]=='/';
}
static int location_allowed(pxa_scoped_fs_t *fs,const pxa_scoped_fs_mount_t *mount,
    const char *relative) {
    size_t root_size=strlen(mount->host_path);
    for(uint16_t i=0;i<fs->config.protected_path_count;++i)
        if(path_prefix(fs->config.protected_paths[i],relative))return 0;
    for(uint16_t i=0;i<fs->config.mount_count;++i) {
        const pxa_scoped_fs_mount_t *nested=&fs->config.mounts[i];
        if(!nested->mount_epoch || nested->mount_epoch==mount->mount_epoch)continue;
        if(path_prefix(mount->host_path,nested->host_path) &&
            nested->host_path[root_size]=='/' &&
            path_prefix(nested->host_path+root_size+1,relative))return 0;
    }
    return 1;
}
/* A tilde is legal in an LFN. Reject generated 8.3 aliases by requiring
 * every tilde-bearing segment to exist in the parent's actual enumeration.
 * This cold check never runs for normal paths or reads through an open file. */
static int same_fat_name(const char *actual,const char *requested,size_t size) {
    if(strlen(actual)!=size)return 0;
    for(size_t i=0;i<size;++i) {
        unsigned char a=(unsigned char)actual[i],b=(unsigned char)requested[i];
        if(a>='A' && a<='Z')a+='a'-'A';
        if(b>='A' && b<='Z')b+='a'-'A';
        if(a!=b)return 0;
    }
    return 1;
}
static pxa_status_t literal_fat_path(pxa_scoped_fs_t *fs,
    const pxa_scoped_fs_mount_t *mount,const char *path) {
    char *full=fs->native_path;size_t used=strlen(mount->host_path);
    if(used>=sizeof(fs->native_path))return PXA_STATUS_LIMIT_EXCEEDED;
    memcpy(full,mount->host_path,used+1);
    for(const char *part=path;*part;) {
        size_t size=strcspn(part,"/");
        if(memchr(part,'~',size)) {
            DIR *parent=opendir(full);struct dirent *entry;int found=0,error=0;
            if(!parent)return os_error();
            for(;;) {
                errno=0;entry=readdir(parent);
                if(!entry){error=errno;break;}
                if(same_fat_name(entry->d_name,part,size)){found=1;break;}
            }
            closedir(parent);
            if(error){errno=error;return os_error();}
            if(!found)return PXA_STATUS_DENIED;
        }
        if(size>=sizeof(fs->native_path)-used-1)return PXA_STATUS_LIMIT_EXCEEDED;
        full[used++]='/';memcpy(full+used,part,size);used+=size;full[used]=0;
        part+=size;if(*part)++part;
    }
    return PXA_STATUS_OK;
}
/* FatFs only renames to an unused name. Keep the old leaf under its own
 * name in a Host-reserved sibling directory until the new name is visible.
 * Reopening the directory after an interrupted commit restores any missing
 * destination. Normal enumeration checks the directory once, never per row. */
#define RESTORE_DIR ".pxa-restore"
static char *child_path(const char *parent,const char *leaf) {
    size_t n=strlen(parent), k=strlen(leaf);
    char *path=malloc(n+k+2);
    if (path) {
        memcpy(path,parent,n); path[n]='/'; memcpy(path+n+1,leaf,k+1);
    }
    return path;
}
static pxa_status_t recover_fat_directory(pxa_scoped_fs_t *fs,const pxa_scoped_fs_mount_t *mount,
    const char *relative,const char *parent) {
    char *saved=child_path(parent,RESTORE_DIR);
    if (!saved) return PXA_STATUS_RESOURCE_LIMIT;
    DIR *dir=opendir(saved);
    if (!dir) {
        pxa_status_t status=errno==ENOENT ? PXA_STATUS_OK : os_error();
        free(saved); return status;
    }
    pxa_volume_info_t volume;
    pxa_status_t status=ready(fs,mount->mount_epoch,&volume);
    if (!status && (volume.capabilities&PXA_VOLUME_WRITE)) {
        for (;;) {
            errno=0;
            struct dirent *ent=readdir(dir);
            if (!ent) { if (errno) status=os_error(); break; }
            const char *leaf=ent->d_name;
            if (!pxa_fs_scoped_path_is_valid((pxa_bytes_t){(const uint8_t *)leaf,strlen(leaf)}))
                continue;
            char *sub=child_path(relative,leaf);
            char *old=child_path(saved,leaf), *target=child_path(parent,leaf);
            struct stat st;
            if (!old || !target || !sub) status=PXA_STATUS_RESOURCE_LIMIT;
            else if (location_allowed(fs,mount,sub+(!*relative)) && !stat(old,&st) && S_ISREG(st.st_mode)) {
                if (stat(target,&st)) {
                    if (errno!=ENOENT || rename(old,target)) status=os_error();
                } else if (S_ISREG(st.st_mode) && unlink(old)) status=os_error();
            }
            free(target); free(old); free(sub);
            if (status) break;
        }
    }
    closedir(dir);
    if (!status && (volume.capabilities&PXA_VOLUME_WRITE)) (void)rmdir(saved);
    free(saved);
    return status;
}
/* Open without directory descriptors on a registered link-free VFS. */
static pxa_status_t open_native(pxa_scoped_fs_t *fs,const pxa_scoped_fs_mount_t *m,const char *path,
    int directory,int *fd,DIR **stream,struct stat *info) {
    char *full=fs->native_path;
    int n;
    *fd=-1; *stream=NULL;
    if (!path_valid(path)) return PXA_STATUS_INVALID_ARGUMENT;
    if (!location_allowed(fs,m,path)) return PXA_STATUS_DENIED;
    if (m->native_fat) {
        if (strchr(path,'~')) {
            pxa_status_t status=literal_fat_path(fs,m,path);
            if(status!=PXA_STATUS_OK)return status;
        }
        n=snprintf(full,sizeof(fs->native_path),"%s%s%s",m->host_path,*path?"/":"",path);
        if (n<0 || (size_t)n>=sizeof(fs->native_path)) return PXA_STATUS_LIMIT_EXCEEDED;
        if (directory) {
            pxa_status_t recovered=recover_fat_directory(fs,m,path,full);
            if (recovered) return recovered;
        }
        if (stat(full,info)!=0) {
            if (directory || errno!=ENOENT) return os_error();
            /* A direct nested open can precede enumeration of its parent. */
            char *slash=strrchr(full,'/');
            const char *leaf=strrchr(path,'/');
            size_t length=leaf ? (size_t)(leaf-path) : 0;
            char *relative=malloc(length+1);
            if (!relative) return PXA_STATUS_RESOURCE_LIMIT;
            memcpy(relative,path,length); relative[length]=0;
            *slash=0;
            pxa_status_t recovered=recover_fat_directory(fs,m,relative,full);
            *slash='/'; free(relative);
            if (recovered) return recovered;
            if (stat(full,info)!=0) return os_error();
        }
        if (directory) {
            if (!S_ISDIR(info->st_mode)) return PXA_STATUS_INVALID_ARGUMENT;
            *stream=opendir(full);
            return *stream ? PXA_STATUS_OK : os_error();
        }
        if (!S_ISREG(info->st_mode)) return PXA_STATUS_DENIED;
        *fd=open(full,O_RDONLY);
        return *fd>=0 ? PXA_STATUS_OK : os_error();
    }
#if !defined(ESP_PLATFORM)
    {
        int current=open(m->host_path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        pxa_status_t s;
        if (current<0) return os_error();
        s=open_below_fd(current,path,directory,fd,stream,info);
        close(current); return s;
    }
#else
    return PXA_STATUS_UNSUPPORTED;
#endif
}
static pxa_status_t grant_location(pxa_scoped_fs_t *fs,
    const pxa_scoped_fs_grant_t *g,pxa_volume_info_t *info,
    const pxa_scoped_fs_mount_t **mount) {
    pxa_status_t s;
    if (!g->active || !g->revision || !path_valid(g->relative_path) ||
        !g->rights || (g->rights & ~31u)) return PXA_STATUS_DENIED;
    s=pxa_volume_find(fs->config.volumes,&g->volume_id,info);
    if (s!=PXA_STATUS_OK) return s==PXA_STATUS_BUSY ? PXA_STATUS_UNAVAILABLE : s;
    s=ready(fs,info->mount_epoch,info);
    if (s!=PXA_STATUS_OK) return s;
    if ((g->rights&(PXA_FS_RIGHT_WRITE|PXA_FS_RIGHT_CREATE|PXA_FS_RIGHT_REMOVE)) && !(info->capabilities&PXA_VOLUME_WRITE)) return PXA_STATUS_DENIED;
    *mount=mount_for(fs,info->mount_epoch);
    return *mount ? PXA_STATUS_OK : PXA_STATUS_UNAVAILABLE;
}
static pxa_status_t validate_grant(pxa_scoped_fs_t *fs,
    const pxa_scoped_fs_grant_t *grant) {
    pxa_volume_info_t info; const pxa_scoped_fs_mount_t *m;
    struct stat stat_info; DIR *dir; int fd;
    pxa_status_t s;
    if (!fs || fs->magic!=SCOPED_MAGIC || !grant) return PXA_STATUS_INVALID_ARGUMENT;
    s=grant_location(fs,grant,&info,&m);
    if (s!=PXA_STATUS_OK) return s;
    s=open_native(fs,m,grant->relative_path,1,&fd,&dir,&stat_info);
    if (s==PXA_STATUS_OK) closedir(dir);
    return s;
}
static pxa_status_t open_root(void *context,uint8_t kind,const uint8_t id[16],
    void **resource,uint32_t *rights) {
    pxa_scoped_fs_t *fs=context; uint16_t i;
    *resource=NULL; *rights=0;
    if (kind!=PXA_FS_ROOT_GRANT) return PXA_STATUS_UNSUPPORTED;
    for (i=0;i<fs->config.grant_count;++i) {
        const pxa_scoped_fs_grant_t *g=&fs->config.grants[i];
        pxa_volume_info_t info; const pxa_scoped_fs_mount_t *m;
        scoped_entry_t *e; struct stat st; pxa_status_t s;
        if (memcmp(g->id,id,16)!=0) continue;
        s=grant_location(fs,g,&info,&m); if (s!=PXA_STATUS_OK) return s;
        e=allocate_entry(fs); if (!e) return PXA_STATUS_RESOURCE_LIMIT;
        s=open_native(fs,m,g->relative_path,1,&e->fd,&e->directory,&st);
        if (s!=PXA_STATUS_OK) { close_entry(fs,e,0); return s; }
        e->kind=PXA_FS_KIND_DIRECTORY; e->epoch=info.mount_epoch;
        e->grant_index=i; e->grant_revision=g->revision;
        strcpy(e->relative,g->relative_path);
        *rights=g->rights; *resource=e; return PXA_STATUS_OK;
    }
    return PXA_STATUS_DENIED;
}

/* Stage one leaf in its authorized parent. Descriptor-based mounts pin the
 * parent, and native FAT operations recheck the original mount epoch. */
static pxa_status_t begin_staged(pxa_scoped_fs_t *fs, scoped_entry_t *parent,
    const pxa_scoped_fs_mount_t *mount, scoped_entry_t *e, pxa_bytes_t leaf,int replace) {
    const unsigned rights=PXA_FS_RIGHT_WRITE | (replace ? 0 : PXA_FS_RIGHT_CREATE);
    pxa_volume_info_t volume;
    if (parent->grant_index==UINT16_MAX ||
        (fs->config.grants[parent->grant_index].rights & rights)!=rights ||
        ready(fs,parent->epoch,&volume)!=PXA_STATUS_OK || !(volume.capabilities&PXA_VOLUME_WRITE))
        return PXA_STATUS_DENIED;
    if (memchr(leaf.data,'/',leaf.size)) return PXA_STATUS_INVALID_ARGUMENT;
    if (mount->native_fat) {
        if (replace && strchr(e->relative,'~')) {
            pxa_status_t status=literal_fat_path(fs,mount,e->relative);
            if (status) return status;
        }
        for (size_t i=0;i<leaf.size;++i)
            if (leaf.data[i]<32 || strchr("\"*?<>|",leaf.data[i])) return PXA_STATUS_INVALID_ARGUMENT;
    }
    staged_file_t *w=calloc(1,sizeof(*w));
    if (!w) return PXA_STATUS_RESOURCE_LIMIT;
    e->stage=w;
    w->replace=replace;
    e->epoch=parent->epoch;
    w->parent=-1;
    struct stat st;
#ifdef ESP_PLATFORM
#ifdef CONFIG_FATFS_VFS_RENAME_REPLACES_DESTINATION
    return PXA_STATUS_UNSUPPORTED;
#endif
    if (!mount->native_fat) return PXA_STATUS_UNSUPPORTED;
    size_t prefix=strlen(mount->host_path)+1;
    w->target=malloc(prefix+strlen(e->relative)+1);
    w->temp_path=malloc(prefix+strlen(parent->relative)+2+sizeof(w->temp));
    if (!w->target || !w->temp_path) return PXA_STATUS_RESOURCE_LIMIT;
    sprintf(w->target,"%s/%s",mount->host_path,e->relative);
    int exists=!stat(w->target,&st);
#else
    const char *name=strrchr(e->relative,'/');
    name=name?name+1:e->relative;
    w->parent=dup(dirfd(parent->directory));
    if (w->parent<0) return os_error();
    int exists=!fstatat(w->parent,name,&st,AT_SYMLINK_NOFOLLOW);
#endif
    if (!exists && errno!=ENOENT) return os_error();
    if (replace) {
        if (!exists) return PXA_STATUS_NOT_FOUND;
        if (!S_ISREG(st.st_mode)) return PXA_STATUS_DENIED;
#ifndef ESP_PLATFORM
        if (st.st_nlink!=1) return PXA_STATUS_DENIED;
#endif
        w->original=st;
    } else if (exists) return PXA_STATUS_BUSY;
    for (unsigned attempt=0;attempt<32;++attempt) {
        snprintf(w->temp, sizeof(w->temp), ".pxa-stage-%08" PRIx32, ++fs->next_stage);
#ifdef ESP_PLATFORM
        sprintf(w->temp_path,"%s/%s%s%s",mount->host_path,parent->relative,*parent->relative?"/":"",w->temp);
        e->fd=open(w->temp_path,O_WRONLY|O_CREAT|O_EXCL,0600);
#else
        e->fd=openat(w->parent,w->temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
#endif
        if (e->fd>=0) { w->owned=1; return PXA_STATUS_OK; }
        if (errno!=EEXIST) return os_error();
    }
    return PXA_STATUS_BUSY;
}
static pxa_status_t write_file(void *context,void *resource,const uint8_t *input,size_t size,size_t *written) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=resource;
    pxa_status_t status=check_entry(fs,e);
    *written=0;
    if (status) return status;
    if (!e->stage || e->fd<0) return PXA_STATUS_DENIED;
    ssize_t n;
    if (size > PXA_FS_READ_AT_MAX_BYTES) size = PXA_FS_READ_AT_MAX_BYTES;
    do { n=write(e->fd,input,size); } while (n<0 && errno==EINTR);
    if (n<0) return os_error();
    *written=(size_t)n;
    e->stage->written+=(size_t)n;
    return PXA_STATUS_OK;
}
static int same_original(const struct stat *old,const struct stat *current) {
    if (!S_ISREG(current->st_mode) || old->st_dev!=current->st_dev || old->st_ino!=current->st_ino ||
        old->st_size!=current->st_size || old->st_mtime!=current->st_mtime)
        return 0;
#if (defined(__linux__) && !defined(ESP_PLATFORM)) || defined(_WIN32)
    return current->st_nlink==1 && old->st_ctim.tv_sec==current->st_ctim.tv_sec &&
        old->st_ctim.tv_nsec==current->st_ctim.tv_nsec;
#elif defined(__APPLE__)
    return current->st_nlink==1 && old->st_ctimespec.tv_sec==current->st_ctimespec.tv_sec &&
        old->st_ctimespec.tv_nsec==current->st_ctimespec.tv_nsec;
#else
    return old->st_ctime==current->st_ctime;
#endif
}
#ifdef ESP_PLATFORM
static pxa_status_t replace_fat(staged_file_t *w) {
    char *slash=strrchr(w->target,'/');
    *slash=0;
    char *dir=child_path(w->target,RESTORE_DIR);
    *slash='/';
    if (!dir) return PXA_STATUS_RESOURCE_LIMIT;
    char *old=child_path(dir,slash+1);
    pxa_status_t status=PXA_STATUS_OK;
    if (!old) status=PXA_STATUS_RESOURCE_LIMIT;
    else if (mkdir(dir,0700) && errno!=EEXIST) status=os_error();
    else if (rename(w->target,old)) status=os_error();
    else if (rename(w->temp_path,w->target)) {
        status=os_error();
        /* If media disappeared, recovery resumes when this directory reopens. */
        (void)rename(old,w->target);
    } else (void)unlink(old);
    (void)rmdir(dir);
    free(old); free(dir);
    return status;
}
#endif
static pxa_status_t publish(void *context,void *resource,uint64_t expected) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=resource;
    pxa_status_t status=check_entry(fs,e);
    if (status) return status;
    staged_file_t *w=e->stage;
    if (!w || e->fd<0 || !w->owned) return PXA_STATUS_BAD_STATE;
    if (w->written!=expected) return PXA_STATUS_INVALID_ARGUMENT;
    int fd=e->fd;
    e->fd=-1;
    if (close(fd)) return os_error();
#ifdef ESP_PLATFORM
    if (w->replace) {
        struct stat current;
        if (stat(w->target,&current)) return os_error();
        if (!same_original(&w->original,&current)) return PXA_STATUS_BUSY;
        status=replace_fat(w);
        if (status) return status;
    } else if (rename(w->temp_path,w->target)) return os_error();
#else
    const char *name=strrchr(e->relative,'/');
    name=name?name+1:e->relative;
    if (w->replace) {
        struct stat current;
        if (fstatat(w->parent,name,&current,AT_SYMLINK_NOFOLLOW)) return os_error();
        if (!same_original(&w->original,&current)) return PXA_STATUS_BUSY;
        if (renameat(w->parent,w->temp,w->parent,name)) return os_error();
        w->owned=0;
        return PXA_STATUS_OK;
    }
#if defined(_WIN32)
    if (pxa_win_rename_noreplace(w->parent,w->temp,w->parent,name)) return os_error();
#elif defined(__linux__)
    if (syscall(SYS_renameat2,w->parent,w->temp,w->parent,name,1u)) return os_error();
#elif defined(__APPLE__)
    if (renameatx_np(w->parent,w->temp,w->parent,name,RENAME_EXCL)) return os_error();
#else
    return PXA_STATUS_UNSUPPORTED;
#endif
#endif
    w->owned=0;
    return PXA_STATUS_OK;
}

static pxa_status_t open_at(void *context,void *directory,pxa_bytes_t path,
    uint32_t flags,void **resource,pxa_fs_entry_t *info,uint64_t *features) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *parent=directory,*e;
    const pxa_scoped_fs_mount_t *m; struct stat st; int n;
    pxa_status_t s=check_entry(fs,parent);
    *resource=NULL; *features=0;
    if (s!=PXA_STATUS_OK) return s;
    if (parent->kind!=PXA_FS_KIND_DIRECTORY ||
        !pxa_fs_scoped_path_is_valid(path)) return PXA_STATUS_INVALID_ARGUMENT;
    int staged=flags==PXA_FS_OPEN_STAGED || flags==PXA_FS_OPEN_STAGED_REPLACE;
    if (!staged && flags!=PXA_FS_OPEN_READ && flags!=(PXA_FS_OPEN_READ|PXA_FS_OPEN_DIRECTORY))
        return PXA_STATUS_DENIED;
    if (!staged && parent->grant_index!=UINT16_MAX && !(fs->config.grants[parent->grant_index].rights & PXA_FS_RIGHT_READ))
        return PXA_STATUS_DENIED;
    m=mount_for(fs,parent->epoch); if (!m) return PXA_STATUS_UNAVAILABLE;
    e=allocate_entry(fs); if (!e) return PXA_STATUS_RESOURCE_LIMIT;
    n=snprintf(e->relative,sizeof(e->relative),"%s%s%.*s",parent->relative,
        *parent->relative?"/":"",(int)path.size,(const char *)path.data);
    if (n<0 || (size_t)n>=sizeof(e->relative)) {
        close_entry(fs,e,0); return PXA_STATUS_LIMIT_EXCEEDED;
    }
    if (!location_allowed(fs,m,e->relative)) {close_entry(fs,e,0);return PXA_STATUS_DENIED;}
    e->kind=flags & PXA_FS_OPEN_DIRECTORY ? PXA_FS_KIND_DIRECTORY : PXA_FS_KIND_REGULAR;
    if (staged) {
        memset(&st,0,sizeof(st));
        s=begin_staged(fs,parent,m,e,path,flags==PXA_FS_OPEN_STAGED_REPLACE);
    } else
#if !defined(ESP_PLATFORM)
    if (!m->native_fat) {
        char relative[PXA_SCOPED_FS_PATH_BYTES];
        if (path.size>=sizeof(relative)) { close_entry(fs,e,0); return PXA_STATUS_LIMIT_EXCEEDED; }
        memcpy(relative,path.data,path.size); relative[path.size]=0;
        s=open_below_fd(dirfd(parent->directory),relative,
            e->kind==PXA_FS_KIND_DIRECTORY,&e->fd,&e->directory,&st);
    } else
#endif
    s=open_native(fs,m,e->relative,e->kind==PXA_FS_KIND_DIRECTORY,
        &e->fd,&e->directory,&st);
    if (s!=PXA_STATUS_OK) { close_entry(fs,e,0); return s; }
    e->epoch=parent->epoch; e->grant_index=parent->grant_index;
    e->grant_revision=parent->grant_revision;
    memset(info,0,sizeof(*info)); info->kind=e->kind;
    info->size=e->kind==PXA_FS_KIND_REGULAR ? (uint64_t)st.st_size : 0;
    if(e->kind==PXA_FS_KIND_REGULAR && !e->stage) *features=PXA_FS_FILE_FEATURE_READ_AT;
    *resource=e; return PXA_STATUS_OK;
}
static pxa_status_t read_file(void *context,void *resource,uint8_t *out,
    size_t capacity,size_t *size) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=resource; ssize_t n;
    pxa_status_t s=check_entry(fs,e); *size=0;
    if (s!=PXA_STATUS_OK) return s;
    if (e->stage) return PXA_STATUS_DENIED;
    if (e->kind!=PXA_FS_KIND_REGULAR) return PXA_STATUS_INVALID_ARGUMENT;
    if (!capacity) return PXA_STATUS_INVALID_ARGUMENT;
    do { n=read(e->fd,out,capacity>PXA_FS_READ_AT_MAX_BYTES ? PXA_FS_READ_AT_MAX_BYTES : capacity); }
    while (n<0 && errno==EINTR);
    if (n<0) return os_error();
    *size=(size_t)n; return PXA_STATUS_OK;
}
static pxa_status_t read_at_file(void *context,void *resource,uint64_t offset,
    uint8_t *out,size_t capacity,size_t *size) {
    pxa_scoped_fs_t *fs=context;scoped_entry_t *e=resource;struct stat st;ssize_t n;
    pxa_status_t s=check_entry(fs,e);*size=0;
    if(s!=PXA_STATUS_OK)return s;
    if(e->stage)return PXA_STATUS_DENIED;
    if(e->kind!=PXA_FS_KIND_REGULAR || !out || !capacity ||
        capacity>PXA_FS_READ_AT_MAX_BYTES) return PXA_STATUS_INVALID_ARGUMENT;
    if(fstat(e->fd,&st)) return os_error();
    if(st.st_size<0)return PXA_STATUS_IO_ERROR;
    if(offset>=(uint64_t)st.st_size)return PXA_STATUS_OK;
    if((uint64_t)(off_t)offset!=offset)return PXA_STATUS_LIMIT_EXCEEDED;
    do {n=pread(e->fd,out,capacity,(off_t)offset);}while(n<0 && errno==EINTR);
    if(n<0)return os_error();
    *size=(size_t)n;return PXA_STATUS_OK;
}
static pxa_status_t seek_file(void *context,void *resource,int64_t offset,
    uint8_t origin,uint64_t *position) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=resource; off_t n;
    pxa_status_t s=check_entry(fs,e);
    if (s!=PXA_STATUS_OK) return s;
    if (e->stage) return PXA_STATUS_DENIED;
    if (e->kind!=PXA_FS_KIND_REGULAR || origin>2) return PXA_STATUS_INVALID_ARGUMENT;
    if ((int64_t)(off_t)offset!=offset) return PXA_STATUS_LIMIT_EXCEEDED;
    n=lseek(e->fd,(off_t)offset,origin==0?SEEK_SET:origin==1?SEEK_CUR:SEEK_END);
    if (n<0) return os_error();
    *position=(uint64_t)n; return PXA_STATUS_OK;
}
static pxa_status_t stat_at(void *context,void *directory,pxa_bytes_t path,
    pxa_fs_entry_t *info) {
    void *resource=NULL; uint64_t features=0;
    pxa_status_t s=open_at(context,directory,path,PXA_FS_OPEN_READ,&resource,info,&features);
    if (s==PXA_STATUS_DENIED || s==PXA_STATUS_INVALID_ARGUMENT)
        s=open_at(context,directory,path,PXA_FS_OPEN_READ|PXA_FS_OPEN_DIRECTORY,
            &resource,info,&features);
    if (s==PXA_STATUS_OK) close_entry(context,resource,info->kind);
    return s;
}
/* Resolve a leaf under a live directory grant. Never move an ancestor of a
 * protected location or a nested mount through a less restricted grant. */
typedef struct {
    char relative[PXA_SCOPED_FS_PATH_BYTES];
#ifdef ESP_PLATFORM
    char native[2*PXA_SCOPED_FS_PATH_BYTES+2];
#endif
    const char *name;
} mutation_path_t;

static pxa_status_t mutation_path(pxa_scoped_fs_t *fs,scoped_entry_t *e,pxa_bytes_t leaf,
    uint32_t rights,mutation_path_t *out,int exists) {
    pxa_status_t status=check_entry(fs,e);
    if (status) return status;
    if (e->kind!=PXA_FS_KIND_DIRECTORY || !e->directory ||
        !pxa_fs_scoped_path_is_valid(leaf) || memchr(leaf.data,'/',leaf.size))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (e->grant_index==UINT16_MAX || (fs->config.grants[e->grant_index].rights&rights)!=rights)
        return PXA_STATUS_DENIED;
    pxa_volume_info_t volume;
    status=ready(fs,e->epoch,&volume);
    if (status) return status;
    if ((rights&PXA_FS_RIGHT_WRITE) && !(volume.capabilities&PXA_VOLUME_WRITE))
        return PXA_STATUS_DENIED;
    const pxa_scoped_fs_mount_t *m=mount_for(fs,e->epoch);
    if (!m) return PXA_STATUS_UNAVAILABLE;
    int n=snprintf(out->relative,sizeof(out->relative),"%s%s%.*s",e->relative,
        *e->relative?"/":"",(int)leaf.size,(const char *)leaf.data);
    if (n<0 || (size_t)n>=sizeof(out->relative)) return PXA_STATUS_LIMIT_EXCEEDED;
    out->name=out->relative+n-leaf.size;
    if (!location_allowed(fs,m,out->relative)) return PXA_STATUS_DENIED;
    for (uint16_t i=0;i<fs->config.protected_path_count;i++)
        if (path_prefix(out->relative,fs->config.protected_paths[i])) return PXA_STATUS_DENIED;
    size_t root=strlen(m->host_path);
    for (uint16_t i=0;i<fs->config.mount_count;i++) {
        const pxa_scoped_fs_mount_t *other=&fs->config.mounts[i];
        if (other->mount_epoch && other->mount_epoch!=e->epoch &&
            path_prefix(m->host_path,other->host_path) && other->host_path[root]=='/' &&
            path_prefix(out->relative,other->host_path+root+1)) return PXA_STATUS_DENIED;
    }
    if (m->native_fat) {
        if (exists && strchr(out->relative,'~')) {
            status=literal_fat_path(fs,m,out->relative);
            if (status) return status;
        }
        for (size_t i=0;i<leaf.size;i++)
            if (leaf.data[i]<32 || strchr("\"*?<>|",leaf.data[i])) return PXA_STATUS_INVALID_ARGUMENT;
    }
#ifdef ESP_PLATFORM
    if (!m->native_fat) return PXA_STATUS_UNSUPPORTED;
    n=snprintf(out->native,sizeof(out->native),"%s/%s",m->host_path,out->relative);
    if (n<0 || (size_t)n>=sizeof(out->native)) return PXA_STATUS_LIMIT_EXCEEDED;
#endif
    return PXA_STATUS_OK;
}
static pxa_status_t perform_mutation(pxa_scoped_fs_t *fs,uint16_t op,scoped_entry_t *src,
    pxa_bytes_t leaf,scoped_entry_t *dst,pxa_bytes_t target,mutation_path_t *a) {
    const uint32_t create=PXA_FS_RIGHT_WRITE|PXA_FS_RIGHT_CREATE;
    uint32_t rights=op==PXA_FS_CHECK_COPY_AT?PXA_FS_RIGHT_READ:
        op==PXA_FS_MKDIR_AT?create:PXA_FS_RIGHT_WRITE|PXA_FS_RIGHT_REMOVE;
    pxa_status_t status=mutation_path(fs,src,leaf,rights,a,op!=PXA_FS_MKDIR_AT);
    if (status) return status;
    struct stat st;
#ifdef ESP_PLATFORM
    if (op==PXA_FS_MKDIR_AT) return mkdir(a->native,0700)?os_error():PXA_STATUS_OK;
    if (stat(a->native,&st)) return os_error();
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return PXA_STATUS_DENIED;
    if (op==PXA_FS_REMOVE_AT)
        return (S_ISDIR(st.st_mode)?rmdir(a->native):unlink(a->native))?os_error():PXA_STATUS_OK;
#else
    int fd=dirfd(src->directory);
    if (op==PXA_FS_MKDIR_AT) return mkdirat(fd,a->name,0700)?os_error():PXA_STATUS_OK;
    if (fstatat(fd,a->name,&st,AT_SYMLINK_NOFOLLOW)) return os_error();
    if (!S_ISDIR(st.st_mode) && (!S_ISREG(st.st_mode) || st.st_nlink!=1)) return PXA_STATUS_DENIED;
    if (op==PXA_FS_REMOVE_AT)
        return unlinkat(fd,a->name,S_ISDIR(st.st_mode)?AT_REMOVEDIR:0)?os_error():PXA_STATUS_OK;
#endif
    mutation_path_t *b=a+1;
    status=mutation_path(fs,dst,target,create,b,0);
    if (status) return status;
    if (src->epoch==dst->epoch && S_ISDIR(st.st_mode) && path_prefix(a->relative,b->relative))
        return PXA_STATUS_INVALID_ARGUMENT;
#ifdef ESP_PLATFORM
    if (!stat(b->native,&st)) return PXA_STATUS_BUSY;
#else
    int dest=dirfd(dst->directory);
    if (!fstatat(dest,b->name,&st,AT_SYMLINK_NOFOLLOW)) return PXA_STATUS_BUSY;
#endif
    if (errno!=ENOENT) return os_error();
    if (op==PXA_FS_CHECK_COPY_AT) return PXA_STATUS_OK;
    if (src->epoch!=dst->epoch) return PXA_STATUS_UNSUPPORTED;
#if defined(ESP_PLATFORM)
#ifdef CONFIG_FATFS_VFS_RENAME_REPLACES_DESTINATION
    return PXA_STATUS_UNSUPPORTED;
#else
    if (rename(a->native,b->native)) return os_error();
#endif
#elif defined(_WIN32)
    if (pxa_win_rename_noreplace(fd,a->name,dest,b->name)) return os_error();
#elif defined(__linux__)
    if (syscall(SYS_renameat2,fd,a->name,dest,b->name,1u)) return os_error();
#elif defined(__APPLE__)
    if (renameatx_np(fd,a->name,dest,b->name,RENAME_EXCL)) return os_error();
#else
    return PXA_STATUS_UNSUPPORTED;
#endif
    return PXA_STATUS_OK;
}
static pxa_status_t mutate_at(void *context,uint16_t op,void *src,pxa_bytes_t leaf,
                              void *dst,pxa_bytes_t target) {
    if (op<PXA_FS_MKDIR_AT || op>PXA_FS_CHECK_COPY_AT) return PXA_STATUS_INVALID_ARGUMENT;
    mutation_path_t *paths=malloc(sizeof(*paths)*(op>=PXA_FS_RENAME_AT?2:1));
    if (!paths) return PXA_STATUS_RESOURCE_LIMIT;
    pxa_status_t status=perform_mutation(context,op,src,leaf,dst,target,paths);
    free(paths);
    return status;
}

static pxa_status_t query_root(void *context,void *directory,pxa_fs_root_info_t *out) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=directory;
    const pxa_scoped_fs_grant_t *g; pxa_volume_info_t v;
    pxa_status_t s=check_entry(fs,e);
    if (s!=PXA_STATUS_OK && s!=PXA_STATUS_UNAVAILABLE) return s;
    if (e->kind!=PXA_FS_KIND_DIRECTORY) return PXA_STATUS_INVALID_ARGUMENT;
    memset(out,0,sizeof(*out));
    if(e->grant_index!=UINT16_MAX) {
        g=&fs->config.grants[e->grant_index];out->volume_id=g->volume_id;out->rights=g->rights;
    } else out->rights=PXA_FS_RIGHT_READ|PXA_FS_RIGHT_ENUMERATE;
    out->mount_epoch=e->epoch;
    out->max_path_bytes=PXA_SCOPED_FS_PATH_BYTES-1;
    out->max_segment_bytes=PXA_SCOPED_FS_PATH_BYTES-1;
    out->capabilities=PXA_FS_FILE_FEATURE_READ_AT;
#if defined(__linux__) || defined(_WIN32) || defined(__APPLE__) || (defined(ESP_PLATFORM) && !defined(CONFIG_FATFS_VFS_RENAME_REPLACES_DESTINATION))
    if ((out->rights&31u)==31u) out->capabilities |= PXA_FS_ROOT_CAP_MUTATE;
    if (out->rights & PXA_FS_RIGHT_WRITE) out->capabilities |= PXA_FS_ROOT_CAP_STAGED_REPLACE;
    const uint32_t create_rights = PXA_FS_RIGHT_WRITE | PXA_FS_RIGHT_CREATE;
    if ((out->rights & create_rights) == create_rights) out->capabilities |= PXA_FS_ROOT_CAP_STAGED_CREATE;
#endif
    out->max_read_at_bytes=PXA_FS_READ_AT_MAX_BYTES;
    if (pxa_volume_get(fs->config.volumes,e->epoch,&v)==PXA_STATUS_OK) {
        out->volume_id=v.id;
        out->naming=v.capabilities & PXA_VOLUME_CASE_INSENSITIVE ?
            PXA_FS_NAMING_CASE_INSENSITIVE : PXA_FS_NAMING_BYTE_EXACT;
        out->state=v.ambiguous ? PXA_VOLUME_FAILED : v.state;
        out->space_known=v.space_known; out->total_bytes=v.total_bytes;
        out->free_bytes=v.free_bytes;
    }
    return PXA_STATUS_OK;
}
static pxa_status_t read_directory(void *context,void *resource,
    pxa_fs_entry_t *info,uint8_t *end) {
    pxa_scoped_fs_t *fs=context; scoped_entry_t *e=resource;
    pxa_status_t s=check_entry(fs,e); struct dirent *item;
    const pxa_scoped_fs_mount_t *m; unsigned scanned=0;
    *end=0;
    if (s!=PXA_STATUS_OK) return s;
    if (e->kind!=PXA_FS_KIND_DIRECTORY) return PXA_STATUS_INVALID_ARGUMENT;
    if (e->grant_index!=UINT16_MAX && !(fs->config.grants[e->grant_index].rights & PXA_FS_RIGHT_ENUMERATE))
        return PXA_STATUS_DENIED;
    m=mount_for(fs,e->epoch); if (!m) return PXA_STATUS_UNAVAILABLE;
    while (scanned++<256) {
        size_t n; struct stat st;
        char *relative=fs->native_path;int length;
        errno=0; item=readdir(e->directory);
        if (!item) {
            if (errno) return os_error();
            *end=1; return PXA_STATUS_OK;
        }
        n=strlen(item->d_name);
        if (!pxa_fs_scoped_path_is_valid((pxa_bytes_t){(const uint8_t *)item->d_name,n}))
            continue;
        length=snprintf(relative,PXA_SCOPED_FS_PATH_BYTES,"%s%s%s",e->relative,*e->relative?"/":"",item->d_name);
        if(length<0 || (size_t)length>=PXA_SCOPED_FS_PATH_BYTES)return PXA_STATUS_LIMIT_EXCEEDED;
        if(!location_allowed(fs,m,relative))continue;
        if (m->native_fat) {
            size_t prefix=strlen(m->host_path),bytes=(size_t)length;
            if (prefix>=sizeof(fs->native_path)-bytes-1) return PXA_STATUS_LIMIT_EXCEEDED;
            /* Reuse owner-serialized workspace, including overlap-safe prefix
             * insertion. Long names must not inflate the ESP task's stack. */
            memmove(relative+prefix+1,relative,bytes+1);
            memcpy(relative,m->host_path,prefix);relative[prefix]='/';
            if (stat(relative,&st)!=0) return os_error();
        } else {
#if !defined(ESP_PLATFORM)
            if (fstatat(dirfd(e->directory),item->d_name,&st,AT_SYMLINK_NOFOLLOW)!=0)
                return os_error();
            if (S_ISREG(st.st_mode) && st.st_nlink!=1) continue;
#else
            return PXA_STATUS_UNSUPPORTED;
#endif
        }
        if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) continue;
        /* readdir storage belongs to this DIR until its next enumeration.
         * The service serializes it before advancing this same directory. */
        info->name=(pxa_bytes_t){(const uint8_t *)item->d_name,n};
        info->kind=S_ISDIR(st.st_mode)?PXA_FS_KIND_DIRECTORY:PXA_FS_KIND_REGULAR;
        info->size=S_ISREG(st.st_mode)?(uint64_t)st.st_size:0;
        return PXA_STATUS_OK;
    }
    return PXA_STATUS_LIMIT_EXCEEDED;
}
static void enter_inventory(pxa_scoped_fs_t *fs) {
    if(fs->config.enter_inventory)fs->config.enter_inventory(fs->config.inventory_context);
}
static void leave_inventory(pxa_scoped_fs_t *fs) {
    if(fs->config.leave_inventory)fs->config.leave_inventory(fs->config.inventory_context);
}
pxa_status_t pxa_scoped_fs_file_location(pxa_scoped_fs_t *fs,void *resource,
    uint64_t *epoch,char *native,size_t capacity) {
    scoped_entry_t *e=resource;
    if (!fs || !e || !epoch || !native || !capacity) return PXA_STATUS_INVALID_ARGUMENT;
    enter_inventory(fs);
    pxa_status_t status=check_entry(fs,e);
    if (status==PXA_STATUS_OK) {
        const pxa_scoped_fs_mount_t *m=mount_for(fs,e->epoch);
        if (!m || e->stage || e->kind!=PXA_FS_KIND_REGULAR || e->grant_index==UINT16_MAX ||
            !location_allowed(fs,m,e->relative)) status=PXA_STATUS_DENIED;
        else {
            int n=snprintf(native,capacity,"%s/%s",m->host_path,e->relative);
            if(n<0 || (size_t)n>=capacity) status=PXA_STATUS_LIMIT_EXCEEDED;
            else *epoch=e->epoch;
        }
    }
    leave_inventory(fs);
    return status;
}
pxa_status_t pxa_scoped_fs_open_trusted(pxa_scoped_fs_t *fs,uint64_t epoch,
    const char *relative,uint8_t kind,void **resource,pxa_fs_entry_t *info) {
    if(!fs || fs->magic!=SCOPED_MAGIC || !relative || !resource || !info ||
        (kind!=PXA_FS_KIND_REGULAR && kind!=PXA_FS_KIND_DIRECTORY) ||
        (!*relative && kind!=PXA_FS_KIND_DIRECTORY) || !path_valid(relative))
        return PXA_STATUS_INVALID_ARGUMENT;
    *resource=NULL;memset(info,0,sizeof(*info));enter_inventory(fs);
    pxa_volume_info_t volume;pxa_status_t status=ready(fs,epoch,&volume);
    const pxa_scoped_fs_mount_t *mount=mount_for(fs,epoch);
    scoped_entry_t *entry=NULL;struct stat st;
    if(status==PXA_STATUS_OK && !mount)status=PXA_STATUS_UNAVAILABLE;
    if(status==PXA_STATUS_OK && !(entry=allocate_entry(fs)))status=PXA_STATUS_RESOURCE_LIMIT;
    if(status==PXA_STATUS_OK) {
        status=open_native(fs,mount,relative,kind==PXA_FS_KIND_DIRECTORY,&entry->fd,&entry->directory,&st);
        if(status==PXA_STATUS_OK) {
            entry->kind=kind;entry->epoch=epoch;entry->grant_index=UINT16_MAX;
            strcpy(entry->relative,relative);*resource=entry;
            info->kind=kind;info->size=kind==PXA_FS_KIND_REGULAR?(uint64_t)st.st_size:0;
        } else close_entry(fs,entry,0);
    }
    leave_inventory(fs);return status;
}
/* One guard covers validation and native I/O. A mount owner cannot free or
 * replace the selected mount between those steps. */
#define GUARDED_OPERATION(name, parameters, arguments) \
    static pxa_status_t guarded_##name parameters { \
        pxa_scoped_fs_t *fs=context;pxa_status_t status; \
        enter_inventory(fs);status=name arguments;leave_inventory(fs);return status; \
    }
GUARDED_OPERATION(open_root,(void *context,uint8_t kind,const uint8_t id[16],
    void **resource,uint32_t *rights),(context,kind,id,resource,rights))
GUARDED_OPERATION(open_at,(void *context,void *directory,pxa_bytes_t path,
    uint32_t flags,void **resource,pxa_fs_entry_t *info,uint64_t *features),
    (context,directory,path,flags,resource,info,features))
GUARDED_OPERATION(stat_at,(void *context,void *directory,pxa_bytes_t path,
    pxa_fs_entry_t *info),(context,directory,path,info))
GUARDED_OPERATION(mutate_at,(void *context,uint16_t op,void *src,pxa_bytes_t leaf,
    void *dst,pxa_bytes_t target),(context,op,src,leaf,dst,target))
GUARDED_OPERATION(query_root,(void *context,void *directory,pxa_fs_root_info_t *info),
    (context,directory,info))
GUARDED_OPERATION(read_file,(void *context,void *resource,uint8_t *output,
    size_t capacity,size_t *size),(context,resource,output,capacity,size))
GUARDED_OPERATION(write_file,(void *context,void *resource,const uint8_t *input,size_t size,size_t *written),
    (context,resource,input,size,written))
GUARDED_OPERATION(publish,(void *context,void *resource,uint64_t expected),(context,resource,expected))
GUARDED_OPERATION(read_at_file,(void *context,void *resource,uint64_t offset,
    uint8_t *output,size_t capacity,size_t *size),(context,resource,offset,output,capacity,size))
GUARDED_OPERATION(seek_file,(void *context,void *resource,int64_t offset,
    uint8_t origin,uint64_t *position),(context,resource,offset,origin,position))
GUARDED_OPERATION(read_directory,(void *context,void *resource,pxa_fs_entry_t *info,
    uint8_t *end),(context,resource,info,end))
#undef GUARDED_OPERATION
static void guarded_close_entry(void *context,void *resource,uint8_t kind) {
    pxa_scoped_fs_t *fs=context;
    enter_inventory(fs);close_entry(context,resource,kind);leave_inventory(fs);
}
pxa_status_t pxa_scoped_fs_validate_grant(pxa_scoped_fs_t *fs,
    const pxa_scoped_fs_grant_t *grant) {
    pxa_status_t status;
    if(!fs || fs->magic!=SCOPED_MAGIC || !grant)return PXA_STATUS_INVALID_ARGUMENT;
    enter_inventory(fs);status=validate_grant(fs,grant);leave_inventory(fs);return status;
}
size_t pxa_scoped_fs_workspace_size(const pxa_scoped_fs_config_t *c) {
    size_t entries;
    if (!c || c->struct_size<sizeof(*c) || !c->volumes || !c->mounts ||
        !c->grants || !c->grant_count || !c->max_open_resources ||
        (!!c->enter_inventory != !!c->leave_inventory) ||
        (c->protected_path_count && !c->protected_paths))
        return 0;
    entries=(size_t)c->max_open_resources*sizeof(scoped_entry_t);
    if (entries>SIZE_MAX-sizeof(pxa_scoped_fs_t)-SCOPED_ALIGN) return 0;
    return SCOPED_ALIGN-1+sizeof(pxa_scoped_fs_t)+entries;
}
pxa_status_t pxa_scoped_fs_init(void *workspace,size_t bytes,
    const pxa_scoped_fs_config_t *c,pxa_scoped_fs_t **out,pxa_fs_roots_backend_t *b) {
    size_t need=pxa_scoped_fs_workspace_size(c); pxa_scoped_fs_t *fs; uint16_t i;
    if (!out || !b) return PXA_STATUS_INVALID_ARGUMENT;
    *out=NULL; memset(b,0,sizeof(*b));
    if (!workspace || !need || bytes<need || (uintptr_t)workspace>UINTPTR_MAX-bytes)
        return PXA_STATUS_INVALID_ARGUMENT;
    for(i=0;i<c->protected_path_count;++i)
        if(!c->protected_paths[i] || !*c->protected_paths[i] ||
            strnlen(c->protected_paths[i],PXA_SCOPED_FS_PATH_BYTES)>=PXA_SCOPED_FS_PATH_BYTES)
            return PXA_STATUS_INVALID_ARGUMENT;
    for (i=0;i<c->mount_count;++i) {
        if (!c->mounts[i].mount_epoch && !c->mounts[i].host_path &&
            !c->mounts[i].native_fat) continue;
        if (!c->mounts[i].mount_epoch || !c->mounts[i].host_path ||
            !host_path_absolute(c->mounts[i].host_path) ||
            strnlen(c->mounts[i].host_path,PXA_SCOPED_FS_PATH_BYTES)>=PXA_SCOPED_FS_PATH_BYTES)
            return PXA_STATUS_INVALID_ARGUMENT;
    }
    fs=(pxa_scoped_fs_t *)(((uintptr_t)workspace+SCOPED_ALIGN-1)&~(uintptr_t)(SCOPED_ALIGN-1));
    memset(fs,0,sizeof(*fs)+(size_t)c->max_open_resources*sizeof(scoped_entry_t));
    fs->magic=SCOPED_MAGIC; fs->config=*c;
    b->struct_size=sizeof(*b); b->context=fs;
    b->files.struct_size=sizeof(b->files); b->files.context=fs;
    b->files.read=guarded_read_file; b->files.seek=guarded_seek_file;
    b->files.write=guarded_write_file; b->publish=guarded_publish;
    b->files.read_directory=guarded_read_directory; b->files.close=guarded_close_entry;
    b->open_root=guarded_open_root; b->open_at=guarded_open_at;
    b->mutate_at=guarded_mutate_at; b->stat_at=guarded_stat_at; b->query_root=guarded_query_root;
    b->read_at=guarded_read_at_file;
    *out=fs; return PXA_STATUS_OK;
}
void pxa_scoped_fs_deinit(pxa_scoped_fs_t *fs) {
    uint16_t i;
    if (!fs || fs->magic!=SCOPED_MAGIC) return;
    enter_inventory(fs);
    for (i=0;i<fs->config.max_open_resources;++i) close_entry(fs,&fs->entries[i],0);
    fs->magic=0;
    leave_inventory(fs);
}

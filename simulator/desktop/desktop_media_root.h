#ifndef PXSYS_DESKTOP_MEDIA_ROOT_H
#define PXSYS_DESKTOP_MEDIA_ROOT_H

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "pxa/posix/pxa_scoped_fs.h"
#include "pxa/openssl/pxa_openssl.h"
#ifdef PXA_FS_IMPORT_LVGL
#include "pxa/posix/pxa_import_destination.h"
#include "pxa/posix/pxa_file_browser.h"
#include "pxa/lvgl/pxa_lvgl_file_picker.h"
#endif

/* An app-scoped removable-media stand-in with user-selected directory grants. Keep private files on
 * their existing backend. The POSIX scoped adapter rejects links/traversal. */
typedef struct {
    pxa_fs_roots_backend_t api, base;
    pxa_scoped_fs_t *fs;
    pxa_scoped_fs_mount_t mount;
    pxa_scoped_fs_grant_t grants[7];
    void *volume_memory, *fs_memory;
    char *path;
    pxa_fs_service_t *service;
#ifdef PXA_FS_IMPORT_LVGL
    pxa_lvgl_file_picker_config_t picker_config;
    struct desktop_file_import *import;
    uint8_t import_input_release;
#endif
    char app_name[65];
} desktop_media_root_t;

static pxa_status_t desktop_media_open(void *context, uint8_t kind,
    const uint8_t id[16], void **directory, uint32_t *rights) {
    desktop_media_root_t *r = context;
    if(kind==PXA_FS_ROOT_GRANT && id[0]>=1 && id[0]<=4)
        return r->base.open_root(r->base.context,kind,id,directory,rights);
    if (kind != PXA_FS_ROOT_APP_MEDIA) return PXA_STATUS_UNSUPPORTED;
    return r->base.open_root(r->base.context, PXA_FS_ROOT_GRANT,
                            r->grants[0].id, directory, rights);
}
static pxa_status_t desktop_media_open_at(void *context, void *directory,
    pxa_bytes_t path, uint32_t flags, void **file, pxa_fs_entry_t *info,
    uint64_t *features) {
    desktop_media_root_t *r = context;
    return r->base.open_at(r->base.context, directory, path, flags,
                           file, info, features);
}
static pxa_status_t desktop_media_stat_at(void *context, void *directory,
    pxa_bytes_t path, pxa_fs_entry_t *info) {
    desktop_media_root_t *r = context;
    return r->base.stat_at(r->base.context, directory, path, info);
}
static pxa_status_t desktop_media_query(void *context, void *directory,
    pxa_fs_root_info_t *info) {
    desktop_media_root_t *r = context;
    return r->base.query_root(r->base.context, directory, info);
}
static pxa_status_t desktop_media_path(void *context,char *out,size_t capacity,size_t *size) {
    desktop_media_root_t *r=context;
    if(!r || !r->path || !out || !size)return PXA_STATUS_INVALID_ARGUMENT;
    size_t n=strlen(r->path);if(n>capacity || n>PXA_FS_DISPLAY_PATH_MAX)return PXA_STATUS_RESOURCE_LIMIT;
    memcpy(out,r->path,n);*size=n;return PXA_STATUS_OK;
}
#ifdef PXA_FS_IMPORT_LVGL
static pxa_status_t desktop_media_access(void *,pxa_component_t,pxa_request_token_t,pxa_bytes_t,uint32_t,uint8_t);
static pxa_status_t desktop_grant_path(desktop_media_root_t *,const char *,uint32_t,int,int,uint8_t[16]);
static void desktop_media_cancel_import(void *,pxa_component_t,pxa_request_token_t);
static void desktop_media_import_cleanup(desktop_media_root_t *);
static pxa_status_t desktop_media_request_import(void *,pxa_component_t,pxa_request_token_t,uint32_t,pxa_bytes_t,pxa_bytes_t);
#endif
static void desktop_media_deinit(desktop_media_root_t *r) {
#ifdef PXA_FS_IMPORT_LVGL
    desktop_media_import_cleanup(r);
#endif
    if (r->fs) pxa_scoped_fs_deinit(r->fs);
    free(r->fs_memory); free(r->volume_memory); free(r->path);
    memset(r, 0, sizeof(*r));
}
static int desktop_media_directory(const char *path) {
    struct stat s;
    return (mkdir(path, 0700) == 0 || errno == EEXIST) &&
           lstat(path, &s) == 0 && S_ISDIR(s.st_mode);
}
static int desktop_media_init(desktop_media_root_t *r, const char *state,
    const pxa_package_manifest_t *manifest,const char *locale) {
    static const char hex[] = "0123456789abcdef";
    static const uint8_t domain[] = "PXA-APPKEY-1";
    uint8_t input[sizeof(domain)-1 + 32 + 2 + 64], digest[32];
    const uint8_t *publisher = manifest->publisher_key_id;
    pxa_package_publisher_lineage_t lineage;
    pxa_volume_registry_t *volumes;
    pxa_volume_info_t volume = {0};
    pxa_scoped_fs_config_t config = {0};
    size_t n = sizeof(domain)-1, prefix;
    if (!state || !publisher || manifest->app_id.size > 64) return 0;
    if (manifest->publisher_lineage.size) {
        if (pxa_package_publisher_lineage_parse(manifest,
                                               &lineage) != PXA_STATUS_OK) return 0;
        publisher = lineage.root_key_id;
    }
    memcpy(input, domain, n); memcpy(input+n, publisher, 32); n += 32;
    input[n++] = (uint8_t)manifest->app_id.size;
    input[n++] = (uint8_t)(manifest->app_id.size >> 8);
    memcpy(input+n, manifest->app_id.data, manifest->app_id.size);
    if (pxa_openssl_sha256(input, n+manifest->app_id.size, digest)) return 0;
    r->path = malloc(strlen(state)+sizeof("/media/")+64);
    if (!r->path) return 0;
    sprintf(r->path, "%s/media", state);
    if (!desktop_media_directory(r->path)) return 0;
    prefix = strlen(r->path); r->path[prefix++] = '/';
    for (size_t i=0; i<32; ++i) {
        r->path[prefix+2*i] = hex[digest[i] >> 4];
        r->path[prefix+2*i+1] = hex[digest[i] & 15];
    }
    r->path[prefix+64] = 0;
    if (!desktop_media_directory(r->path)) return 0;
    r->volume_memory = malloc(pxa_volume_registry_workspace_size(1));
    if (!r->volume_memory || pxa_volume_registry_init(r->volume_memory,
        pxa_volume_registry_workspace_size(1), 1, 1, &volumes)) return 0;
    memcpy(volume.id.bytes, digest, sizeof(volume.id.bytes));
    volume.device_id = volume.id; volume.state = PXA_VOLUME_READY;
    volume.identity_strength = PXA_VOLUME_ID_MEDIA_BOUND;
    volume.capabilities = PXA_VOLUME_WRITE | PXA_VOLUME_READ | PXA_VOLUME_RANDOM_READ;
    strcpy(volume.name, "Simulator app media");
    if (pxa_volume_register(volumes, &volume, &r->mount.mount_epoch)) return 0;
    r->mount.host_path = r->path;
    r->grants[0].id[0] = 0x80; r->grants[0].volume_id = volume.id;
    r->grants[0].revision = 1; r->grants[0].rights = PXA_FS_RIGHT_READ | PXA_FS_RIGHT_ENUMERATE;
    r->grants[0].active = 1;
    config.struct_size = sizeof(config); config.volumes = volumes;
    config.mounts = &r->mount; config.mount_count = 1;
    config.grants = r->grants; config.grant_count = 7; config.max_open_resources = 16;
    r->fs_memory = malloc(pxa_scoped_fs_workspace_size(&config));
    if (!r->fs_memory || pxa_scoped_fs_init(r->fs_memory,
        pxa_scoped_fs_workspace_size(&config), &config, &r->fs, &r->base)) return 0;
    r->api = r->base; r->api.context = r;
    r->api.open_root = desktop_media_open;
    r->api.open_at = desktop_media_open_at;
    r->api.stat_at = desktop_media_stat_at;
    r->api.query_root = desktop_media_query;
    r->api.app_media_path=desktop_media_path;
#ifdef PXA_FS_IMPORT_LVGL
    uint8_t id[16];
    (void)desktop_grant_path(r,NULL,3,1,0,id);
    (void)desktop_grant_path(r,NULL,15,1,0,id);
    (void)desktop_grant_path(r,NULL,31,1,0,id);
    r->api.request_access=desktop_media_access;
    r->api.cancel_access=desktop_media_cancel_import;
    r->api.request_import=desktop_media_request_import;
    r->api.cancel_import=desktop_media_cancel_import;
#endif
    pxa_package_metadata_t metadata;
    pxa_bytes_t name=manifest->name.size?manifest->name:manifest->app_id;
    if(locale && pxa_package_metadata_resolve(manifest,
        (pxa_bytes_t){(const uint8_t *)locale,strlen(locale)},&metadata)==PXA_STATUS_OK && metadata.name.size)name=metadata.name;
    size_t length=name.size<sizeof(r->app_name)?name.size:sizeof(r->app_name)-1;
    while(length<name.size && length && (name.data[length]&0xc0)==0x80)--length;
    memcpy(r->app_name,name.data,length);r->app_name[length]=0;
    r->api.features = PXA_FS_FEATURE_APP_MEDIA_ROOT|PXA_FS_FEATURE_APP_MEDIA_PATH;
    if(r->api.request_import)r->api.features|=PXA_FS_FEATURE_FILE_IMPORT;
    fprintf(stderr, "PXA SIM app-media-root=%s\n", r->path);
    return 1;
}
#ifdef PXA_FS_IMPORT_LVGL
#include "desktop_file_import.h"
#endif
#endif

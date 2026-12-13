#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#include "simulator_defaults.h"
#include "pxa/image/codecs.h"

#include <errno.h>
#include <stdarg.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <limits.h>
#include <math.h>
#include "desktop_resources.h"
#include "host_extensions.h"

#include <SDL2/SDL.h>
#include <vorbis/vorbisfile.h>
#include <opus/opusfile.h>

#include "lvgl.h"
#include "pxa/activation.h"
#include "pxa/version.h"
#include "pxa/audio.h"
#include "pxa/audio_sound.h"
#include "pxa/audio_mixer.h"
#include "pxa/clock.h"
#include "pxa/posix/pxa_posix_clock.h"
#include "pxa/game_render.h"
#include "pxa/assets.h"
#include "pxa/asset_stream.h"
#include "pxa/posix/pxa_posix_asset.h"
#include "pxa/posix/pxa_posix_asset_worker.h"
#include "pxa/raster_assets.h"
#include "pxa/resource_budget.h"
#include "pxa/audio_buffer.h"
#include "pxa/log.h"
#include "pxa/lease.h"
#include "pxa/lvgl/pxa_lvgl_ui.h"
#include "pxa/lvgl/pxa_lvgl_back_indicator.h"
#include "pxa/lvgl/pxa_lvgl_dialog_style.h"
#include "pxa/openssl/pxa_openssl.h"
/* This runner owns LVGL; the media backend also supports headless users. */
#define PXA_FS_IMPORT_LVGL 1
#include "desktop_media_root.h"
#include "desktop_controller.h"
#include "pxa/package.h"
#include "pxa/permission.h"
#include "pxa/posix/pxa_posix_installer.h"
#include "pxa/posix/pxa_posix_storage.h"
#include "pxa/posix/pxa_posix_scheduler_store.h"
#include "pxa/posix/pxa_posix_fs.h"
#include "pxa/fs.h"
#include "pxa/ipc.h"
#include "pxa/runtime.h"
#include "pxa/ime.h"
#include "pxa/posix/pxa_posix_ime.h"
#include "pxa/lvgl/pxa_lvgl_ime.h"
#include "pxa/scheduler.h"
#include "pxa/service.h"
#include "pxa/storage.h"
#include "pxa/surface.h"
#include "pxa/ui.h"
#include "pxa/wasi.h"
#include "pxa/wamr/pxa_wamr_engine.h"
#include "pxa/wire.h"
#include "pxa/window.h"
#include "pxadb_control.h"
#include "product_runner.h"
#include "volume_key_input.h"
#include "src/core/lv_obj_event_private.h"
#include "include/lvgl/drivers/sdl/lv_sdl_keyboard.h"
#include "desktop_net.h"
#include "pxa/device.h"
#include "pxa/sensor.h"
#include "pxa/haptics.h"
#include "pxa/video.h"
#include "src/misc/cache/instance/lv_image_cache.h"

#define PRODUCT_CLOCK_SERVICE PXA_CLOCK_SERVICE_ID
#define PRODUCT_CLOCK_NOW PXA_CLOCK_NOW
#define PRODUCT_CLOCK_TICK PXA_CLOCK_TICK
#define PRODUCT_CLOCK_NOW_RESULT PXA_CLOCK_NOW_RESULT
#define PRODUCT_LIFECYCLE_SERVICE UINT16_C(17)
#define PRODUCT_LIFECYCLE_EVENT UINT16_C(0x8005)
#define PRODUCT_COMPONENTS UINT16_C(8)
#define PRODUCT_SYSTEM_CONFIG_ENVIRONMENT UINT16_C(12)
#define PRODUCT_SYSTEM_CONFIGURATION_LOCALE UINT16_C(1)
#define PRODUCT_LOCALE_MAX_BYTES 63u
#define PRODUCT_SYSTEM_GESTURE_EDGE_WIDTH 16
#define PRODUCT_SYSTEM_GESTURE_HOME_HEIGHT 20
#define PRODUCT_SYSTEM_GESTURE_COMMIT_DISTANCE 32
#define PRODUCT_SURFACE_FLAG_GAME_RENDER UINT8_C(8)
#define PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH UINT8_C(16)
#define PRODUCT_SURFACE_FLAG_RASTER_COVERAGE UINT8_C(32)
#define PRODUCT_SURFACE_FLAG_BORROW_COMMANDS UINT8_C(64)
#define PRODUCT_ASSET_MAX_BYTES (4u * 1024u * 1024u)
#define PRODUCT_ASSET_MAX_DIMENSION 4096u
#define PRODUCT_AUDIO_SOUND_CACHE 8u
#define PRODUCT_AUDIO_SOUND_VOICES 6u

typedef struct {
    const pxa_bluetooth_backend_t *bluetooth;
    const pxa_lvgl_dialog_fonts_t *dialog_fonts;
    const char *ime_package;
    const char *package_path;
    const char *publisher_key;
    const char *state_root;
    const char *locale;
    const char *pxadb_control_socket;
    uint32_t width;
    uint32_t height;
    uint32_t safe_insets[4];
    uint32_t display_shape;
    uint32_t corner_radius;
    uint32_t density_dpi;
    uint8_t shape_background_matte;
} options_t;

static options_t s_shape_profile;

typedef struct {
    lv_image_dsc_t descriptor;
    lv_color32_t *pixels;
} shape_mask_image_t;

static int shape_contains(int32_t x, int32_t y) {
    const int32_t width = (int32_t)s_shape_profile.width;
    const int32_t height = (int32_t)s_shape_profile.height;
    const int32_t radius = (int32_t)s_shape_profile.corner_radius;
    if (x < 0 || y < 0 || x >= width || y >= height) return 0;
    if (s_shape_profile.display_shape == 2u) {
        const int32_t diameter = width < height ? width : height;
        const int64_t dx = 2 * (int64_t)x + 1 - width;
        const int64_t dy = 2 * (int64_t)y + 1 - height;
        return dx * dx + dy * dy <= (int64_t)diameter * diameter;
    }
    if (s_shape_profile.display_shape == 1u && radius > 0) {
        const int32_t center_x = x < radius ? radius :
                                 x >= width - radius ? width - radius - 1 : -1;
        const int32_t center_y = y < radius ? radius :
                                 y >= height - radius ? height - radius - 1 : -1;
        if (center_x >= 0 && center_y >= 0) {
            const int64_t dx = x - center_x;
            const int64_t dy = y - center_y;
            return dx * dx + dy * dy <= (int64_t)radius * radius;
        }
    }
    return 1;
}

static void shape_mask_hit_test(lv_event_t *event) {
    lv_hit_test_info_t *hit_test = lv_event_get_hit_test_info(event);
    if (hit_test == NULL || hit_test->point == NULL) return;
    hit_test->res = !shape_contains(hit_test->point->x, hit_test->point->y);
}

static int install_shape_mask(lv_display_t *display,
                              const options_t *options,
                              shape_mask_image_t *mask) {
    lv_obj_t *image;
    lv_obj_t *overlay;
    size_t pixel_count;
    if (display == NULL || options == NULL || mask == NULL) return 0;
    if (options->display_shape == 0u) return 1;
    if (options->width == 0 || options->height == 0 ||
        (size_t)options->width > SIZE_MAX / options->height)
        return 0;
    pixel_count = (size_t)options->width * options->height;
    if (pixel_count > SIZE_MAX / sizeof(lv_color32_t) ||
        pixel_count > UINT32_MAX / sizeof(lv_color32_t))
        return 0;
    s_shape_profile = *options;
    mask->pixels = malloc(pixel_count * sizeof(lv_color32_t));
    if (mask->pixels == NULL) return 0;
    for (uint32_t y = 0; y < options->height; ++y) {
        for (uint32_t x = 0; x < options->width; ++x) {
            const uint8_t alpha = shape_contains((int32_t)x, (int32_t)y)
                                      ? 0 : 255;
            mask->pixels[(size_t)y * options->width + x] =
                options->shape_background_matte
                    ? lv_color32_make(0x7a, 0x84, 0x94, alpha)
                    : lv_color32_make(0, 0, 0, alpha);
        }
    }
    mask->descriptor.header.magic = LV_IMAGE_HEADER_MAGIC;
    mask->descriptor.header.cf = LV_COLOR_FORMAT_ARGB8888;
    mask->descriptor.header.w = options->width;
    mask->descriptor.header.h = options->height;
    mask->descriptor.header.stride = options->width * sizeof(lv_color32_t);
    mask->descriptor.data_size = pixel_count * sizeof(lv_color32_t);
    mask->descriptor.data = (const uint8_t *)mask->pixels;
    image = lv_image_create(lv_display_get_layer_sys(display));
    if (image == NULL) return 0;
    lv_image_set_src(image, &mask->descriptor);
    lv_obj_set_clickable(image, false);
    overlay = lv_obj_create(lv_display_get_layer_sys(display));
    if (overlay == NULL) return 0;
    lv_obj_set_size(overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(overlay, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_pad_all(overlay, 0, 0);
    lv_obj_set_scrollable(overlay, false);
    lv_obj_set_clickable(overlay, true);
    lv_obj_set_adv_hittest(overlay, true);
    lv_obj_add_event_cb(overlay, shape_mask_hit_test, LV_EVENT_HIT_TEST, NULL);
    lv_obj_move_foreground(overlay);
    return 1;
}

typedef pxa_audio_sound_voice_t product_sound_voice_t;

typedef struct {
    lv_display_t *display;
    lv_obj_t *content_parent;
    pxa_runtime_t *runtime;
    pxa_fs_service_t *fs;
    desktop_media_root_t *media_root;
    pxa_assets_service_t *assets;
    pxa_posix_asset_worker_t *asset_worker;
    pxa_posix_storage_gate_t *storage_gate;
    SDL_atomic_t asset_ready;
    pxa_memory_budget_t resource_budget;
    pxa_memory_owner_t resource_owner;
    pxa_memory_allocator_t resource_allocators[PXA_MEMORY_CLASSES][PXA_MEMORY_KINDS];
    SDL_mutex *resource_mutex;
    pxa_window_service_t *window;
    pxsys_product_simulator_window_fn window_changed;
    void *window_context;
    const pxsys_theme_snapshot_t *host_theme;
    uint64_t theme_generation;
    pxsys_insets_t host_bar_insets;
    uint8_t ui_insets_pending;
    pxa_ui_service_t *ui;
    pxa_ui_backend_t ui_backend;
    pxa_lvgl_ui_t *ui_adapter;
    pxa_audio_service_t *audio;
    SDL_AudioDeviceID audio_device;
    struct desktop_capture *capture;
    uint64_t capture_sequence, capture_ready_us;
    uint8_t focused;
    uint8_t pending_lifecycle;
    pxa_audio_mixer_t audio_mixer;
    uint64_t audio_sessions[PXA_AUDIO_MIXER_VOICES];
    uint64_t audio_next_session;
    uint64_t music_session;
    int16_t music_ring[8192];
    uint32_t music_read, music_count;
    pxa_audio_buffer_t music_buffer;
    uint64_t music_accepted_us, music_ready_max_us, music_decode_us, music_decode_calls, music_decode_max_us;
    uint64_t music_token;
    pxa_audio_playback_queue_t music_events;
    pxa_status_t music_error;
    uint8_t music_pending, music_finished;
    pxa_asset_block_map_t music_map;
    uint64_t music_read_bytes, music_read_calls;
    SDL_Thread *music_thread;
    SDL_atomic_t music_stop;
    int16_t music_gain_db_q8;
    int32_t music_gain_q15;
    int32_t music_output_gain_q15;
    int32_t music_source_gain_q15;
    int16_t music_last_sample;
    uint8_t music_loop;
    uint8_t music_paused;
    product_sound_voice_t sound_voices[PRODUCT_AUDIO_SOUND_VOICES];
    pxa_permission_service_t *permissions;
    void *host_extensions;
    pxa_surface_service_t *surfaces;
    pxa_game_render_service_t *game_render;
    pxa_device_service_t *device;
    pxa_sensor_service_t *sensor;
    pxa_bluetooth_service_t *bluetooth;
    pxa_haptics_service_t *haptics;
    pxa_video_service_t *video;
    int32_t sensor_temperature_milli_celsius;
    pxa_net_service_t *net;
    pxa_lease_service_t *io_waits;
    pxa_log_service_t *log;
    volatile uint8_t net_completion_ready;
    lv_obj_t *surface_image;
    lv_image_dsc_t surface_bitmap;
    uint8_t *surface_buffers;
    uint8_t *surface_display_buffer;
    uint32_t surface_frame_bytes;
    uint32_t surface_stride_bytes;
    uint32_t surface_display_frame_bytes;
    uint32_t surface_display_stride_bytes;
    uint16_t surface_width;
    uint16_t surface_height;
    uint16_t surface_display_width;
    uint16_t surface_display_height;
    uint8_t surface_buffer_count;
    uint8_t surface_scale;
    uint8_t surface_flags;
    uint8_t raster_scratch_mode;
    uint32_t raster_max_draw_bytes;
    uint8_t surface_registered;
    int8_t surface_writing_buffer;
    int8_t surface_pending_buffer;
    uint64_t surface_pending_frame_id;
    uint64_t surface_last_frame_id;
    uint64_t surface_submitted_frames;
    uint64_t surface_presented_frames;
    uint64_t surface_dropped_frames;
    uint64_t surface_replaced_frames;
    uint64_t surface_released_frames;
    uint8_t surface_release_head;
    uint8_t surface_release_count;
    uint8_t surface_release_pending_mask;
    pxa_surface_release_t surface_releases[3];
    pxa_surface_layer_t surface_layer;
    uint8_t *raster_buffers[2];
    uint16_t *raster_depth_buffer;
    uint8_t *raster_draw_list;
    int8_t raster_current_buffer;
    uint8_t raster_draw_pending;
    uint64_t raster_last_frame_id;
    pxa_raster_bindings_t raster_bindings;
    pxa_raster_bindings_t raster_frame_bindings;
    pxa_raster_draw_list_view_t raster_draw_view;
    pxa_raster_telemetry_t raster_telemetry;
    pxa_wamr_engine_t *engine;
    pxsys_product_simulator_pump_fn native_pump;
    void *native_pump_context;
    pxa_lvgl_ui_t *native_ui;
    pxa_lvgl_ui_theme_t *native_theme;
    pxsys_pxadb_control_t *native_control;
    desktop_controller_t *native_controller;
    uint32_t *native_controller_previous;
    uint64_t *native_controller_refreshed;
    pxa_component_engine_t engine_ops;
    pxa_activation_coordinator_t *coordinator;
    const pxa_package_manifest_t *manifest;
    pxa_ipc_broker_t *ipc;
    pxa_scheduler_service_t *scheduler;
    pxa_scheduler_entry_t running_work;
    pxa_component_t running_work_component;
    uint64_t running_work_deadline_ms;
    uint64_t running_work_grace_ms;
    uint64_t running_work_finish_at_ms;
    uint8_t running_work_starting;
    uint8_t running_work_stop_posted;
    uint8_t running_work_finished;
    uint8_t running_work_cancelled;
    pxa_ime_service_t *ime_service;
    void *ime_workspace;
    pxa_posix_installer_t *ime_installer;
    pxa_posix_ime_provider_t *ime_provider;
    pxa_component_t ime_component;
    pxa_lvgl_ime_t *ime_keyboard;
    const char *ime_preferences_root;
    pxa_lvgl_ime_config_t ime_config;
    const pxa_package_activation_profile_t *ime_capabilities;
    const pxa_package_host_profile_t *ime_profile;
    char *ime_directory;
    uint64_t ime_generation, ime_bound_generation, ime_session;
    uint8_t ime_wanted, ime_required, ime_failed, ime_dirty, ime_discard_provider;
    pxa_component_t active_component;
    pxa_component_t service_components[PRODUCT_COMPONENTS];
    uint16_t service_component_count;
    uint64_t next_instance_id;
    char package_root[1024];
    char locale[PRODUCT_LOCALE_MAX_BYTES + 1u];
    lv_font_t *body_font;
    lv_font_t *title_font;
    lv_font_t *caption_font;
    lv_font_t *label_font;
    lv_font_t *headline_font;
    lv_font_t *display_font;
    uint32_t width;
    uint32_t height;
    uint32_t native_width, native_height;
    uint32_t native_safe_insets[4], native_corner_radii[4];
    uint8_t display_rotation;
    uint32_t safe_insets[4];
    uint32_t display_shape;
    uint32_t corner_radius;
    uint32_t corner_radii[4];
    uint32_t clock_period_us;
    uint64_t next_clock_tick_us;
    lv_obj_t *system_back_gesture;
    lv_obj_t *system_home_gesture;
    lv_obj_t *system_back_indicator;
    lv_obj_t *toast;
    lv_timer_t *toast_timer;
    uint8_t navigation_mode;
    int32_t system_gesture_press_x;
    int32_t system_gesture_press_y;
    uint8_t exit_requested;
    SDL_atomic_t back_requested;
    SDL_atomic_t home_requested;
    pxsys_volume_key_input_t volume_events;
    uint32_t input_window_id;
} product_host_t;

int pxsys_product_simulator_inspect_ui(void *runner, char *output,
    size_t capacity, size_t *size) {
    product_host_t *host = runner;
    if (!host || !host->focused || !host->ui_adapter) return PXA_STATUS_NOT_FOUND;
    return pxa_lvgl_ui_inspect_json(host->ui_adapter, output, capacity, size);
}

typedef struct { char *output; size_t capacity, used; int failed; } runtime_info_writer_t;
static void runtime_info_append(runtime_info_writer_t *writer, const char *format, ...) {
    const size_t available = writer->output && writer->used < writer->capacity ? writer->capacity-writer->used : 0;
    va_list args; va_start(args,format);
    const int count = vsnprintf(available ? writer->output+writer->used : NULL,available,format,args);
    va_end(args);
    if (count < 0) writer->failed=1;
    else writer->used+=(size_t)count;
}
static void runtime_info_string(runtime_info_writer_t *writer, pxa_bytes_t value) {
    runtime_info_append(writer,"\"");
    for (size_t i=0;i<value.size;++i) {
        const unsigned c=value.data[i];
        if(c < 32 || c >= 127 || c == '"' || c == '\\') runtime_info_append(writer,"\\u%04x",c);
        else runtime_info_append(writer,"%c",c);
    }
    runtime_info_append(writer,"\"");
}
int pxsys_product_simulator_runtime_info(void *runner, char *output,
    size_t capacity, size_t *size) {
    product_host_t *host=runner;
    if (!size || (!output && capacity)) return PXA_STATUS_INVALID_ARGUMENT;
    *size=0;
    if(output && capacity) output[0]='\0';
    if(!host || !host->ime_profile || !host->ime_capabilities || !host->engine) return PXA_STATUS_NOT_FOUND;
    const pxa_package_host_profile_t *profile=host->ime_profile;
    const pxa_package_activation_profile_t *caps=host->ime_capabilities;
    runtime_info_writer_t writer={output,capacity,0,0};
    const uint32_t kinds=pxa_wamr_engine_artifact_kinds(host->engine);
    if (!kinds) return PXA_STATUS_UNSUPPORTED;
    const char *formats=(kinds & (1u << PXA_ARTIFACT_WASM)) ?
        ((kinds & (1u << PXA_ARTIFACT_AOT)) ? "1,2" : "1") : "2";
    runtime_info_append(&writer,"{\"schema\":\"1\",\"core\":\"%u.%u\",\"target\":",caps->core_version.major,caps->core_version.minor);
    runtime_info_string(&writer,profile->target);
    runtime_info_append(&writer,",\"engine\":"); runtime_info_string(&writer,profile->engine);
    runtime_info_append(&writer,",\"engine_abi\":"); runtime_info_string(&writer,profile->engine_abi);
    runtime_info_append(&writer,",\"memory_model\":\"%u\",\"artifact_kinds\":\"%s\",\"artifact_features\":\"%" PRIu64 "\",\"execution_models\":\"%" PRIu32 "\",\"manifest_max\":\"%u.%u\",\"service_count\":\"%zu\",\"services\":[",
        profile->memory_model,formats,profile->supported_features,caps->execution_models,
        PXA_PACKAGE_MANIFEST_FORMAT_MAJOR,PXA_PACKAGE_MANIFEST_FORMAT_MINOR,caps->service_count);
    for(size_t i=0;i<caps->service_count;++i) {
        const pxa_package_service_capability_t *service=&caps->services[i];
        runtime_info_append(&writer,"%s{\"id\":\"%u\",\"version\":\"%u.%u\",\"features\":\"",i ? "," : "",service->service,service->version.major,service->version.minor);
        if(service->service == PXA_FS_SERVICE_ID) runtime_info_append(&writer,"unknown");
        else runtime_info_append(&writer,"%" PRIu64,service->features);
        runtime_info_append(&writer,"\"}");
    }
    runtime_info_append(&writer,"]}");
    *size=writer.used;
    if(writer.failed || writer.used > 16384u) return PXA_STATUS_RESOURCE_LIMIT;
    if(output && capacity <= writer.used) {
        if(capacity) output[0]='\0';
        return PXA_STATUS_RESOURCE_LIMIT;
    }
    return PXA_STATUS_OK;
}

/* Window 0.4 retains combined input exclusions for existing Guests. The UI
 * environment separates side gestures from page layout margins. */
static void split_ui_insets(uint8_t navigation_mode,
    const pxa_window_insets_t *combined, uint32_t bars[4], uint32_t gestures[4]) {
    const int buttons = navigation_mode == 2u;
    bars[0] = combined->top; bars[1] = combined->right;
    bars[2] = buttons ? combined->bottom : 0;
    bars[3] = buttons ? combined->left : 0;
    gestures[0] = gestures[1] = 0;
    gestures[2] = buttons ? 0 : combined->bottom;
    gestures[3] = buttons ? 0 : combined->left;
}

/* The allocator descriptors outlive every asset and are immutable after init.
 * File assets and dynamic uploads use the same class/category; no fallback to
 * uncharged malloc is permitted. Decoder/library internals are tracked
 * separately until those libraries expose bounded allocation hooks. */
#define PRODUCT_RESOURCE_BUDGET 1
static void resource_lock(void *context) { SDL_LockMutex(context); }
static void resource_unlock(void *context) { SDL_UnlockMutex(context); }
static void *resource_raw_allocate(void *context, size_t bytes) {
    (void)context;
    return malloc(bytes);
}
static void resource_raw_release(void *context, void *memory) {
    (void)context;
    free(memory);
}
static void resource_reclaim(void *context, pxa_memory_owner_t owner, uint8_t cls, size_t needed) {
    product_host_t *host = context;
    (void)owner;
    (void)pxa_posix_asset_worker_trim(host->asset_worker, cls, needed);
}
static pxa_status_t resource_memory_init(product_host_t *host,
    size_t internal, size_t external, size_t temporary_internal, size_t temporary_external) {
    pxa_memory_budget_config_t config = {
        .limit = {internal, external}, .lock = resource_lock, .unlock = resource_unlock,
        .reclaim_context = host, .reclaim = resource_reclaim,
        .temporary_limit = {temporary_internal, temporary_external}
    };
    host->resource_mutex = SDL_CreateMutex();
    if (!host->resource_mutex) return PXA_STATUS_RESOURCE_LIMIT;
    config.lock_context = host->resource_mutex;
    pxa_status_t status = pxa_memory_budget_init(&host->resource_budget, &config);
    if (status == PXA_STATUS_OK)
        status = pxa_memory_owner_open(&host->resource_budget, config.limit,
                                       &host->resource_owner);
    if (status != PXA_STATUS_OK) {
        SDL_DestroyMutex(host->resource_mutex);
        host->resource_mutex = NULL;
        return status;
    }
    for (unsigned c = 0; c < PXA_MEMORY_CLASSES; ++c)
        for (unsigned k = 0; k < PXA_MEMORY_KINDS; ++k)
            host->resource_allocators[c][k] = (pxa_memory_allocator_t){
                &host->resource_budget, host->resource_owner, (uint8_t)c,
                (uint8_t)k, NULL, resource_raw_allocate, resource_raw_release};
    return PXA_STATUS_OK;
}
static pxa_status_t resource_memory_end(product_host_t *host) {
    if (!host->resource_mutex) return PXA_STATUS_OK;
    pxa_status_t status = pxa_memory_owner_close(&host->resource_budget,
                                               host->resource_owner);
    if (status != PXA_STATUS_OK) return status;
    host->resource_owner = 0;
    SDL_DestroyMutex(host->resource_mutex);
    host->resource_mutex = NULL;
    return PXA_STATUS_OK;
}
static void *resource_allocate(product_host_t *host, unsigned cls,
                                unsigned kind, size_t bytes) {
    return pxa_memory_allocate(&host->resource_allocators[cls][kind], bytes);
}

typedef struct {
    lv_image_dsc_t descriptor;
    uint8_t *bytes;
} product_asset_t;

static uint32_t read_be_u32(const uint8_t *value) {
    return ((uint32_t)value[0] << 24) | ((uint32_t)value[1] << 16) |
           ((uint32_t)value[2] << 8) | (uint32_t)value[3];
}

static lv_font_t *load_product_font(uint32_t size,
                                    const lv_font_t *symbol_fallback) {
#ifdef PXSYS_DESKTOP_TEXT_FONT
    lv_font_t *font = lv_freetype_font_create(
        pxsys_desktop_font_path(), LV_FREETYPE_FONT_RENDER_MODE_BITMAP, size,
        LV_FREETYPE_FONT_STYLE_NORMAL);
    if (font != NULL) font->fallback = symbol_fallback;
    return font;
#else
    (void)size;
    (void)symbol_fallback;
    return NULL;
#endif
}

/* Font roles are logical sp; the adapter receives actual pixel fonts. Reuse
 * the six existing font objects rather than introducing a second font cache. */
static uint32_t product_font_pixels(uint32_t sp, uint32_t density_q16,
                                    uint32_t font_scale_q16) {
    uint64_t pixels = ((uint64_t)sp * density_q16 * font_scale_q16 +
                       (UINT64_C(1) << 31)) >> 32;
    return (uint32_t)(pixels < 1 ? 1 : pixels > 256 ? 256 : pixels);
}

static void map_host_theme(const pxsys_theme_snapshot_t *source,
                           uint32_t rgba[PXA_UI_THEME_ROLE_COUNT]) {
    static const pxsys_color_token_t tokens[PXA_UI_THEME_ROLE_COUNT] = {
        PXSYS_COLOR_BACKGROUND, PXSYS_COLOR_SURFACE,
        PXSYS_COLOR_ACCENT, PXSYS_COLOR_ON_ACCENT,
        PXSYS_COLOR_TEXT_PRIMARY, PXSYS_COLOR_TEXT_SECONDARY,
        PXSYS_COLOR_BORDER, PXSYS_COLOR_SUCCESS,
        PXSYS_COLOR_WARNING, PXSYS_COLOR_ERROR,
        PXSYS_COLOR_SURFACE_CONTAINER_LOW, PXSYS_COLOR_SURFACE_CONTAINER,
        PXSYS_COLOR_SURFACE_CONTAINER_HIGH,
        PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST,
        PXSYS_COLOR_SURFACE_VARIANT, PXSYS_COLOR_ON_SURFACE_VARIANT,
        PXSYS_COLOR_PRIMARY_CONTAINER, PXSYS_COLOR_ON_PRIMARY_CONTAINER,
        PXSYS_COLOR_SECONDARY, PXSYS_COLOR_ON_SECONDARY,
        PXSYS_COLOR_SECONDARY_CONTAINER, PXSYS_COLOR_ON_SECONDARY_CONTAINER,
        PXSYS_COLOR_TERTIARY, PXSYS_COLOR_ON_TERTIARY,
        PXSYS_COLOR_TERTIARY_CONTAINER, PXSYS_COLOR_ON_TERTIARY_CONTAINER,
        PXSYS_COLOR_OUTLINE_VARIANT, PXSYS_COLOR_ERROR_CONTAINER,
        PXSYS_COLOR_ON_ERROR_CONTAINER, PXSYS_COLOR_INVERSE_SURFACE,
        PXSYS_COLOR_INVERSE_ON_SURFACE, PXSYS_COLOR_INVERSE_PRIMARY,
    };
    for (size_t index = 0; index < PXA_UI_THEME_ROLE_COUNT; ++index) {
        uint32_t argb = source->colors[tokens[index]];
        rgba[index] = (argb << 8u) | (argb >> 24u);
    }
}

/* The device port ships the primary UI environment (display size, density,
 * features) in the start configuration; echo it here so product Guests see the
 * same environment on the desktop profile instead of falling back to a
 * hard-coded logical size. */
static pxa_status_t configure_start_locale(product_host_t *host,
                                           uint64_t instance_id,
                                           const pxa_ui_config_t *ui_config) {
    uint8_t environment[9u + PRODUCT_LOCALE_MAX_BYTES];
    uint8_t ui_environment[PXA_UI_ENVIRONMENT_WIRE_BYTES];
    uint8_t config[8u + sizeof(ui_environment) + sizeof(environment)];
    pxa_ui_environment_t ui_environment_value;
    pxa_writer_t environment_writer;
    pxa_writer_t config_writer;
    size_t locale_size;
    size_t ui_environment_size = 0;
    pxa_status_t status;
    if (host == NULL || host->engine == NULL || ui_config == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    locale_size = strlen(host->locale);
    if (locale_size < 2u || locale_size > PRODUCT_LOCALE_MAX_BYTES)
        return PXA_STATUS_INVALID_ARGUMENT;
    memset(&ui_environment_value, 0, sizeof(ui_environment_value));
    ui_environment_value.surface = PXA_UI_PRIMARY_SURFACE;
    ui_environment_value.width = ui_config->primary_width;
    ui_environment_value.height = ui_config->primary_height;
    ui_environment_value.density_q16 = ui_config->density_q16 != 0
        ? ui_config->density_q16 : (UINT32_C(1) << 16);
    ui_environment_value.font_scale_q16 = ui_config->font_scale_q16 != 0
        ? ui_config->font_scale_q16 : (UINT32_C(1) << 16);
    ui_environment_value.recommended_write_bytes = 1024;
    ui_environment_value.color_scheme = ui_config->color_scheme;
    ui_environment_value.features = ui_config->features;
    for (size_t index = 0; index < 4; ++index)
        ui_environment_value.safe_insets[index] = host->safe_insets[index];
    ui_environment_value.display_shape = host->display_shape;
    for (size_t index = 0; index < 4; ++index)
        ui_environment_value.corner_radii[index] = host->corner_radii[index];
    memcpy(ui_environment_value.system_bar_insets, ui_config->system_bar_insets,
           sizeof(ui_environment_value.system_bar_insets));
    memcpy(ui_environment_value.system_gesture_insets, ui_config->system_gesture_insets,
           sizeof(ui_environment_value.system_gesture_insets));
    status = pxa_ui_encode_environment(&ui_environment_value, ui_environment,
                                       sizeof(ui_environment),
                                       &ui_environment_size);
    if (status != PXA_STATUS_OK) return status;
    pxa_writer_init(&environment_writer, environment, sizeof(environment));
    status = pxa_writer_record(&environment_writer,
                               PRODUCT_SYSTEM_CONFIGURATION_LOCALE,
                               host->locale, locale_size);
    if (status != PXA_STATUS_OK) return status;
    pxsys_locale_snapshot_t locale = {.struct_size = sizeof(locale)};
    if (pxsys_locale_snapshot_init(&locale, pxsys_string_from_cstr(host->locale)) != PXSYS_STATUS_OK)
        return PXA_STATUS_INVALID_ARGUMENT;
    const uint8_t direction = (uint8_t)locale.direction;
    status = pxa_writer_record(&environment_writer, UINT16_C(0x8002), &direction, 1);
    if (status != PXA_STATUS_OK) return status;
    pxa_writer_init(&config_writer, config, sizeof(config));
    status = pxa_writer_record(&config_writer, PXA_UI_CONFIG_ENVIRONMENT,
                               ui_environment, ui_environment_size);
    if (status != PXA_STATUS_OK) return status;
    status = pxa_writer_record(&config_writer, PRODUCT_SYSTEM_CONFIG_ENVIRONMENT,
                               environment_writer.data, environment_writer.size);
    if (status != PXA_STATUS_OK) return status;
    return pxa_wamr_engine_set_config(
        host->engine, instance_id,
        (pxa_bytes_t){config_writer.data, config_writer.size});
}

static int asset_path_is_safe(const uint8_t *path, size_t path_size) {
    size_t index;
    size_t part_start = 0;
    if (path == NULL || path_size == 0 || path[0] == '/') return 0;
    for (index = 0; index <= path_size; ++index) {
        if (index != path_size && path[index] != '/') {
            if (path[index] == '\\' || path[index] == '\0' || path[index] < 0x20)
                return 0;
            continue;
        }
        if (index == part_start ||
            (index - part_start == 1 && path[part_start] == '.') ||
            (index - part_start == 2 && path[part_start] == '.' &&
             path[part_start + 1] == '.'))
            return 0;
        part_start = index + 1;
    }
    return 1;
}

static pxa_status_t simulator_log_write(
    void *context, pxa_component_t component, pxa_bytes_t app_id,
    pxa_log_level_t level, pxa_bytes_t message) {
    static const char *const names[] = {
        "TRACE", "DEBUG", "INFO", "WARN", "ERROR",
    };
    static const char *const colors[] = {
        "\033[90m", "\033[36m", "\033[32m", "\033[33m", "\033[31m",
    };
    (void)context;
    if (level > PXA_LOG_LEVEL_ERROR) return PXA_STATUS_INVALID_ARGUMENT;
#ifdef PXSYS_PRODUCT_LOG_OBSERVER
    PXSYS_PRODUCT_LOG_OBSERVER(component, level, message.data, message.size);
#endif
    fprintf(stderr,
            "%s[PXA app=%.*s component=%u level=%s] %.*s\033[0m\n",
            colors[level], (int)app_id.size, (const char *)app_id.data,
            (unsigned)component, names[level], (int)message.size,
            (const char *)message.data);
    return PXA_STATUS_OK;
}

static uint64_t now_us(void *context) {
    struct timespec now;
    (void)context;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * UINT64_C(1000000) +
           (uint64_t)now.tv_nsec / UINT64_C(1000);
}

static uint64_t work_now_ms(void *context) {
    return now_us(context) / UINT64_C(1000);
}

static pxa_status_t work_complete(void *context, pxa_component_t component,
                                   uint32_t id, pxa_work_result_t result) {
    product_host_t *host = context;
    pxa_status_t status = PXA_STATUS_OK;
    if ((!host->running_work_starting &&
         host->running_work_component != component) ||
        host->running_work.id != id || host->running_work_finished ||
        host->running_work_cancelled) return PXA_STATUS_NOT_FOUND;
    if (result == PXA_WORK_RESULT_RETRY &&
        host->running_work.attempt < host->running_work.max_attempts)
        status = pxa_scheduler_retry(host->scheduler, &host->running_work);
    else
        status = pxa_scheduler_finish(host->scheduler, id);
    if (status == PXA_STATUS_OK) {
        host->running_work_finished = 1;
        host->running_work_finish_at_ms = work_now_ms(NULL) + 1;
    }
    return status;
}

static pxa_status_t work_cancel(void *context, uint32_t id) {
    product_host_t *host = context;
    if ((!host->running_work_starting &&
         host->running_work_component == PXA_COMPONENT_INVALID) ||
        host->running_work.id != id || host->running_work_finished)
        return PXA_STATUS_NOT_FOUND;
    host->running_work_cancelled = 1;
    return PXA_STATUS_OK;
}

static pxa_status_t pump_work(product_host_t *host) {
    const uint64_t now = work_now_ms(NULL);
    pxa_status_t status;
    if (host->scheduler == NULL || host->coordinator == NULL)
        return PXA_STATUS_OK;
    if (host->running_work_component != PXA_COMPONENT_INVALID) {
        pxa_component_snapshot_t snapshot;
        const int stopped = pxa_component_snapshot(
            host->runtime, host->running_work_component, &snapshot) !=
                PXA_STATUS_OK || snapshot.state != PXA_COMPONENT_RUNNING;
        if (!stopped && !host->running_work_finished &&
            !host->running_work_cancelled &&
            now >= host->running_work_deadline_ms &&
            !host->running_work_stop_posted) {
            status = pxa_scheduler_post_work_stop(host->scheduler,
                host->running_work_component, host->running_work.id,
                host->running_work_deadline_ms);
            if (status == PXA_STATUS_OK) {
                host->running_work_stop_posted = 1;
                host->running_work_grace_ms = now + 500;
            } else if (status != PXA_STATUS_WOULD_BLOCK) {
                host->running_work_grace_ms = now;
            }
        }
        if (!stopped && !host->running_work_finished &&
            !host->running_work_cancelled &&
            (!host->running_work_grace_ms ||
             now < host->running_work_grace_ms)) return PXA_STATUS_OK;
        if (!stopped && host->running_work_finished &&
            now < host->running_work_finish_at_ms) return PXA_STATUS_OK;
        if (!host->running_work_finished && !host->running_work_cancelled &&
            host->running_work.attempt < host->running_work.max_attempts) {
            status = pxa_scheduler_retry(host->scheduler, &host->running_work);
            if (status != PXA_STATUS_OK) return status;
        } else if (!host->running_work_finished) {
            status = pxa_scheduler_finish(host->scheduler,
                                          host->running_work.id);
            if (status != PXA_STATUS_OK && status != PXA_STATUS_NOT_FOUND)
                return status;
        }
        {
            const pxa_bytes_t id = {
                host->running_work.component_id,
                host->running_work.component_id_size};
            status = pxa_activation_deactivate(host->coordinator, id,
                host->running_work_cancelled ? PXA_STOP_POLICY :
                host->running_work_finished ? PXA_STOP_NORMAL : PXA_STOP_FAULT);
            if (status != PXA_STATUS_OK && status != PXA_STATUS_NOT_FOUND)
                return status;
        }
        host->running_work_component = PXA_COMPONENT_INVALID;
        memset(&host->running_work, 0, sizeof(host->running_work));
        host->running_work_finished = 0;
        host->running_work_cancelled = 0;
        host->running_work_stop_posted = 0;
        host->running_work_grace_ms = 0;
        host->running_work_finish_at_ms = 0;
    }
    {
        pxa_scheduler_entry_t due[8];
        size_t count = 0;
        status = pxa_scheduler_take_due(host->scheduler, due, 8, &count);
        if (status != PXA_STATUS_OK || count == 0) return status;
        for (size_t i = 1; i < count; ++i) {
            status = pxa_scheduler_defer(host->scheduler, &due[i], 1000);
            if (status != PXA_STATUS_OK) return status;
        }
        const uint64_t deadline = now + due[0].max_execution_ms;
        uint8_t config[64];
        size_t config_size = 0;
        const uint64_t instance = ++host->next_instance_id;
        status = pxa_scheduler_encode_start_config(
            &due[0], deadline, config, sizeof(config), &config_size);
        if (status == PXA_STATUS_OK)
            status = pxa_wamr_engine_set_config(host->engine, instance,
                (pxa_bytes_t){config, config_size});
        if (status == PXA_STATUS_OK) {
            host->running_work = due[0];
            host->running_work_deadline_ms = deadline;
            host->running_work_starting = 1;
            status = pxa_activation_activate(host->coordinator,
                (pxa_bytes_t){due[0].component_id, due[0].component_id_size},
                instance, &host->running_work_component);
            host->running_work_starting = 0;
        }
        if (status != PXA_STATUS_OK) {
            host->running_work_component = PXA_COMPONENT_INVALID;
            if (!host->running_work_finished &&
                due[0].attempt < due[0].max_attempts) {
                pxa_status_t retry_status = pxa_scheduler_retry(
                    host->scheduler, &due[0]);
                if (retry_status != PXA_STATUS_OK) return retry_status;
            } else if (!host->running_work_finished) {
                pxa_status_t finish_status = pxa_scheduler_finish(
                    host->scheduler, due[0].id);
                if (finish_status != PXA_STATUS_OK) return finish_status;
            }
            memset(&host->running_work, 0, sizeof(host->running_work));
            host->running_work_finished = 0;
            host->running_work_cancelled = 0;
            host->running_work_finish_at_ms = 0;
            return PXA_STATUS_OK;
        }
    }
    return PXA_STATUS_OK;
}

static void system_back_indicator_reset(product_host_t *host) {
    if (host->system_back_indicator == NULL) return;
    lv_obj_delete(host->system_back_indicator);
    host->system_back_indicator = NULL;
}

static void system_back_indicator_update(product_host_t *host, int32_t x) {
    const int32_t distance = x - host->system_gesture_press_x;
    if (host->display == NULL) return;
    if (distance <= 0) {
        system_back_indicator_reset(host);
        return;
    }
    if (host->system_back_indicator == NULL) {
        const bool round = host->display_shape == PXSYS_DISPLAY_SHAPE_CIRCLE;
        const int32_t radius = (int32_t)LV_MIN(host->width, host->height) / 2;
        host->system_back_indicator = pxa_lvgl_back_indicator_create(
            lv_display_get_layer_top(host->display), host->system_gesture_press_y,
            (int32_t)host->height, 52,
            round ? radius : (int32_t)host->corner_radii[0],
            round ? radius : (int32_t)host->corner_radii[3]);
    }
    pxa_lvgl_back_indicator_move(host->system_back_indicator, distance,
                                distance >= PRODUCT_SYSTEM_GESTURE_COMMIT_DISTANCE);
}

static int SDLCALL product_key_event_watch(void *context, SDL_Event *event) {
    product_host_t *host = context;
    if ((event->type == SDL_KEYDOWN || event->type == SDL_KEYUP) &&
        event->key.windowID == host->input_window_id) {
        const uint32_t key = pxsys_volume_key_from_sdl(event);
        if (key) (void)pxsys_volume_key_push(&host->volume_events, key);
    }
    if (event->type == SDL_KEYUP &&
        event->key.windowID == host->input_window_id) {
        if (event->key.keysym.sym == SDLK_ESCAPE)
            SDL_AtomicSet(&host->back_requested, 1);
        else if (event->key.keysym.sym == SDLK_HOME)
            SDL_AtomicSet(&host->home_requested, 1);
    }
    return 0;
}

static void system_back_gesture_event(lv_event_t *event) {
    product_host_t *host = (product_host_t *)lv_event_get_user_data(event);
    lv_indev_t *indev = lv_event_get_indev(event);
    lv_point_t point;
    int32_t horizontal;
    int32_t vertical;
    if (host == NULL || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        host->system_gesture_press_x = point.x;
        host->system_gesture_press_y = point.y;
        return;
    }
    if (lv_event_get_code(event) == LV_EVENT_PRESSING) {
        system_back_indicator_update(host, point.x);
        return;
    }
    if (lv_event_get_code(event) == LV_EVENT_PRESS_LOST) {
        system_back_indicator_reset(host);
        return;
    }
    if (lv_event_get_code(event) != LV_EVENT_RELEASED) return;
    horizontal = point.x - host->system_gesture_press_x;
    vertical = point.y - host->system_gesture_press_y;
    if (vertical < 0) vertical = -vertical;
    system_back_indicator_reset(host);
    if (horizontal >= PRODUCT_SYSTEM_GESTURE_COMMIT_DISTANCE &&
        horizontal > vertical)
        SDL_AtomicSet(&host->back_requested, 1);
}

static void system_home_gesture_event(lv_event_t *event) {
    product_host_t *host = (product_host_t *)lv_event_get_user_data(event);
    lv_indev_t *indev = lv_event_get_indev(event);
    lv_point_t point;
    int32_t vertical;
    int32_t horizontal;
    if (host == NULL || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        host->system_gesture_press_x = point.x;
        host->system_gesture_press_y = point.y;
        return;
    }
    if (lv_event_get_code(event) == LV_EVENT_PRESS_LOST) return;
    if (lv_event_get_code(event) != LV_EVENT_RELEASED) return;
    vertical = host->system_gesture_press_y - point.y;
    horizontal = point.x - host->system_gesture_press_x;
    if (horizontal < 0) horizontal = -horizontal;
    if (vertical >= PRODUCT_SYSTEM_GESTURE_COMMIT_DISTANCE &&
        vertical > horizontal)
        host->exit_requested = 1;
}

static void system_button_bar_event(lv_event_t *event) {
    product_host_t *host = (product_host_t *)lv_event_get_user_data(event);
    lv_indev_t *indev;
    lv_point_t point;
    if (host == NULL || lv_event_get_code(event) != LV_EVENT_CLICKED) return;
    indev = lv_event_get_indev(event);
    if (indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (point.x < (int32_t)host->width / 3)
        SDL_AtomicSet(&host->back_requested, 1);
    else
        host->exit_requested = 1;
}

static void install_system_gestures(product_host_t *host) {
    lv_obj_t *layer;
    int32_t home_height;
    if (host == NULL || host->display == NULL) return;
    layer = lv_display_get_layer_top(host->display);
    home_height = host->navigation_mode == 1u ? 2 :
                  host->navigation_mode == 2u ? 36 : PRODUCT_SYSTEM_GESTURE_HOME_HEIGHT;
    if (host->navigation_mode == 2u) {
        lv_obj_t *button_bar = lv_obj_create(layer);
        lv_obj_t *label;
        lv_obj_set_pos(button_bar, 0, (int32_t)host->height - home_height);
        lv_obj_set_size(button_bar, (int32_t)host->width, home_height);
        lv_obj_set_style_radius(button_bar, 0, 0);
        lv_obj_set_style_border_width(button_bar, 0, 0);
        lv_obj_set_style_pad_all(button_bar, 0, 0);
        lv_obj_set_style_bg_color(button_bar, lv_color_hex(0x1d2126), 0);
        label = lv_label_create(button_bar);
        lv_label_set_text(label, "<      O      []");
        lv_obj_center(label);
        lv_obj_add_event_cb(button_bar, system_button_bar_event,
                            LV_EVENT_CLICKED, host);
        return;
    }
    host->system_back_gesture = lv_obj_create(layer);
    lv_obj_set_pos(host->system_back_gesture, 0, (int32_t)host->safe_insets[0]);
    lv_obj_set_size(host->system_back_gesture,
                    (int32_t)host->host_bar_insets.left,
                    LV_MAX(0, (int32_t)host->height - home_height -
                                  (int32_t)host->safe_insets[0]));
    lv_obj_set_style_bg_opa(host->system_back_gesture, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(host->system_back_gesture, 0, 0);
    lv_obj_set_style_pad_all(host->system_back_gesture, 0, 0);
    lv_obj_set_scrollable(host->system_back_gesture, false);
    lv_obj_set_clickable(host->system_back_gesture, true);
    lv_obj_set_press_lock(host->system_back_gesture, true);
    lv_obj_add_event_cb(host->system_back_gesture, system_back_gesture_event,
                        LV_EVENT_PRESSED, host);
    lv_obj_add_event_cb(host->system_back_gesture, system_back_gesture_event,
                        LV_EVENT_PRESSING, host);
    lv_obj_add_event_cb(host->system_back_gesture, system_back_gesture_event,
                        LV_EVENT_RELEASED, host);
    lv_obj_add_event_cb(host->system_back_gesture, system_back_gesture_event,
                        LV_EVENT_PRESS_LOST, host);
    host->system_home_gesture = lv_obj_create(layer);
    lv_obj_set_pos(host->system_home_gesture, 0,
                   (int32_t)host->height - home_height);
    lv_obj_set_size(host->system_home_gesture, (int32_t)host->width,
                    home_height);
    lv_obj_set_style_bg_opa(host->system_home_gesture, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(host->system_home_gesture, 0, 0);
    lv_obj_set_style_pad_all(host->system_home_gesture, 0, 0);
    lv_obj_set_scrollable(host->system_home_gesture, false);
    lv_obj_set_clickable(host->system_home_gesture, true);
    lv_obj_set_press_lock(host->system_home_gesture, true);
    lv_obj_add_event_cb(host->system_home_gesture, system_home_gesture_event,
                        LV_EVENT_PRESSED, host);
    lv_obj_add_event_cb(host->system_home_gesture, system_home_gesture_event,
                        LV_EVENT_RELEASED, host);
    lv_obj_add_event_cb(host->system_home_gesture, system_home_gesture_event,
                        LV_EVENT_PRESS_LOST, host);
    if (host->navigation_mode == 0u) {
        lv_obj_t *handle = lv_obj_create(layer);
        lv_obj_set_size(handle, 56, 4);
        lv_obj_set_style_radius(handle, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(handle, 0, 0);
        lv_obj_set_style_pad_all(handle, 0, 0);
        lv_obj_set_style_bg_color(handle, lv_color_hex(0xb1b6c0), 0);
        lv_obj_align(handle, LV_ALIGN_BOTTOM_MID, 0, -5);
        lv_obj_set_clickable(handle, false);
    }
}

static void product_toast_hide(lv_timer_t *timer) {
    product_host_t *host = (product_host_t *)lv_timer_get_user_data(timer);
    if (host->toast != NULL) lv_obj_delete(host->toast);
    host->toast = NULL;
    host->toast_timer = NULL;
}

static pxa_status_t window_toast(void *context, const char *text,
                                 uint32_t duration_ms) {
    product_host_t *host = (product_host_t *)context;
    if (host == NULL || host->display == NULL) return PXA_STATUS_UNAVAILABLE;
    if (host->toast_timer != NULL) lv_timer_delete(host->toast_timer);
    if (host->toast != NULL) lv_obj_delete(host->toast);
    host->toast = lv_label_create(lv_display_get_layer_top(host->display));
    lv_label_set_text(host->toast, text);
    pxa_lvgl_ui_theme_t theme;
    pxa_lvgl_ui_theme_init(&theme);
    if (host->host_theme != NULL) map_host_theme(host->host_theme, theme.rgba);
    const int32_t unit = LV_MAX(1, lv_display_dpx(host->display, 4));
    const pxa_lvgl_dialog_style_t style = {
        .container = lv_color_hex(theme.rgba[PXA_UI_THEME_SURFACE_CONTAINER_HIGH] >> 8),
        .text = lv_color_hex(theme.rgba[PXA_UI_THEME_TEXT] >> 8),
        .outline = lv_color_hex(theme.rgba[PXA_UI_THEME_OUTLINE_VARIANT] >> 8),
        .spacing = unit, .radius = unit, .label_font = host->label_font,
    };
    pxa_lvgl_toast_style(host->toast, &style);
    const int32_t left = (int32_t)host->safe_insets[3];
    const int32_t right = (int32_t)host->safe_insets[1];
    const int32_t width = lv_display_get_horizontal_resolution(host->display);
    lv_obj_set_style_max_width(host->toast, LV_MAX(1, LV_MIN(width - left - right - 6 * unit,
                               lv_display_dpx(host->display, 388))), 0);
    int32_t bottom = LV_MAX((int32_t)host->safe_insets[2],
                            host->navigation_mode == 2u ? 48 : 36);
    int32_t top = 0;
    if (pxa_lvgl_ime_active(host->ime_keyboard)) {
        lv_area_t keyboard;
        lv_obj_get_coords(pxa_lvgl_ime_root(host->ime_keyboard), &keyboard);
        const int32_t height = lv_display_get_vertical_resolution(host->display);
        if (width >= lv_display_dpx(host->display, 450) && keyboard.y1 < height * 3 / 5)
            top = (int32_t)host->safe_insets[0] + 8 * unit;
        else
            bottom = LV_MAX(bottom, height - keyboard.y1 + 3 * unit);
    }
    lv_obj_align(host->toast, top ? LV_ALIGN_TOP_MID : LV_ALIGN_BOTTOM_MID,
                 (left - right) / 2, top ? top : -bottom);
    host->toast_timer = lv_timer_create(product_toast_hide, duration_ms, host);
    if (host->toast_timer != NULL) lv_timer_set_repeat_count(host->toast_timer, 1);
    return PXA_STATUS_OK;
}

static void *allocate_memory(void *context, size_t size) {
    (void)context;
    return malloc(size);
}

static void release_memory(void *context, void *memory) {
    (void)context;
    free(memory);
}

/* Mirrors pxa_surface_fit_scale in the device component: the simulator shows
 * a Surface at the largest exact 1x/2x/4x scale that fits the profile and
 * centers it, so product behaviour matches the Watcher presenter. */
static uint8_t product_fit_scale(uint32_t surface_width,
                                 uint32_t surface_height,
                                 uint32_t display_width,
                                 uint32_t display_height) {
    uint8_t scale;
    uint8_t best = 0;
    if (surface_width == 0 || surface_height == 0 || display_width == 0 ||
        display_height == 0)
        return 0;
    for (scale = 1; scale <= 4; scale = (uint8_t)(scale * 2)) {
        if (surface_width * scale <= display_width &&
            surface_height * scale <= display_height)
            best = scale;
    }
    return best;
}

/* Reorder only within the application container. System chrome and dialogs
 * remain on layer_top; a non-clickable image lets Canvas input pass through. */
static void surface_order_image(product_host_t *host) {
    if (host->surface_image == NULL) return;
    if ((host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) != 0)
        lv_obj_move_foreground(host->surface_image);
    else
        lv_obj_move_background(host->surface_image);
}

static pxa_status_t surface_create_with_raster_capacity(
    void *context, const pxa_surface_desc_t *desc, uint64_t *surface,
    uint32_t *stride, uint32_t raster_draw_capacity) {
    product_host_t *host = context;
    uint8_t scale;
    const int mapped = desc != NULL &&
        (desc->flags & PXA_SURFACE_FLAG_GUEST_MAPPED) != 0;
    const int raster = desc != NULL &&
        (desc->flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) != 0;
    if (host == NULL || desc == NULL || surface == NULL || stride == NULL ||
        desc->format != PXA_SURFACE_FORMAT_RGB565 ||
        (desc->flags & ~(PXA_SURFACE_FLAG_KNOWN_MASK |
                         PRODUCT_SURFACE_FLAG_GAME_RENDER |
                         PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH |
                         PRODUCT_SURFACE_FLAG_RASTER_COVERAGE |
                         PRODUCT_SURFACE_FLAG_BORROW_COMMANDS)) != 0 ||
        ((desc->flags & (PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH |
                         PRODUCT_SURFACE_FLAG_RASTER_COVERAGE)) ==
         (PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH |
          PRODUCT_SURFACE_FLAG_RASTER_COVERAGE)) ||
        (!raster &&
         (desc->flags & (PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH |
                         PRODUCT_SURFACE_FLAG_RASTER_COVERAGE |
                         PRODUCT_SURFACE_FLAG_BORROW_COMMANDS)) != 0) ||
        mapped == raster ||
        desc->width == 0 || desc->height == 0 ||
        desc->buffer_count < 2 || desc->buffer_count > 3 ||
        host->surface_frame_bytes != 0)
        return PXA_STATUS_UNSUPPORTED;
    if (raster_draw_capacity != 0 &&
        (!raster || raster_draw_capacity < PXA_RASTER_DRAW_HEADER_BYTES ||
         raster_draw_capacity > PXA_RASTER_MAX_DRAW_BYTES))
        return PXA_STATUS_UNSUPPORTED;
    if ((uint64_t)desc->width * desc->height * 2u > UINT32_MAX)
        return PXA_STATUS_LIMIT_EXCEEDED;
    scale = product_fit_scale(desc->width, desc->height, host->width,
                              host->height);
    if (scale == 0) scale = 1; /* Larger surfaces are clipped to the display. */
    *surface = 1;
    *stride = (uint32_t)desc->width * 2u;
    host->surface_stride_bytes = *stride;
    host->surface_width = desc->width;
    host->surface_height = desc->height;
    host->surface_frame_bytes = *stride * desc->height;
    host->surface_display_width = (uint16_t)host->width;
    host->surface_display_height = (uint16_t)host->height;
    host->surface_display_stride_bytes = host->width * 2u;
    host->surface_display_frame_bytes =
        host->surface_display_stride_bytes * host->height;
    host->surface_buffer_count = desc->buffer_count;
    host->surface_scale = scale;
    host->surface_flags = desc->flags;
    host->raster_max_draw_bytes = raster_draw_capacity != 0
                                      ? raster_draw_capacity
                                      : PXA_RASTER_MAX_DRAW_BYTES;
    host->raster_scratch_mode =
        (desc->flags & PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH) != 0
            ? PXA_RASTER_SCRATCH_NONE
            : (desc->flags & PRODUCT_SURFACE_FLAG_RASTER_COVERAGE) != 0
                  ? PXA_RASTER_SCRATCH_COVERAGE_2BIT
                  : PXA_RASTER_SCRATCH_DEPTH16;
    host->surface_writing_buffer = -1;
    host->surface_pending_buffer = -1;
    host->surface_layer.x = 0;
    host->surface_layer.y = 0;
    host->surface_layer.width = desc->width;
    host->surface_layer.height = desc->height;
    host->surface_layer.visible = 1;
    host->raster_current_buffer = -1;
    host->raster_draw_pending = 0;
    if (raster) {
        uint8_t index;
        size_t scratch_bytes = 0;
        if (host->raster_scratch_mode == PXA_RASTER_SCRATCH_DEPTH16)
            scratch_bytes = (size_t)host->surface_width *
                            host->surface_height * sizeof(uint16_t);
        else if (host->raster_scratch_mode ==
                 PXA_RASTER_SCRATCH_COVERAGE_2BIT)
            scratch_bytes = (((size_t)host->surface_width + 7u) >> 3) *
                            host->surface_height * 2u;
        host->surface_display_buffer = malloc(host->surface_display_frame_bytes);
        if (host->surface_display_buffer == NULL) goto failed;
        if (scratch_bytes != 0) {
            host->raster_depth_buffer = malloc(scratch_bytes);
            if (host->raster_depth_buffer == NULL) goto failed;
        }
        for (index = 0; index < 2; ++index) {
            host->raster_buffers[index] = malloc(host->surface_frame_bytes);
            if (host->raster_buffers[index] == NULL) goto failed;
        }
        /* The product loop serializes submit and execution. One pending copy
         * is enough; borrowed mode needs no command storage at all. */
        if (!(desc->flags & PRODUCT_SURFACE_FLAG_BORROW_COMMANDS)) {
            host->raster_draw_list = malloc(host->raster_max_draw_bytes);
            if (host->raster_draw_list == NULL) goto failed;
        }
        host->surface_registered = 1;
        memset(&host->surface_bitmap, 0, sizeof(host->surface_bitmap));
        host->surface_bitmap.header.magic = LV_IMAGE_HEADER_MAGIC;
        host->surface_bitmap.header.cf = LV_COLOR_FORMAT_RGB565;
        host->surface_bitmap.header.w = host->surface_display_width;
        host->surface_bitmap.header.h = host->surface_display_height;
        host->surface_bitmap.header.stride = host->surface_display_stride_bytes;
        host->surface_bitmap.data_size = host->surface_display_frame_bytes;
        host->surface_bitmap.data = host->surface_display_buffer;
        host->surface_image = lv_image_create(host->content_parent);
        if (host->surface_image == NULL) goto failed;
        lv_image_set_src(host->surface_image, &host->surface_bitmap);
        lv_image_set_inner_align(host->surface_image, LV_IMAGE_ALIGN_TOP_LEFT);
        lv_obj_set_scrollable(host->surface_image, false);
        lv_obj_set_clickable(host->surface_image, false);
        lv_obj_set_size(host->surface_image, host->surface_display_width,
                        host->surface_display_height);
        surface_order_image(host);
    }
    return PXA_STATUS_OK;
failed:
    for (uint8_t index = 0; index < 2; ++index) {
        free(host->raster_buffers[index]);
        host->raster_buffers[index] = NULL;
    }
    free(host->raster_draw_list);
    host->raster_draw_list = NULL;
    pxa_raster_bindings_release(&host->raster_frame_bindings);
    free(host->raster_depth_buffer);
    host->raster_depth_buffer = NULL;
    if (host->surface_image != NULL) lv_obj_delete(host->surface_image);
    host->surface_image = NULL;
    free(host->surface_display_buffer);
    host->surface_display_buffer = NULL;
    host->surface_frame_bytes = 0;
    host->surface_stride_bytes = 0;
    host->surface_display_frame_bytes = 0;
    host->surface_display_stride_bytes = 0;
    host->surface_width = 0;
    host->surface_height = 0;
    host->surface_display_width = 0;
    host->surface_display_height = 0;
    host->surface_buffer_count = 0;
    host->surface_scale = 0;
    host->surface_flags = 0;
    host->surface_registered = 0;
    host->raster_current_buffer = -1;
    host->raster_draw_pending = 0;
    return PXA_STATUS_RESOURCE_LIMIT;
}

static pxa_status_t surface_create(void *context, const pxa_surface_desc_t *desc,
                                   uint64_t *surface, uint32_t *stride) {
    return surface_create_with_raster_capacity(
        context, desc, surface, stride, 0);
}

static pxa_status_t surface_write(void *context, uint64_t surface,
                                  const uint8_t *pixels, size_t size) {
    (void)context;
    (void)surface;
    (void)pixels;
    (void)size;
    return PXA_STATUS_UNSUPPORTED;
}

static pxa_status_t surface_register_buffers(void *context, uint64_t surface,
                                             uint8_t *pixels, size_t size) {
    product_host_t *host = context;
    if (host == NULL || surface != 1 || pixels == NULL ||
        host->surface_registered || host->surface_frame_bytes == 0 ||
        (host->surface_flags & PXA_SURFACE_FLAG_GUEST_MAPPED) == 0 ||
        ((uintptr_t)pixels & 1u) != 0 ||
        size != (size_t)host->surface_frame_bytes * host->surface_buffer_count)
        return PXA_STATUS_INVALID_ARGUMENT;
    host->surface_display_buffer = malloc(host->surface_display_frame_bytes);
    if (host->surface_display_buffer == NULL) return PXA_STATUS_RESOURCE_LIMIT;
    host->surface_buffers = pixels;
    host->surface_registered = 1;
    memset(&host->surface_bitmap, 0, sizeof(host->surface_bitmap));
    host->surface_bitmap.header.magic = LV_IMAGE_HEADER_MAGIC;
    host->surface_bitmap.header.cf = LV_COLOR_FORMAT_RGB565;
    host->surface_bitmap.header.w = host->surface_display_width;
    host->surface_bitmap.header.h = host->surface_display_height;
    host->surface_bitmap.header.stride = host->surface_display_stride_bytes;
    host->surface_bitmap.data_size = host->surface_display_frame_bytes;
    host->surface_bitmap.data = host->surface_display_buffer;
    host->surface_image = lv_image_create(host->content_parent);
    if (host->surface_image == NULL) {
        free(host->surface_display_buffer);
        host->surface_display_buffer = NULL;
        host->surface_buffers = NULL;
        host->surface_registered = 0;
        return PXA_STATUS_RESOURCE_LIMIT;
    }
    lv_image_set_src(host->surface_image, &host->surface_bitmap);
    lv_image_set_inner_align(host->surface_image, LV_IMAGE_ALIGN_TOP_LEFT);
    lv_obj_set_scrollable(host->surface_image, false);
    lv_obj_set_clickable(host->surface_image, false);
    lv_obj_set_size(host->surface_image, host->surface_display_width,
                    host->surface_display_height);
    lv_obj_set_pos(host->surface_image, 0, 0);
    surface_order_image(host);
    return PXA_STATUS_OK;
}

static int surface_buffer_available(const product_host_t *host, uint8_t index) {
    return host != NULL && index < host->surface_buffer_count &&
           host->surface_writing_buffer != (int8_t)index &&
           host->surface_pending_buffer != (int8_t)index &&
           (host->surface_release_pending_mask & (uint8_t)(1u << index)) == 0;
}

static int surface_enqueue_release(product_host_t *host, uint8_t buffer_index,
                                   uint64_t frame_id) {
    uint8_t tail;
    if (host == NULL || buffer_index >= host->surface_buffer_count ||
        frame_id == 0 || host->surface_release_count >= host->surface_buffer_count ||
        (host->surface_release_pending_mask & (uint8_t)(1u << buffer_index)) != 0)
        return 0;
    tail = (uint8_t)((host->surface_release_head + host->surface_release_count) %
                     host->surface_buffer_count);
    memset(&host->surface_releases[tail], 0, sizeof(host->surface_releases[tail]));
    host->surface_releases[tail].buffer_index = buffer_index;
    host->surface_releases[tail].frame_id = frame_id;
    host->surface_release_pending_mask |= (uint8_t)(1u << buffer_index);
    ++host->surface_release_count;
    return 1;
}

static pxa_status_t surface_acquire_buffer(void *context, uint64_t surface,
                                           uint8_t *buffer_index) {
    product_host_t *host = context;
    if (host == NULL || surface != 1 || buffer_index == NULL ||
        !host->surface_registered || host->surface_writing_buffer >= 0 ||
        (host->surface_flags & PXA_SURFACE_FLAG_GUEST_MAPPED) == 0)
        return PXA_STATUS_BAD_STATE;
    for (uint8_t index = 0; index < host->surface_buffer_count; ++index) {
        if (surface_buffer_available(host, index)) {
            host->surface_writing_buffer = (int8_t)index;
            *buffer_index = index;
            return PXA_STATUS_OK;
        }
    }
    return PXA_STATUS_WOULD_BLOCK;
}

static pxa_status_t surface_present_buffer(void *context, uint64_t surface,
                                           uint8_t buffer_index, uint64_t frame_id) {
    product_host_t *host = context;
    if (host == NULL || surface != 1 || frame_id == 0 ||
        !host->surface_registered || buffer_index >= host->surface_buffer_count ||
        host->surface_writing_buffer != (int8_t)buffer_index ||
        (host->surface_flags & PXA_SURFACE_FLAG_GUEST_MAPPED) == 0 ||
        frame_id <= host->surface_last_frame_id)
        return PXA_STATUS_BAD_STATE;
    if (host->surface_pending_buffer >= 0) {
        if (!surface_enqueue_release(host, (uint8_t)host->surface_pending_buffer,
                                    host->surface_pending_frame_id))
            return PXA_STATUS_WOULD_BLOCK;
        ++host->surface_dropped_frames;
        ++host->surface_replaced_frames;
    }
    host->surface_pending_buffer = (int8_t)buffer_index;
    host->surface_pending_frame_id = frame_id;
    host->surface_last_frame_id = frame_id;
    host->surface_writing_buffer = -1;
    ++host->surface_submitted_frames;
    return PXA_STATUS_OK;
}

static pxa_status_t surface_queue(void *context, uint64_t surface,
                                  uint64_t frame_id,
                                  const pxa_surface_damage_rect_t *damage,
                                  uint8_t damage_count) {
    (void)context; (void)surface; (void)frame_id; (void)damage; (void)damage_count;
    return PXA_STATUS_OK;
}

static pxa_status_t surface_configure(void *context, uint64_t surface,
                                      const pxa_surface_layer_t *layer) {
    product_host_t *host = context;
    if (host == NULL || surface != 1 || layer == NULL ||
        layer->width != host->surface_width || layer->height != host->surface_height ||
        layer->visible > 1)
        return PXA_STATUS_INVALID_ARGUMENT;
    host->surface_layer = *layer;
    if (host->surface_image != NULL) {
        lv_obj_set_pos(host->surface_image, 0, 0);
        lv_obj_set_hidden(host->surface_image, !layer->visible);
        surface_order_image(host);
        lv_obj_invalidate(host->surface_image);
    }
    return PXA_STATUS_OK;
}

static pxa_status_t surface_query(void *context, uint64_t surface,
                                  pxa_surface_state_t *state) {
    product_host_t *host = context;
    uint32_t used = 0;
    if (host == NULL || surface != 1 || state == NULL ||
        host->surface_frame_bytes == 0)
        return PXA_STATUS_NOT_FOUND;
    memset(state, 0, sizeof(*state));
    state->submitted_frames = host->surface_submitted_frames;
    state->presented_frames = host->surface_presented_frames;
    state->dropped_frames = host->surface_dropped_frames;
    state->replaced_frames = host->surface_replaced_frames;
    state->released_frames = host->surface_released_frames;
    for (uint8_t index = 0; index < host->surface_buffer_count; ++index)
        if (!surface_buffer_available(host, index)) ++used;
    state->free_buffers = (host->surface_flags & PXA_SURFACE_FLAG_GUEST_MAPPED) != 0
                              ? host->surface_buffer_count - used : 2;
    state->flags = PXA_SURFACE_STATE_FLAG_SUPPORTS_GUEST_MAPPED;
    return PXA_STATUS_OK;
}

static void *raster_asset_allocate(void *context, size_t bytes) {
    return pxa_memory_allocate(context, bytes);
}

static void raster_asset_free(void *context, void *memory) {
    (void)context;
    pxa_memory_release(memory);
}

static pxa_status_t surface_raster_upload(void *context, uint64_t surface,
                                          const uint8_t *bytes, size_t size) {
    product_host_t *host = context;
    pxa_raster_asset_t *asset;
    pxa_status_t status;
    if (host == NULL || surface != 1 || bytes == NULL ||
        (host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) == 0)
        return PXA_STATUS_BAD_STATE;
    pxa_raster_upload_view_t upload;
    status = pxa_raster_decode_upload(bytes, size, &upload);
    if (status != PXA_STATUS_OK) return status;
    if (pxa_raster_bindings_try_patch_exclusive_locked(&host->raster_bindings, &upload))
        return PXA_STATUS_OK;
    unsigned cls = (upload.kind == PXA_RASTER_UPLOAD_TEXTURE_INDEX8 ||
                    upload.kind == PXA_RASTER_UPLOAD_TEXTURE_REGION)
                     ? PXA_MEMORY_EXTERNAL : PXA_MEMORY_INTERNAL;
    status = pxa_raster_asset_from_upload_with_base(bytes, size,
        pxa_raster_upload_base(&host->raster_bindings, &upload), raster_asset_allocate,
        raster_asset_free, &host->resource_allocators[cls][PXA_MEMORY_RASTER], &asset);
    if (status != PXA_STATUS_OK) return status;
    pxa_raster_asset_release(pxa_raster_bindings_replace(
        &host->raster_bindings, bytes[9], asset));
    pxa_raster_asset_release(asset);
    return PXA_STATUS_OK;
}

static pxa_status_t surface_raster_bind_assets(void *context, uint64_t surface,
    const pxa_raster_bindings_t *replacement, uint64_t texture_mask, uint8_t update_palette) {
    product_host_t *host = context;
    pxa_raster_bindings_t retired = {0};
    if (!host || surface != 1 || !(host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER))
        return PXA_STATUS_BAD_STATE;
    pxa_raster_bindings_update(&host->raster_bindings, replacement, texture_mask, update_palette, &retired);
    pxa_raster_bindings_release(&retired);
    return PXA_STATUS_OK;
}

/* Both modes execute on the product loop's thread. Only queued commands need
 * retained resource snapshots; borrowed input and bindings stay valid through
 * this synchronous call. Presentation always reads the Host-owned buffer. */
static pxa_raster_target_t surface_raster_target(product_host_t *host,
                                                uint8_t buffer_index) {
    pxa_raster_target_t target = {0};
    target.pixels = (uint16_t *)host->raster_buffers[buffer_index];
    target.depth_pixels = host->raster_depth_buffer;
    target.scratch_mode = host->raster_scratch_mode;
    target.stride_pixels = host->surface_stride_bytes / 2u;
    target.depth_stride_pixels = host->surface_width;
    target.width = host->surface_width;
    target.height = host->surface_height;
    return target;
}

static void surface_raster_execute(product_host_t *host, const uint8_t *bytes,
                                   const pxa_raster_draw_list_view_t *list,
                                   const pxa_raster_resources_t *resources) {
    const uint8_t buffer_index = host->raster_current_buffer == 0 ? 1 : 0;
    pxa_raster_target_t target = surface_raster_target(host, buffer_index);
    pxa_raster_telemetry_t frame_telemetry = {0};
    const uint64_t raster_started_us = now_us(NULL);
    pxa_raster_execute_draw_list(bytes, list, &target, resources, &frame_telemetry);
    const uint64_t raster_finished_us = now_us(NULL);
    ++host->raster_telemetry.rendered_frames;
    host->raster_telemetry.host_raster_us +=
        raster_finished_us - raster_started_us;
    host->raster_telemetry.last_host_raster_us =
        raster_finished_us - raster_started_us > UINT32_MAX
            ? UINT32_MAX
            : (uint32_t)(raster_finished_us - raster_started_us);
    host->raster_telemetry.draw_list_bytes += frame_telemetry.draw_list_bytes;
    host->raster_telemetry.covered_pixels += frame_telemetry.covered_pixels;
    host->raster_telemetry.clear_commands += frame_telemetry.clear_commands;
    host->raster_telemetry.flat_quad_commands += frame_telemetry.flat_quad_commands;
    host->raster_telemetry.textured_quad_commands += frame_telemetry.textured_quad_commands;
    host->raster_telemetry.sprite_commands += frame_telemetry.sprite_commands;
    host->raster_telemetry.last_draw_list_bytes = frame_telemetry.last_draw_list_bytes;
    host->raster_telemetry.last_covered_pixels = frame_telemetry.last_covered_pixels;
    host->raster_current_buffer = (int8_t)buffer_index;
    host->surface_pending_buffer = (int8_t)buffer_index;
    host->surface_pending_frame_id = list->frame_id;
}

static pxa_status_t surface_raster_submit(void *context, uint64_t surface,
                                          const uint8_t *bytes, size_t size) {
    product_host_t *host = context;
    pxa_raster_resources_t resources;
    pxa_raster_target_t target;
    pxa_raster_draw_list_view_t list;
    pxa_status_t status;
    if (host == NULL || surface != 1 || bytes == NULL ||
        (host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) == 0)
        return PXA_STATUS_BAD_STATE;
    if (size > host->raster_max_draw_bytes)
        return PXA_STATUS_LIMIT_EXCEEDED;
    if ((host->surface_flags & PRODUCT_SURFACE_FLAG_BORROW_COMMANDS) &&
        (!host->focused || !host->surface_layer.visible ||
         host->surface_pending_buffer >= 0))
        return PXA_STATUS_WOULD_BLOCK;
    pxa_raster_bindings_view(&host->raster_bindings,
                              PXA_RASTER_CAP_KNOWN_MASK, &resources);
    target = surface_raster_target(host, 0);
    pxa_raster_rejection_t rejection;
    status = pxa_raster_validate_draw_list_detailed(bytes, size, &target, &resources, &list, &rejection);
    if (status != PXA_STATUS_OK || list.frame_id <= host->raster_last_frame_id) {
        if (status == PXA_STATUS_OK) rejection.reason = PXA_RASTER_REJECT_STALE;
        host->raster_telemetry.last_rejection = rejection;
        ++host->raster_telemetry.rejected_lists;
        return status != PXA_STATUS_OK ? status : PXA_STATUS_BAD_STATE;
    }
    if (host->surface_flags & PRODUCT_SURFACE_FLAG_BORROW_COMMANDS) {
        surface_raster_execute(host, bytes, &list, &resources);
    } else {
        if (host->raster_draw_pending) {
            ++host->surface_dropped_frames;
            ++host->surface_replaced_frames;
            ++host->raster_telemetry.dropped_frames;
        }
        pxa_raster_bindings_release(&host->raster_frame_bindings);
        pxa_raster_bindings_snapshot_for_draw(&host->raster_frame_bindings,
                                              &host->raster_bindings, &list);
        host->raster_draw_view = list;
        memcpy(host->raster_draw_list, bytes, size);
        host->raster_draw_pending = 1;
    }
    host->raster_last_frame_id = list.frame_id;
    ++host->surface_submitted_frames;
    ++host->raster_telemetry.submitted_frames;
    return PXA_STATUS_OK;
}

static pxa_status_t surface_raster_query(void *context, uint64_t surface,
                                         pxa_raster_telemetry_t *telemetry) {
    product_host_t *host = context;
    if (host == NULL || surface != 1 || telemetry == NULL ||
        (host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) == 0)
        return PXA_STATUS_BAD_STATE;
    *telemetry = host->raster_telemetry;
    return PXA_STATUS_OK;
}

static void surface_close(void *context, uint64_t surface) {
    product_host_t *host = context;
    if (host == NULL || surface != 1) return;
    if (host->surface_image != NULL) lv_obj_delete(host->surface_image);
    host->surface_image = NULL;
    host->surface_buffers = NULL;
    free(host->surface_display_buffer);
    host->surface_display_buffer = NULL;
    for (uint8_t index = 0; index < 2; ++index) {
        free(host->raster_buffers[index]);
        host->raster_buffers[index] = NULL;
    }
    free(host->raster_draw_list);
    host->raster_draw_list = NULL;
    pxa_raster_bindings_release(&host->raster_frame_bindings);
    free(host->raster_depth_buffer);
    host->raster_depth_buffer = NULL;
    pxa_raster_bindings_release(&host->raster_bindings);
    host->surface_frame_bytes = 0;
    host->surface_stride_bytes = 0;
    host->surface_display_frame_bytes = 0;
    host->surface_display_stride_bytes = 0;
    host->surface_width = 0;
    host->surface_height = 0;
    host->surface_display_width = 0;
    host->surface_display_height = 0;
    host->surface_buffer_count = 0;
    host->surface_scale = 0;
    host->surface_flags = 0;
    host->surface_registered = 0;
    host->surface_writing_buffer = -1;
    host->surface_pending_buffer = -1;
    host->surface_release_head = 0;
    host->surface_release_count = 0;
    host->surface_release_pending_mask = 0;
    host->raster_current_buffer = -1;
    host->raster_draw_pending = 0;
    host->raster_last_frame_id = 0;
    memset(&host->raster_telemetry, 0, sizeof(host->raster_telemetry));
}

static pxa_status_t game_render_create(
    void *context, const pxa_game_render_desc_t *desc,
    uint64_t *provider_context, uint32_t *capabilities) {
    pxa_surface_desc_t surface_desc = {0};
    uint32_t stride;
    pxa_status_t status;
    if (desc == NULL || provider_context == NULL || capabilities == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    surface_desc.width = desc->width;
    surface_desc.height = desc->height;
    surface_desc.format = PXA_SURFACE_FORMAT_RGB565;
    surface_desc.buffer_count = desc->buffer_count;
    if (desc->flags & ~PXA_GAME_RENDER_FLAG_KNOWN_MASK)
        return PXA_STATUS_UNSUPPORTED;
    surface_desc.flags = PRODUCT_SURFACE_FLAG_GAME_RENDER;
    if (desc->flags & PXA_GAME_RENDER_FLAG_BORROW_COMMANDS)
        surface_desc.flags |= PRODUCT_SURFACE_FLAG_BORROW_COMMANDS;
    if (desc->scratch_mode == PXA_GAME_RENDER_SCRATCH_NONE)
        surface_desc.flags |= PRODUCT_SURFACE_FLAG_RASTER_NO_SCRATCH;
    else if (desc->scratch_mode == PXA_GAME_RENDER_SCRATCH_COVERAGE_2BIT)
        surface_desc.flags |= PRODUCT_SURFACE_FLAG_RASTER_COVERAGE;
    else if (desc->scratch_mode != PXA_GAME_RENDER_SCRATCH_DEPTH16)
        return PXA_STATUS_UNSUPPORTED;
    if ((desc->flags & PXA_GAME_RENDER_FLAG_PREFER_DIRECT_SCANOUT) != 0)
        surface_desc.flags |= PXA_SURFACE_FLAG_PREFER_DIRECT_SCANOUT;
    status = surface_create_with_raster_capacity(
        context, &surface_desc, provider_context, &stride,
        desc->max_draw_bytes);
    if (status != PXA_STATUS_OK) return status;
    *capabilities = PXA_RASTER_CAP_FLAT_QUAD |
                    PXA_RASTER_CAP_TEXTURED_QUAD |
                    PXA_RASTER_CAP_ADDITIVE_SPRITE |
                    PXA_RASTER_CAP_SPRITE_BATCH |
                    PXA_RASTER_CAP_TRIANGLE_BATCH |
                    PXA_RASTER_CAP_AFFINE_UV |
                    PXA_RASTER_CAP_TEXTURE_SLOTS_48 |
                    PXA_RASTER_CAP_PAINTER_POLYGON |
                    PXA_RASTER_CAP_LIT_PALETTE_DEPTH |
                    PXA_RASTER_CAP_DEPTH_CUTOUT |
                    PXA_RASTER_CAP_FIXED_ALPHA_BLEND |
                    PXA_RASTER_CAP_COVERAGE_MASK |
                              PXA_RASTER_CAP_SPRITE_PALETTE_RAMP |
                              PXA_RASTER_CAP_SPRITE_TEXEL_ALPHA |
                              PXA_RASTER_CAP_PAINTER_PERSPECTIVE |
                              PXA_RASTER_CAP_PAINTER_DEPTH | PXA_RASTER_CAP_REGION_UPLOAD;
    return PXA_STATUS_OK;
}

static uint16_t surface_blend_alpha(uint16_t base, uint16_t color,
                                    uint8_t alpha) {
    if (alpha == 0) return base;
    if (alpha == 255) return color;
    const uint16_t inverse = (uint16_t)(255u - alpha);
    const uint16_t red = (uint16_t)(
        (((color >> 11) * alpha + (base >> 11) * inverse + 128u) >> 8));
    const uint16_t green = (uint16_t)(
        (((((color >> 5) & 0x3fu) * alpha +
           ((base >> 5) & 0x3fu) * inverse + 128u) >> 8)));
    const uint16_t blue = (uint16_t)(
        (((color & 0x1fu) * alpha + (base & 0x1fu) * inverse + 128u) >> 8));
    return (uint16_t)((red << 11) | (green << 5) | blue);
}

static void surface_composite_ui(product_host_t *host) {
    pxa_lvgl_ui_alpha_plane_t plane;
    if (host->ui_adapter == NULL ||
        !pxa_lvgl_ui_alpha_plane(host->ui_adapter, &plane)) return;
    const int32_t first_x = plane.x < 0 ? 0 : plane.x;
    const int32_t first_y = plane.y < 0 ? 0 : plane.y;
    const int32_t last_x = plane.x + plane.width < host->surface_display_width
                               ? plane.x + plane.width
                               : host->surface_display_width;
    const int32_t last_y = plane.y + plane.height < host->surface_display_height
                               ? plane.y + plane.height
                               : host->surface_display_height;
    if (first_x >= last_x || first_y >= last_y) return;
    for (int32_t y = first_y; y < last_y; ++y) {
        const uint32_t row = (uint32_t)(y - plane.y);
        const uint16_t *colors = (const uint16_t *)(
            (const uint8_t *)plane.pixels + row * plane.pixel_stride_bytes) +
            (first_x - plane.x);
        const uint8_t *alpha = plane.alpha + row * plane.alpha_stride_bytes +
                               (first_x - plane.x);
        uint16_t *destination = (uint16_t *)(host->surface_display_buffer +
            (uint32_t)y * host->surface_display_stride_bytes) + first_x;
        for (int32_t x = first_x; x < last_x; ++x) {
            *destination = surface_blend_alpha(*destination, *colors++, *alpha++);
            ++destination;
        }
    }
}

static int surface_process_pending(product_host_t *host) {
    uint8_t buffer_index = 0;
    uint64_t frame_id = 0;
    const uint16_t *source;
    if (host == NULL || !host->surface_registered ||
        host->surface_image == NULL)
        return 0;
    if ((host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) != 0) {
        if (!host->focused || !host->surface_layer.visible) return 0;
        if (!(host->surface_flags & PRODUCT_SURFACE_FLAG_BORROW_COMMANDS)) {
            if (!host->raster_draw_pending) return 0;
            pxa_raster_resources_t resources;
            pxa_raster_bindings_view(&host->raster_frame_bindings,
                                      PXA_RASTER_CAP_KNOWN_MASK, &resources);
            host->raster_draw_pending = 0;
            surface_raster_execute(host, host->raster_draw_list,
                                    &host->raster_draw_view, &resources);
            pxa_raster_bindings_release(&host->raster_frame_bindings);
        }
        if (host->surface_pending_buffer < 0) return 0;
        buffer_index = (uint8_t)host->surface_pending_buffer;
        source = (const uint16_t *)host->raster_buffers[buffer_index];
    } else {
        if (host->surface_pending_buffer < 0) return 0;
        buffer_index = (uint8_t)host->surface_pending_buffer;
        frame_id = host->surface_pending_frame_id;
        source = (const uint16_t *)(host->surface_buffers +
            (size_t)buffer_index * host->surface_frame_bytes);
    }
    {
        uint16_t *destination = (uint16_t *)host->surface_display_buffer;
        const uint32_t source_stride = host->surface_stride_bytes / 2u;
        const uint32_t destination_stride =
            host->surface_display_stride_bytes / 2u;
        const uint32_t display_width = host->surface_display_width;
        const uint32_t display_height = host->surface_display_height;
        const uint32_t drawn_width =
            (uint32_t)host->surface_width * host->surface_scale;
        const uint32_t drawn_height =
            (uint32_t)host->surface_height * host->surface_scale;
        uint32_t origin_x = 0;
        uint32_t origin_y = 0;
        uint32_t copy_width = drawn_width;
        uint32_t copy_height = drawn_height;
        if (host->surface_layer.x > 0) origin_x = (uint32_t)host->surface_layer.x;
        if (host->surface_layer.y > 0) origin_y = (uint32_t)host->surface_layer.y;
        if (origin_x == 0 && origin_y == 0 &&
            (drawn_width < display_width || drawn_height < display_height)) {
            origin_x = drawn_width < display_width ? (display_width - drawn_width) / 2u : 0;
            origin_y = drawn_height < display_height ? (display_height - drawn_height) / 2u : 0;
        }
        if (origin_x >= display_width || origin_y >= display_height) {
            copy_width = 0;
            copy_height = 0;
        } else {
            if (copy_width > display_width - origin_x)
                copy_width = display_width - origin_x;
            if (copy_height > display_height - origin_y)
                copy_height = display_height - origin_y;
        }
        if (origin_x != 0 || origin_y != 0 || copy_width != display_width ||
            copy_height != display_height)
            memset(destination, 0, host->surface_display_frame_bytes);
        if (host->surface_scale == 1 && origin_x == 0 && origin_y == 0 &&
            copy_width == display_width && copy_height == display_height &&
            source_stride == destination_stride) {
            memcpy(destination, source, host->surface_display_frame_bytes);
        } else {
            for (uint32_t y = 0; y < copy_height; ++y) {
                const uint16_t *source_row = source +
                    (uint32_t)(y / host->surface_scale) * source_stride;
                uint16_t *destination_row =
                    destination + (origin_y + y) * destination_stride + origin_x;
                if (host->surface_scale == 1) {
                    memcpy(destination_row, source_row,
                           (size_t)copy_width * sizeof(*destination_row));
                } else {
                    for (uint32_t x = 0; x < copy_width; ++x)
                        destination_row[x] =
                            source_row[x / host->surface_scale];
                }
            }
        }
    }
    surface_composite_ui(host);
    host->surface_pending_buffer = -1;
    host->surface_pending_frame_id = 0;
    ++host->surface_presented_frames;
    if ((host->surface_flags & PRODUCT_SURFACE_FLAG_GAME_RENDER) != 0)
        ++host->raster_telemetry.visible_frames;
    if ((host->surface_flags & PXA_SURFACE_FLAG_GUEST_MAPPED) != 0 &&
        !surface_enqueue_release(host, buffer_index, frame_id)) return 0;
    lv_image_set_src(host->surface_image, &host->surface_bitmap);
    surface_order_image(host);
    lv_obj_invalidate(host->surface_image);
    return 1;
}

static pxa_status_t surface_peek_release(void *context, uint64_t surface,
                                         pxa_surface_release_t *release) {
    product_host_t *host = context;
    if (host == NULL || surface != 1 || release == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    if (host->surface_release_count == 0) return PXA_STATUS_WOULD_BLOCK;
    *release = host->surface_releases[host->surface_release_head];
    return PXA_STATUS_OK;
}

static void surface_consume_release(void *context, uint64_t surface) {
    product_host_t *host = context;
    pxa_surface_release_t *release;
    if (host == NULL || surface != 1 || host->surface_release_count == 0)
        return;
    release = &host->surface_releases[host->surface_release_head];
    host->surface_release_pending_mask &=
        (uint8_t)~(uint8_t)(1u << release->buffer_index);
    memset(release, 0, sizeof(*release));
    host->surface_release_head =
        (uint8_t)((host->surface_release_head + 1u) % host->surface_buffer_count);
    --host->surface_release_count;
    ++host->surface_released_frames;
}

static void *reallocate_memory(void *context, void *memory, size_t size) {
    (void)context;
    return realloc(memory, size);
}

static pxa_status_t execute_inline(pxa_lvgl_ui_execute_callback_fn callback,
                                   void *data, void *context) {
    (void)context;
    callback(data);
    return PXA_STATUS_OK;
}

static pxa_status_t acquire_ui_image(pxa_component_t component, pxa_handle64_t handle, pxa_asset_object_t **output, void *context) {
    product_host_t *host=context;
    return pxa_assets_acquire_handle(host->runtime,component,handle,PXA_ASSET_IMAGE,output);
}

static const void *resolve_asset(const uint8_t *path, size_t path_size,
                                 void *context) {
#ifdef PXSYS_PRODUCT_ASSET_LOOKUP_OBSERVER
    PXSYS_PRODUCT_ASSET_LOOKUP_OBSERVER(path, path_size);
#endif
    product_host_t *host = context;
    static const uint8_t png_signature[] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
    };
    char full_path[1536];
    struct stat metadata;
    FILE *file = NULL;
    product_asset_t *asset = NULL;
    size_t offset = 0;
    if (host == NULL || !asset_path_is_safe(path, path_size) ||
        path_size > 512 || strlen(host->package_root) + path_size + 2 >= 1024)
        return NULL;
    if (snprintf(full_path, sizeof(full_path), "%s/%.*s", host->package_root,
                 (int)path_size, path) >= (int)sizeof(full_path) ||
        stat(full_path, &metadata) != 0 || !S_ISREG(metadata.st_mode) ||
        metadata.st_size < 24 ||
        (uintmax_t)metadata.st_size > PRODUCT_ASSET_MAX_BYTES)
        return NULL;
    asset = resource_allocate(host, PXA_MEMORY_INTERNAL, PXA_MEMORY_METADATA, sizeof(*asset));
    if (asset == NULL) return NULL;
    memset(asset, 0, sizeof(*asset));
    asset->bytes = resource_allocate(host, PXA_MEMORY_EXTERNAL, PXA_MEMORY_IMAGE,
                                      (size_t)metadata.st_size);
    if (asset->bytes == NULL) goto failed;
    file = fopen(full_path, "rb");
    if (file == NULL) goto failed;
    while (offset < (size_t)metadata.st_size) {
        size_t read = fread(asset->bytes + offset, 1,
                            (size_t)metadata.st_size - offset, file);
        if (read == 0) goto failed;
        offset += read;
    }
    fclose(file);
    file = NULL;
    if (memcmp(asset->bytes, png_signature, sizeof(png_signature)) != 0 ||
        memcmp(asset->bytes + 12, "IHDR", 4) != 0 ||
        read_be_u32(asset->bytes + 16) == 0 ||
        read_be_u32(asset->bytes + 20) == 0 ||
        read_be_u32(asset->bytes + 16) > PRODUCT_ASSET_MAX_DIMENSION ||
        read_be_u32(asset->bytes + 20) > PRODUCT_ASSET_MAX_DIMENSION)
        goto failed;
    asset->descriptor.header.magic = LV_IMAGE_HEADER_MAGIC;
    asset->descriptor.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
    asset->descriptor.header.w = read_be_u32(asset->bytes + 16);
    asset->descriptor.header.h = read_be_u32(asset->bytes + 20);
    asset->descriptor.data_size = (size_t)metadata.st_size;
    asset->descriptor.data = asset->bytes;
    return &asset->descriptor;
failed:
    if (file != NULL) fclose(file);
    pxa_memory_release(asset == NULL ? NULL : asset->bytes);
    pxa_memory_release(asset);
    return NULL;
}

static void release_asset(const void *asset, void *context) {
    (void)context;
    if (asset != NULL) {
        product_asset_t *owned = (product_asset_t *)asset;
        lv_image_cache_drop(&owned->descriptor);
        pxa_memory_release(owned->bytes);
        pxa_memory_release(owned);
    }
}

static pxa_status_t asset_find(void *context, pxa_component_t component,
    pxa_bytes_t path, pxa_asset_info_t *info) {
    product_host_t *host = context;
    (void)component; /* All components belong to this authenticated package. */
    return host->asset_worker ? pxa_posix_asset_worker_find(host->asset_worker, path, info) : PXA_STATUS_NOT_FOUND;
}
static pxa_status_t asset_request(void *context, pxa_component_t component,
    pxa_bytes_t path, uint8_t cls, pxa_asset_ticket_t *ticket) {
    product_host_t *host = context;
    return host->asset_worker ? pxa_posix_asset_worker_request(host->asset_worker, component, path, cls, ticket) : PXA_STATUS_NOT_FOUND;
}
static pxa_status_t asset_prefetch(void *context, pxa_component_t component,
    pxa_bytes_t path, uint8_t cls, pxa_asset_ticket_t *ticket) {
    product_host_t *host = context;
    return host->asset_worker ? pxa_posix_asset_worker_prefetch(host->asset_worker, component, path, cls, ticket) : PXA_STATUS_NOT_FOUND;
}
static pxa_status_t asset_inspect(void *context, pxa_component_t component,
    pxa_bytes_t path, pxa_asset_request_state_t *state) {
    product_host_t *host = context;
    return host->asset_worker ? pxa_posix_asset_worker_inspect(host->asset_worker, component, path, state) : PXA_STATUS_NOT_FOUND;
}
static pxa_status_t asset_query(void *context, pxa_component_t component,
    pxa_asset_ticket_t ticket, pxa_asset_request_state_t *state) {
    product_host_t *host = context;
    return pxa_posix_asset_worker_query(host->asset_worker, component, ticket, state);
}
static pxa_status_t asset_acquire(void *context, pxa_component_t component,
    pxa_asset_ticket_t ticket, pxa_raster_asset_t **asset) {
    product_host_t *host = context;
    return pxa_posix_asset_worker_acquire(host->asset_worker, component, ticket, asset);
}
static void asset_release(void *context, pxa_component_t component, pxa_asset_ticket_t ticket) {
    product_host_t *host = context;
    (void)pxa_posix_asset_worker_release(host->asset_worker, component, ticket);
}
static pxa_status_t asset_read(void *context, pxa_component_t component, pxa_bytes_t path,
    uint32_t offset, uint32_t bytes, uint64_t *ticket) {
    product_host_t *host = context;
    return host->asset_worker ? pxa_posix_asset_worker_read(host->asset_worker,component,path,offset,bytes,ticket) : PXA_STATUS_NOT_FOUND;
}
static pxa_status_t asset_read_result(void *context, pxa_component_t component, uint64_t ticket, pxa_bytes_t *result) {
    product_host_t *host = context;
    return pxa_posix_asset_worker_read_result(host->asset_worker,component,ticket,result);
}
static void asset_read_release(void *context, pxa_component_t component, uint64_t ticket) {
    product_host_t *host = context;
    (void)pxa_posix_asset_worker_read_release(host->asset_worker,component,ticket);
}
static void *asset_allocate(void *context, size_t bytes, uint8_t cls, uint8_t kind) {
    return resource_allocate(context, cls, kind == PXA_ASSET_AUDIO ? PXA_MEMORY_AUDIO :
        kind == PXA_ASSET_IMAGE ? PXA_MEMORY_IMAGE : PXA_MEMORY_RASTER, bytes);
}
typedef struct {
    SDL_mutex *queue_mutex, *backend_mutex;
    SDL_cond *condition;
    SDL_Thread *thread;
    pxa_fs_async_work_fn work[2];void *context[2];
    unsigned head,count;int stopping;
    product_host_t *host;
} desktop_fs_executor_t;
static int desktop_fs_worker(void *context) {
    desktop_fs_executor_t *e=context;
    for(;;) {
        SDL_LockMutex(e->queue_mutex);
        while(!e->count && !e->stopping)SDL_CondWait(e->condition,e->queue_mutex);
        if(!e->count && e->stopping){SDL_UnlockMutex(e->queue_mutex);return 0;}
        pxa_fs_async_work_fn work=e->work[e->head];void *arg=e->context[e->head];
        e->head=(e->head+1)%2;--e->count;
        SDL_UnlockMutex(e->queue_mutex);
        work(arg);SDL_AtomicSet(&e->host->asset_ready,1);
    }
}
static pxa_status_t desktop_fs_submit(void *context,pxa_fs_async_work_fn work,void *arg) {
    desktop_fs_executor_t *e=context;pxa_status_t status=PXA_STATUS_WOULD_BLOCK;
    SDL_LockMutex(e->queue_mutex);
    if(!e->stopping && e->count<2) {
        unsigned tail=(e->head+e->count)%2;e->work[tail]=work;e->context[tail]=arg;
        ++e->count;SDL_CondSignal(e->condition);status=PXA_STATUS_OK;
    }
    SDL_UnlockMutex(e->queue_mutex);return status;
}
static void desktop_fs_enter(void *context) {SDL_LockMutex(((desktop_fs_executor_t *)context)->backend_mutex);}
static void desktop_fs_leave(void *context) {SDL_UnlockMutex(((desktop_fs_executor_t *)context)->backend_mutex);}

static void asset_notify(void *context) {
    product_host_t *host = context;
    SDL_AtomicSet(&host->asset_ready, 1);
}
static int manifest_uses_service(const pxa_package_manifest_t *manifest,uint16_t service) {
    for (uint16_t c = 0; c < manifest->component_count; ++c)
        for (uint16_t s = 0; s < manifest->components[c].service_count; ++s)
            if (manifest->components[c].services[s].service == service)
                return 1;
    return 0;
}
static int manifest_has_music(const pxa_package_manifest_t *manifest) {
    for (uint32_t i=0;i<manifest->file_count;++i) {
        pxa_bytes_t path=manifest->files[i].path;
        if (path.size<4) continue;
        const uint8_t *suffix=path.data+path.size-4;
        if (suffix[0]=='.' && (suffix[1]=='o'||suffix[1]=='O') &&
            (suffix[2]=='g'||suffix[2]=='G') && (suffix[3]=='g'||suffix[3]=='G')) return 1;
    }
    return 0;
}

static size_t asset_setting(const char *name, size_t fallback, size_t maximum) {
    const char *value = getenv(name);
    char *end;
    unsigned long long parsed;
    if (!value || !*value) return fallback;
    errno = 0;
    parsed = strtoull(value, &end, 10);
    if (errno || *end || parsed > maximum) return fallback;
    return (size_t)parsed;
}

static pxa_status_t ime_input(void *context, uint64_t generation,
    uint16_t action, uint8_t layout, uint8_t language, uint32_t value, pxa_bytes_t text) {
    product_host_t *host = context;
    if (!host->ime_service || !host->ime_session || generation != host->ime_generation)
        return PXA_STATUS_WOULD_BLOCK;
    return pxa_ime_send(host->ime_service, host->ime_session, action, layout, language, value, text);
}
static void ime_focus_changed(void *context, uint64_t generation, bool active, bool required) {
    product_host_t *host = context;
    if (!required && (!active || !pxa_lvgl_ime_may_retain_provider(host->ime_keyboard)))
        host->ime_discard_provider=1;
    host->ime_generation = generation; host->ime_wanted = active;
    host->ime_required = required; host->ime_dirty = 1;
}
static pxa_status_t ime_present(void *context, const pxa_ime_frame_t *frame) {
    product_host_t *host = context;
    if (!frame) { host->ime_failed = 1; host->ime_dirty = 1; }
    return host->ime_keyboard ? pxa_lvgl_ime_present(host->ime_keyboard, host->ime_bound_generation, frame)
                              : PXA_STATUS_BAD_STATE;
}
static void ime_stop(product_host_t *host) {
    if (host->ime_service && host->ime_session) pxa_ime_end(host->ime_service, host->ime_session);
    host->ime_session = 0;
    if (host->ime_provider) {
        pxa_posix_ime_provider_close(host->ime_provider); host->ime_provider = NULL;
        fprintf(stderr,"PXA IME unloaded\n");
    }
    host->ime_component = PXA_COMPONENT_INVALID;
}
static void ime_pump(product_host_t *host) {
    bool loading=pxa_posix_ime_provider_loading(host->ime_provider);
    if (!host->ime_dirty && !loading) return;
    if (host->ime_wanted && !host->ime_failed && host->ime_required &&
        !pxa_lvgl_ime_loading_allowed(host->ime_keyboard)) return;
    bool dirty=host->ime_dirty; host->ime_dirty=0;
    if (host->ime_discard_provider || host->ime_failed) {
        ime_stop(host);
        host->ime_discard_provider=0;
    }
    if (!host->ime_wanted || host->ime_failed || !host->ime_required) {
        if (host->ime_session) pxa_ime_end(host->ime_service,host->ime_session);
        host->ime_session=0;
        pxa_lvgl_ime_provider_released(host->ime_keyboard,host->ime_generation);
        if (host->ime_keyboard && !pxa_lvgl_ime_active(host->ime_keyboard)) {
            pxa_lvgl_ime_destroy(host->ime_keyboard); host->ime_keyboard=NULL;
        }
        return;
    }
    if (!host->ime_directory || !host->ime_capabilities || !host->ime_profile) return;
    if (!host->ime_service) {
        host->ime_workspace = malloc(pxa_ime_service_workspace_size());
        pxa_ime_config_t config = {sizeof(config),host,ime_present};
        if (!host->ime_workspace || pxa_ime_service_init(host->ime_workspace,pxa_ime_service_workspace_size(),
            host->runtime,&config,&host->ime_service) != PXA_STATUS_OK ||
            pxa_ime_service_register(host->ime_service) != PXA_STATUS_OK) {
            free(host->ime_workspace); host->ime_workspace=NULL; host->ime_service=NULL;
            host->ime_failed = 1; (void)ime_present(host,NULL); return;
        }
    }
    if (dirty && host->ime_session) pxa_ime_end(host->ime_service, host->ime_session);
    if (dirty) { host->ime_session=0; host->ime_bound_generation=host->ime_generation; }
    pxa_status_t status=PXA_STATUS_OK;
    if (!host->ime_provider) {
        status=pxa_posix_ime_provider_open_begin(host->ime_installer,host->ime_directory,
            host->runtime,&host->engine_ops,host->ime_capabilities,host->ime_profile,&host->ime_provider);
        if (status==PXA_STATUS_OK) {
            pxa_lvgl_ime_provider_progress(host->ime_keyboard,host->ime_bound_generation,false);
            return;
        }
    }
    if (status==PXA_STATUS_OK && pxa_posix_ime_provider_loading(host->ime_provider)) {
        status=pxa_posix_ime_provider_finish_open(host->ime_provider);
        if (status==PXA_STATUS_OK) {
            pxa_lvgl_ime_provider_progress(host->ime_keyboard,host->ime_bound_generation,true);
            status=pxa_posix_ime_provider_start(host->ime_provider,++host->next_instance_id,&host->ime_component);
        }
        fprintf(stderr,"PXA IME load status=%d metadata_bytes=%zu\n",status,
            pxa_posix_ime_provider_metadata_bytes(host->ime_provider));
    }
    if (status==PXA_STATUS_OK && !host->ime_session) {
        status=pxa_ime_begin(host->ime_service,host->ime_component,0,&host->ime_session);
        if (status==PXA_STATUS_OK) status=pxa_ime_send(host->ime_service,host->ime_session,
            PXA_IME_RESET,PXA_IME_K26,PXA_IME_CHINESE,0,(pxa_bytes_t){0});
    }
    if (status!=PXA_STATUS_OK) {
        host->ime_failed=1; ime_stop(host);
        if (host->ime_keyboard) (void)pxa_lvgl_ime_present(host->ime_keyboard,host->ime_generation,NULL);
    }
}
static void ime_editor_focus(void *context, void *textarea, bool focused) {
    product_host_t *host = context;
    // A failed provider can leave the native fallback keyboard open. Closing
    // an editor must still dismiss it; only opening requires a working provider.
    if (!focused) {
        if (host->ime_keyboard && pxa_lvgl_ime_owns_textarea(textarea))
            pxa_lvgl_ime_close(host->ime_keyboard);
        return;
    }
    if (!host->ime_directory || host->ime_failed) return;
    if (focused) {
        char path[1536];
        const char *root=host->ime_preferences_root;
        if (root) {
            int n=snprintf(path,sizeof(path),"%s/input-method-preferences",root);
            if (n>0 && (size_t)n<sizeof(path))
                (void)pxa_posix_ime_preferences_read(path,&host->ime_config.preferences);
        }
        if (host->ime_keyboard) pxa_lvgl_ime_set_preferences(host->ime_keyboard,host->ime_config.preferences);
        if (!host->ime_keyboard) host->ime_keyboard = pxa_lvgl_ime_create(&host->ime_config);
        if (host->ime_keyboard) (void)pxa_lvgl_ime_focus(host->ime_keyboard,textarea);
    }
}

static void dispatch_component_events(product_host_t *host) {
    pxa_wamr_event_result_t result;
    if (host == NULL || host->engine == NULL || host->runtime == NULL ||
        host->exit_requested || SDL_AtomicGet(&host->home_requested) ||
        host->active_component == PXA_COMPONENT_INVALID || pxa_wamr_engine_busy(host->engine))
        return;
    if (host->ui_insets_pending) {
        pxa_ui_environment_t environment;
        pxa_window_snapshot_t snapshot;
        if (pxa_window_get_snapshot(host->window, host->active_component, &snapshot) == PXA_STATUS_OK &&
            pxa_ui_get_environment(host->ui, host->active_component, PXA_UI_PRIMARY_SURFACE, &environment) == PXA_STATUS_OK) {
            environment.width = host->width;
            environment.height = host->height;
            memcpy(environment.safe_insets, host->safe_insets, sizeof(host->safe_insets));
            memcpy(environment.corner_radii, host->corner_radii, sizeof(host->corner_radii));
            split_ui_insets(host->navigation_mode, &snapshot.system_bar_insets,
                environment.system_bar_insets, environment.system_gesture_insets);
            if (pxa_ui_update_environment(host->ui, host->active_component, &environment) == PXA_STATUS_OK)
                host->ui_insets_pending = 0;
        }
    }
    ime_pump(host);
    for (unsigned round = 0; round < 64; ++round) {
        int delivered = 0;
        pxa_status_t foreground_status;
        if (host->ime_session && host->ime_component != PXA_COMPONENT_INVALID) {
            pxa_status_t ime_status=pxa_wamr_engine_deliver_event_result(
                host->engine,host->runtime,host->ime_component,&result);
            if (ime_status==PXA_STATUS_OK) delivered=1;
            else if (ime_status!=PXA_STATUS_WOULD_BLOCK && ime_status!=PXA_STATUS_NOT_FOUND &&
                !(ime_status==PXA_STATUS_RESOURCE_LIMIT && !result.event_consumed))
                (void)ime_present(host,NULL);
        }
        pxsys_desktop_host_extensions_poll(host->host_extensions);
        SDL_AtomicSet(&host->asset_ready, 0);
        if (host->assets != NULL && pxa_assets_service_poll(host->assets))
            SDL_AtomicSet(&host->asset_ready, 1);
        if (host->audio != NULL) pxa_audio_service_poll(host->audio);
        if(host->fs)pxa_fs_service_poll(host->fs);
        if (host->sensor != NULL && pxa_sensor_has_active_subscriptions(host->sensor)) {
            pxa_component_t affected[PRODUCT_COMPONENTS];
            size_t count = 0;
            (void)pxa_sensor_poll(host->sensor, now_us(NULL), affected,
                                  PRODUCT_COMPONENTS, &count);
        }
        if (host->ipc != NULL) (void)pxa_ipc_flush(host->ipc);
        for (uint16_t index = 0; index < host->service_component_count;
             ++index) {
            if (pxa_wamr_engine_deliver_event_result(
                    host->engine, host->runtime,
                    host->service_components[index], &result) ==
                PXA_STATUS_OK) delivered = 1;
        }
        if (host->running_work_component != PXA_COMPONENT_INVALID &&
            pxa_wamr_engine_deliver_event_result(
                host->engine, host->runtime, host->running_work_component,
                &result) == PXA_STATUS_OK) delivered = 1;
        foreground_status=pxa_wamr_engine_deliver_event_result(
            host->engine,host->runtime,host->active_component,&result);
        if (result.cooperative_cancelled) {
            host->exit_requested = 1;
            return;
        }
        if (foreground_status == PXA_STATUS_OK) {
            delivered = 1;
            if (result.service == PXA_WINDOW_SERVICE_ID &&
                result.opcode == PXA_WINDOW_BACK_REQUESTED &&
                result.request_token == 0 && result.payload_size == 0 &&
                result.guest_result == 0)
                host->exit_requested = 1;
        } else if (result.event_consumed) {
            fprintf(stderr,"PXA foreground callback failed: status=%d service=%u opcode=%u guest=%d\n",
                foreground_status,result.service,result.opcode,result.guest_result);
        }
        if (!delivered) break;
    }
}

static void *ipc_allocate(void *context, size_t size) {
    (void)context;
    return malloc(size);
}

static void ipc_release(void *context, void *memory) {
    (void)context;
    free(memory);
}

static pxa_status_t resolve_ipc_endpoint(
    void *context, pxa_bytes_t name, pxa_component_t *provider) {
    product_host_t *host = context;
    if (host == NULL || host->manifest == NULL || host->coordinator == NULL ||
        provider == NULL) return PXA_STATUS_BAD_STATE;
    *provider = PXA_COMPONENT_INVALID;
    for (uint16_t index = 0; index < host->manifest->ipc_endpoint_count;
         ++index) {
        const pxa_package_ipc_endpoint_t *endpoint =
            &host->manifest->ipc_endpoints[index];
        uint64_t instance_id = 0;
        pxa_status_t status;
        if (endpoint->name.size != name.size ||
            memcmp(endpoint->name.data, name.data, name.size) != 0) continue;
        status = pxa_activation_find(host->coordinator,
                                     endpoint->component_id,
                                     &instance_id, provider);
        if (status == PXA_STATUS_OK) return status;
        if (status != PXA_STATUS_NOT_FOUND) return status;
        if (host->service_component_count >= PRODUCT_COMPONENTS - 1u)
            return PXA_STATUS_RESOURCE_LIMIT;
        status = pxa_activation_activate(host->coordinator,
                                         endpoint->component_id,
                                         ++host->next_instance_id, provider);
        if (status == PXA_STATUS_OK)
            host->service_components[host->service_component_count++] =
                *provider;
        return status;
    }
    return PXA_STATUS_NOT_FOUND;
}

static void sync_host_theme(product_host_t *host, pxa_lvgl_ui_t *adapter,
                            pxa_lvgl_ui_theme_t *adapter_theme) {
    pxa_ui_theme_snapshot_t theme;
    pxa_ui_environment_t environment;
    uint8_t scheme;
    if (host->host_theme == NULL ||
        host->theme_generation == host->host_theme->generation ||
        pxa_ui_get_theme(host->ui, &theme) != PXA_STATUS_OK)
        return;
    scheme = host->host_theme->effective_scheme == PXSYS_COLOR_SCHEME_DARK
                 ? PXA_UI_COLOR_SCHEME_DARK : PXA_UI_COLOR_SCHEME_LIGHT;
    map_host_theme(host->host_theme, adapter_theme->rgba);
    if (adapter != NULL)
        (void)pxa_lvgl_ui_set_theme(adapter, adapter_theme);
    memcpy(theme.rgba, adapter_theme->rgba, sizeof(theme.rgba));
    theme.color_scheme = scheme;
    theme.generation++;
    if (theme.generation == 0) theme.generation = 1;
    if (pxa_ui_update_theme(host->ui, &theme) != PXA_STATUS_OK) return;
    if (host->active_component != PXA_COMPONENT_INVALID &&
        pxa_ui_get_environment(host->ui, host->active_component,
                               PXA_UI_PRIMARY_SURFACE,
                               &environment) == PXA_STATUS_OK &&
        environment.color_scheme != scheme) {
        environment.color_scheme = scheme;
        (void)pxa_ui_update_environment(host->ui, host->active_component,
                                        &environment);
    }
    host->theme_generation = host->host_theme->generation;
    dispatch_component_events(host);
}

#include "desktop_capture.inc"

static pxa_status_t window_apply(void *context, const pxa_window_configuration_t *config);

static void product_focus_changed(void *context, bool focused) {
    product_host_t *host = context;
    if (host == NULL || host->focused == (uint8_t)focused) return;
    host->focused = focused ? 1u : 0u;
    pxa_bluetooth_service_set_foreground(host->bluetooth,
        focused ? host->active_component : PXA_COMPONENT_INVALID);
    pxa_window_configuration_t configuration;
    if (host->window && host->active_component != PXA_COMPONENT_INVALID &&
        pxa_window_get_configuration(host->window, host->active_component,
                                    &configuration) == PXA_STATUS_OK)
        (void)window_apply(host, &configuration);
    pxsys_desktop_host_extensions_foreground(host->host_extensions,
        focused ? host->active_component : PXA_COMPONENT_INVALID);
    if (!focused && host->capture) desktop_capture_close(host,host->capture->id);
    if (!focused && host->ime_keyboard) pxa_lvgl_ime_close(host->ime_keyboard);
    host->pending_lifecycle = host->focused;
    if (host->clock_period_us != 0)
        host->next_clock_tick_us =
            now_us(NULL) + host->clock_period_us;
    if (host->audio_device != 0)
        SDL_PauseAudioDevice(host->audio_device, !focused);
}

static void product_request_exit(void *context) {
    product_host_t *host = context;
    if (host != NULL) host->exit_requested = 1;
}

bool pxsys_product_simulator_request_back(void *runner) {
    product_host_t *host = runner;
    if (host == NULL || !host->focused) return false;
    SDL_AtomicSet(&host->back_requested, 1);
    return true;
}

bool pxsys_product_simulator_volume_key(void *runner, uint32_t key) {
    product_host_t *host = runner;
    if (host == NULL || !host->focused || key < PXA_UI_KEY_VOLUME_UP ||
        key > PXA_UI_KEY_VOLUME_DOWN_RELEASED ||
        !pxa_ui_accepts_event(host->ui, host->active_component,
                             PXA_UI_PRIMARY_SURFACE, 1u, PXA_UI_EVENT_KEY)) return false;
    return pxsys_volume_key_push(&host->volume_events, key);
}

static void dispatch_volume_keys(product_host_t *host) {
    uint32_t key;
    while ((key = pxsys_volume_key_front(&host->volume_events)) != 0) {
        if (host->focused && pxa_ui_accepts_event(host->ui, host->active_component,
                PXA_UI_PRIMARY_SURFACE, 1u, PXA_UI_EVENT_KEY)) {
            const uint8_t bytes[4] = {(uint8_t)key, 0, 0, 0};
            if (pxa_ui_queue_event(host->ui, host->active_component,
                    PXA_UI_PRIMARY_SURFACE, 1u, PXA_UI_EVENT_KEY,
                    PXA_UI_EVENT_FLAG_RELIABLE, now_us(NULL), bytes, sizeof(bytes)) != PXA_STATUS_OK)
                return; // Preserve the queue head and retry after mailbox drain.
        }
        pxsys_volume_key_pop(&host->volume_events);
    }
}

static void dispatch_lifecycle(product_host_t *host) {
    uint8_t state;
    if (host == NULL || host->pending_lifecycle > 1u ||
        host->active_component == PXA_COMPONENT_INVALID) return;
    state = host->pending_lifecycle;
    if (pxa_event_post_message(host->runtime, host->active_component,
                               PRODUCT_LIFECYCLE_SERVICE,
                               PRODUCT_LIFECYCLE_EVENT, 0,
                               (pxa_bytes_t){&state, sizeof(state)}, 0,
                               UINT64_C(0x001100008005)) == PXA_STATUS_OK) {
        host->pending_lifecycle = 2u;
        dispatch_component_events(host);
    }
}

static void dispatch_controller(product_host_t *host, desktop_controller_t *input,
    uint32_t *previous, uint64_t *refreshed) {
    const int axes_client = pxa_ui_accepts_event(host->ui, host->active_component,
        PXA_UI_PRIMARY_SURFACE, 1, PXA_UI_EVENT_CONTROLLER_AXES);
    const uint32_t buttons = desktop_controller_poll(input, host->focused, !axes_client);
    const uint64_t now = now_us(NULL);
    uint8_t value[8] = {0, 1, 0, 0};
    if (host->media_root && desktop_media_import_controller(host->media_root,buttons,now)) {
        *previous=buttons; *refreshed=now; return;
    }
    if (axes_client) {
        uint8_t axes[12] = {0};
        if (input->pad && host->focused) {
            for (unsigned i = 0; i < 4; ++i) {
                SDL_GameControllerAxis axis = (SDL_GameControllerAxis)(SDL_CONTROLLER_AXIS_LEFTX+i);
                if (SDL_GameControllerGetBindForAxis(input->pad,axis).bindType != SDL_CONTROLLER_BINDTYPE_NONE) {
                    axes[1] |= 1u << (i/2);
                    pxa_write_u16(axes+4+2*i,(uint16_t)SDL_GameControllerGetAxis(input->pad,axis));
                }
            }
        }
        if ((memcmp(input->sent_axes,axes,sizeof(axes)) || (axes[1] && now-input->axes_refresh>250000)) &&
            pxa_ui_queue_event(host->ui,host->active_component,PXA_UI_PRIMARY_SURFACE,1,
                PXA_UI_EVENT_CONTROLLER_AXES,PXA_UI_EVENT_FLAG_COALESCIBLE,now,axes,sizeof(axes))==PXA_STATUS_OK) {
            memcpy(input->sent_axes,axes,sizeof(axes)); input->axes_refresh=now;
        }
    }
    if (buttons == *previous && now-*refreshed < 50000) return;
    if (!pxa_ui_accepts_event(host->ui, host->active_component,
            PXA_UI_PRIMARY_SURFACE, 1, PXA_UI_EVENT_CONTROLLER_STATE)) return;
    pxa_write_u32(value+4, buttons);
    if (pxa_ui_queue_event(host->ui, host->active_component,
            PXA_UI_PRIMARY_SURFACE, 1, PXA_UI_EVENT_CONTROLLER_STATE,
            PXA_UI_EVENT_FLAG_COALESCIBLE, now, value, sizeof(value)) == PXA_STATUS_OK) {
        *previous = buttons; *refreshed = now;
    }
}

/* Consume a short event/presentation chain in one UI turn. This avoids adding
 * a full simulator-loop delay between a Guest frame submission and scanout. */
static int drain_surface_updates(product_host_t *host) {
    uint8_t round;
    if (host == NULL || host->surfaces == NULL) return 0;
    for (round = 0; round < 4; ++round) {
        const int presented = surface_process_pending(host);
        int32_t released;
        released = pxa_surface_service_flush_releases(host->surfaces);
        /* The current callback can still own the mailbox event. Keep the
         * release queued until its event-port wait has consumed that event. */
        if (released == PXA_STATUS_BUSY) return 0;
        if (released < 0) {
            fprintf(stderr, "PXA surface release status=%d\n", (int)released);
            return -1;
        }
        if (released > 0) dispatch_component_events(host);
        if (!presented && released == 0) break;
    }
    return 0;
}

static void dispatch_clock_tick(product_host_t *host) {
    uint64_t now;
    uint64_t period_us;
    uint8_t payload[8];
    pxa_status_t status;
    if (host == NULL || host->runtime == NULL ||
        host->active_component == PXA_COMPONENT_INVALID ||
        host->clock_period_us == 0 || !host->focused)
        return;
    now = now_us(NULL);
    if (now < host->next_clock_tick_us) return;
    period_us = host->clock_period_us;
    /* Keep the cadence anchored to its original deadline. Re-basing on
     * `now` makes ordinary scheduler jitter accumulate into a slower clock. */
    do {
        host->next_clock_tick_us += period_us;
    } while (host->next_clock_tick_us <= now);
    pxa_write_u64(payload, now);
    status = pxa_event_post_message(host->runtime, host->active_component,
                                    PRODUCT_CLOCK_SERVICE, PRODUCT_CLOCK_TICK, 0,
                                    (pxa_bytes_t){payload, sizeof(payload)}, 0,
                                    UINT64_C(0x000400008001));
    if (status == PXA_STATUS_OK)
        dispatch_component_events(host);
}

static uint32_t limit_delay_to_clock_deadline(const product_host_t *host,
                                              uint32_t delay_ms) {
    uint64_t remaining_us;
    uint32_t clock_delay_ms;
    if (host == NULL || !host->focused || host->clock_period_us == 0 ||
        host->next_clock_tick_us == 0)
        return delay_ms;
    {
        const uint64_t now = now_us(NULL);
        if (now >= host->next_clock_tick_us) return 1;
        remaining_us = host->next_clock_tick_us - now;
    }
    clock_delay_ms = (uint32_t)((remaining_us + 999u) / 1000u);
    if (clock_delay_ms == 0) clock_delay_ms = 1;
    return clock_delay_ms < delay_ms ? clock_delay_ms : delay_ms;
}

static void ui_event(uint32_t surface, uint32_t node, pxa_ui_event_kind_t kind,
                     uint16_t flags, const void *value, size_t value_size,
                     void *context) {
    product_host_t *host = context;
    if (host == NULL || host->ui == NULL ||
        host->active_component == PXA_COMPONENT_INVALID)
        return;
    if (pxa_ui_queue_event(host->ui, host->active_component, surface, node,
                           kind, flags, now_us(NULL), value, value_size) ==
        PXA_STATUS_OK)
        dispatch_component_events(host);
}

static pxa_status_t window_apply(void *context,
                                 const pxa_window_configuration_t *config) {
    product_host_t *host = context;
    if (host == NULL || config == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    uint8_t rotation;
    if (!pxa_display_resolve_rotation(host->native_width, host->native_height,
            0, host->display_rotation,
            host->focused ? config->orientation_preference : PXA_ORIENTATION_SYSTEM,
            15, &rotation))
        return PXA_STATUS_UNSUPPORTED;
    if (rotation != host->display_rotation) {
        pxsys_pxadb_control_cancel_pointers(host->native_control);
        /* Cancel every old pointer before changing its coordinate space. SDL
         * presents the logical viewport, just as a turned handheld emulator. */
        for (lv_indev_t *input = lv_indev_get_next(NULL); input; input = lv_indev_get_next(input))
            if (lv_indev_get_display(input) == host->display)
                lv_indev_reset(input, NULL);
        host->width = pxa_display_logical_width(host->native_width, host->native_height, rotation);
        host->height = pxa_display_logical_height(host->native_width, host->native_height, rotation);
        for (unsigned i = 0; i < 4; ++i) {
            host->safe_insets[i] = host->native_safe_insets[(i + rotation) % 4];
            host->corner_radii[i] = host->native_corner_radii[(i + rotation) % 4];
        }
        host->display_rotation = rotation;
        lv_display_set_resolution(host->display, (int32_t)host->width, (int32_t)host->height);
        lv_obj_invalidate(lv_display_get_screen_active(host->display));
    }
    if (host->active_component != PXA_COMPONENT_INVALID) {
        pxa_window_snapshot_t snapshot;
        if (pxa_window_get_snapshot(host->window, host->active_component,
                                    &snapshot) == PXA_STATUS_OK) {
            snapshot.logical_width = snapshot.pixel_width = host->width;
            snapshot.logical_height = snapshot.pixel_height = host->height;
            snapshot.native_width = host->native_width;
            snapshot.native_height = host->native_height;
            snapshot.rotation = host->display_rotation;
            snapshot.supported_rotations = 15;
            snapshot.orientation = pxa_display_shape(host->width, host->height);
            snapshot.safe_insets = (pxa_window_insets_t){
                host->safe_insets[3], host->safe_insets[0],
                host->safe_insets[1], host->safe_insets[2]};
            snapshot.system_bar_insets.top =
                config->status_bar_mode != PXA_WINDOW_BAR_VISIBLE
                    ? 0u : host->host_bar_insets.top;
            snapshot.system_bar_insets.bottom =
                host->navigation_mode == 2u && config->navigation_bar_mode != PXA_WINDOW_BAR_VISIBLE
                    ? 0u : host->host_bar_insets.bottom;
            (void)pxa_window_update_snapshot(host->window,
                                              host->active_component, &snapshot);
            host->ui_insets_pending = 1;
        }
    }
    if (host->window_changed != NULL) {
        pxa_window_configuration_t visible = *config;
        if (!host->focused) visible.orientation_preference = PXA_ORIENTATION_SYSTEM;
        host->window_changed(host->window_context, &visible);
    }
    return PXA_STATUS_OK;
}

static pxa_status_t prepare_start(void *context, pxa_component_t component,
                                  uint64_t instance_id, uint8_t kind) {
    product_host_t *host = context;
    pxa_window_backend_t window_backend = {0};
    pxa_window_snapshot_t snapshot = {0};
    pxa_status_t status;
    if (host == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    if (host->ime_provider) {
        uint8_t config[20]; size_t size;
        status = pxa_posix_ime_provider_prepare(host->ime_provider, instance_id, component, config, sizeof(config), &size);
        if (status != PXA_STATUS_NOT_FOUND) return status == PXA_STATUS_OK ?
            pxa_wamr_engine_set_config(host->engine, instance_id, (pxa_bytes_t){config,size}) : status;
    }
    if (kind == PXA_COMPONENT_KIND_SERVICE ||
        kind == PXA_COMPONENT_KIND_JOB) return PXA_STATUS_OK;
    if (kind != PXA_COMPONENT_KIND_UI) return PXA_STATUS_UNSUPPORTED;
    window_backend.struct_size = sizeof(window_backend);
    window_backend.context = host;
    window_backend.apply = window_apply;
    window_backend.show_toast = window_toast;
    status = pxa_window_bind(host->window, component, &window_backend);
    if (status != PXA_STATUS_OK) return status;
    status = pxa_ui_bind(host->ui, component, &host->ui_backend);
    if (status != PXA_STATUS_OK) return status;
    snapshot.logical_width = host->width;
    snapshot.logical_height = host->height;
    snapshot.pixel_width = host->width;
    snapshot.pixel_height = host->height;
    snapshot.native_width = host->native_width;
    snapshot.native_height = host->native_height;
    snapshot.rotation = host->display_rotation;
    snapshot.supported_rotations = 15;
    snapshot.orientation = pxa_display_shape(host->width, host->height);
    snapshot.density_numerator = 1;
    snapshot.density_denominator = 1;
    snapshot.safe_insets.left = host->safe_insets[3];
    snapshot.safe_insets.top = host->safe_insets[0];
    snapshot.safe_insets.right = host->safe_insets[1];
    snapshot.safe_insets.bottom = host->safe_insets[2];
    snapshot.system_bar_insets.left = host->host_bar_insets.left;
    snapshot.system_bar_insets.top = host->host_bar_insets.top;
    snapshot.system_bar_insets.right = host->host_bar_insets.right;
    snapshot.system_bar_insets.bottom = host->host_bar_insets.bottom;
    snapshot.focused = host->focused;
    status = pxa_window_update_snapshot(host->window, component, &snapshot);
    if (status != PXA_STATUS_OK) return status;
    host->active_component = component;
    pxa_bluetooth_service_set_foreground(host->bluetooth,
        host->focused ? component : PXA_COMPONENT_INVALID);
    return PXA_STATUS_OK;
}

/* Visual integration tests can fix Clock NOW without changing frame pacing. */
#ifndef PXSYS_CLOCK_NOW_US
#define PXSYS_CLOCK_NOW_US() now_us(NULL)
#endif

static pxa_status_t product_configure_clock(void *context, pxa_component_t component,
                                             uint32_t period_us) {
    product_host_t *host = context;
    uint64_t now = now_us(NULL);
    (void)component;
    if (now > UINT64_MAX - period_us) return PXA_STATUS_INVALID_ARGUMENT;
    host->clock_period_us = period_us;
    host->next_clock_tick_us = period_us ? now + period_us : 0;
    return PXA_STATUS_OK;
}

static pxa_status_t clock_control(void *context, pxa_runtime_t *runtime,
                                  pxa_component_t component,
                                  const pxa_message_view_t *message) {
    product_host_t *host = context;
    uint16_t wire_profile = 0;
    if (host == NULL || message == NULL || component != host->active_component)
        return PXA_STATUS_BAD_STATE;
    if (message->opcode == PXA_CLOCK_LIMITS || message->opcode == PXA_CLOCK_CONFIGURE) {
        const pxa_clock_timing_backend_t timing = {
            {1000u, 60000000u, 1u, 1000u,
             PXA_CLOCK_TIMING_COALESCED | PXA_CLOCK_TIMING_FOREGROUND},
            host, product_configure_clock};
        return pxa_clock_timing_control(runtime, component, message, &timing);
    }
    if (message->opcode == PXA_CLOCK_WALL_TIME)
        return pxa_posix_clock_control(runtime, component, message, now_us(NULL));
    if (message->opcode == PRODUCT_CLOCK_NOW) {
        uint8_t result[8];
        pxa_status_t status;
        if (message->request_token == 0 || message->payload.size != 0)
            return PXA_STATUS_INVALID_ARGUMENT;
        status = pxa_component_wire_profile(runtime, component, &wire_profile);
        if (status != PXA_STATUS_OK) return status;
        if (wire_profile == 1) {
            status = pxa_request_begin_reserved(
                runtime, component, message->request_token,
                PRODUCT_CLOCK_SERVICE, PRODUCT_CLOCK_NOW, 0,
                sizeof(result));
            if (status != PXA_STATUS_OK) return status;
            status = pxa_request_commit(runtime, component,
                                        message->request_token);
            if (status == PXA_STATUS_OK) {
                pxa_write_u64(result, PXSYS_CLOCK_NOW_US());
                status = pxa_request_complete(runtime, component,
                                              message->request_token,
                                              PXA_STATUS_OK, result,
                                              sizeof(result));
            }
            return status;
        }
        {
            uint8_t payload[12];
            pxa_write_u32(payload, PXA_STATUS_OK);
            pxa_write_u64(payload + 4, PXSYS_CLOCK_NOW_US());
            return pxa_event_post_message(
                runtime, component, PRODUCT_CLOCK_SERVICE,
                PRODUCT_CLOCK_NOW_RESULT, message->request_token,
                (pxa_bytes_t){payload, sizeof(payload)}, 1, 0);
        }
    }
    if (message->opcode != 1 || message->request_token != 0 ||
        message->payload.size != 2)
        return PXA_STATUS_UNSUPPORTED;
    {
        uint16_t period_ms = pxa_read_u16(message->payload.data);
        if (period_ms != 0 && (period_ms < 16 || period_ms > 1000))
            return PXA_STATUS_INVALID_ARGUMENT;
        return product_configure_clock(host, component, (uint32_t)period_ms * 1000u);
    }
    return PXA_STATUS_OK;
}

/* The desktop Host can browse Store without an ESP package store. Lists are
 * empty; install, launch and removal complete as unsupported so the Guest
 * receives a real Core v1 completion instead of waiting indefinitely. */
static pxa_status_t store_installer_sim_control(
    void *context, pxa_runtime_t *runtime, pxa_component_t component,
    const pxa_message_view_t *message) {
    pxa_status_t status;
    uint8_t empty_count = 0;
    const int list = message != NULL &&
        (message->opcode == 4u || message->opcode == 5u);
    (void)context;
    if (message == NULL || message->request_token == 0 ||
        message->opcode < 1u ||
        (list && message->payload.size != 0))
        return PXA_STATUS_INVALID_ARGUMENT;
    status = pxa_request_begin_reserved(runtime, component, message->request_token,
                                        PXA_STORE_INSTALLER_SERVICE_ID,
                                        message->opcode, 0, list ? 1u : 0u);
    if (status != PXA_STATUS_OK) return status;
    status = pxa_request_commit(runtime, component, message->request_token);
    if (status != PXA_STATUS_OK) return status;
    return pxa_request_complete(runtime, component, message->request_token,
                                list ? PXA_STATUS_OK : PXA_STATUS_UNSUPPORTED,
                                list ? &empty_count : NULL, list ? 1u : 0u);
}

static void audio_release_sound(product_sound_voice_t *sound);
/* Called only while SDL serializes the callback and control/decoder updates. */
static void audio_finish_music_locked(product_host_t *host,pxa_status_t status) {
    if (!host->music_session) return;
    pxa_audio_playback_finish(&host->music_events,host->music_token,
        status ? PXA_AUDIO_PLAYBACK_ERROR : PXA_AUDIO_PLAYBACK_ENDED,status);
    host->music_session=0;
    if (status) host->music_count=0;
    SDL_AtomicSet(&host->asset_ready,1);
}
static void audio_callback(void *context, uint8_t *stream, int bytes) {
    product_host_t *host = context;
    int16_t *output = (int16_t *)stream;
    int samples = bytes / (int)sizeof(*output);
    pxa_audio_mixer_render(&host->audio_mixer, output, (size_t)samples);
    uint32_t music_available=0;
    if (host->music_session && !host->music_paused)
        music_available=pxa_audio_buffer_take(&host->music_buffer,host->music_count,(uint32_t)samples,host->music_finished);
    for (int index = 0; index < samples; ++index) {
        int32_t mixed = 0;
        int32_t target_gain = 0;
        int32_t source_target = 0;
        mixed = output[index];
        if (host->music_session && !host->music_paused) {
            if ((uint32_t)index < music_available) {
                host->music_last_sample = host->music_ring[host->music_read];
                host->music_read = (host->music_read + 1u) % 8192u;
                --host->music_count;
                source_target = 32768;
                target_gain = host->music_gain_q15;
            } else if (host->music_finished && !host->music_count) {
                audio_finish_music_locked(host,host->music_error);
            }
        }
        if (host->music_output_gain_q15 < target_gain) {
            host->music_output_gain_q15 += 256;
            if (host->music_output_gain_q15 > target_gain)
                host->music_output_gain_q15 = target_gain;
        } else if (host->music_output_gain_q15 > target_gain) {
            host->music_output_gain_q15 -= 256;
            if (host->music_output_gain_q15 < target_gain)
                host->music_output_gain_q15 = target_gain;
        }
        if (host->music_source_gain_q15 < source_target) {
            host->music_source_gain_q15 += 512;
            if (host->music_source_gain_q15 > source_target)
                host->music_source_gain_q15 = source_target;
        } else if (host->music_source_gain_q15 > source_target) {
            host->music_source_gain_q15 -= 512;
            if (host->music_source_gain_q15 < source_target)
                host->music_source_gain_q15 = source_target;
        }
        mixed += (((int32_t)host->music_last_sample *
                   host->music_source_gain_q15) >> 15) *
                 host->music_output_gain_q15 >> 15;
        for (size_t voice = 0; voice < PRODUCT_AUDIO_SOUND_VOICES; ++voice) {
            product_sound_voice_t *sound = &host->sound_voices[voice];
            mixed += pxa_audio_sound_render(sound);
        }
        output[index] = pxa_audio_output_limit(mixed);
    }
}

static int audio_voice(product_host_t *host, uint64_t session) {
    if (!session) return -1;
    for (unsigned i = 0; i < PXA_AUDIO_MIXER_VOICES; ++i)
        if (host->audio_sessions[i] == session) return (int)i;
    return -1;
}

static pxa_status_t audio_open(void *context, uint16_t usage,
                               pxa_audio_format_t *format, uint64_t *session) {
    product_host_t *host = context;
    SDL_AudioSpec desired = {0};
    if (usage != PXA_AUDIO_USAGE_MEDIA || format == NULL || session == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    if (host->audio_device == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        return PXA_STATUS_INTERNAL;
    if (host->audio_device == 0) {
        desired.freq = 16000;
        desired.format = AUDIO_S16SYS;
        desired.channels = 1;
        desired.samples = 512;
        desired.callback = audio_callback;
        desired.userdata = host;
        host->audio_device = SDL_OpenAudioDevice(NULL, 0, &desired, NULL, 0);
        if (host->audio_device == 0) {
            fprintf(stderr, "PXA audio output unavailable: %s\n", SDL_GetError());
            return PXA_STATUS_INTERNAL;
        }
        SDL_PauseAudioDevice(host->audio_device, !host->focused);
    }
    format->sample_rate = 16000;
    format->channels = 1;
    format->frame_ms = 20;
    SDL_LockAudioDevice(host->audio_device);
    for (unsigned i = 0; i < PXA_AUDIO_MIXER_VOICES; ++i) {
        if (host->audio_sessions[i]) continue;
        if (++host->audio_next_session == 0) ++host->audio_next_session;
        host->audio_sessions[i] = *session = host->audio_next_session;
        pxa_audio_mixer_reset(&host->audio_mixer.voices[i]);
        SDL_UnlockAudioDevice(host->audio_device);
        return PXA_STATUS_OK;
    }
    SDL_UnlockAudioDevice(host->audio_device);
    return PXA_STATUS_RESOURCE_LIMIT;
    return PXA_STATUS_OK;
}

/* PCM uses the source clock; the shared mixer converts to the SDL mono sink. */
static pxa_status_t audio_open_pcm(void *context, const pxa_audio_format_t *source,
    pxa_audio_pcm_info_t *info, uint64_t *session) {
    if (!source || !info || !session || source->frame_ms != 20 ||
        source->sample_rate < 8000 || source->sample_rate > 48000 ||
        (source->channels != 1 && source->channels != 2))
        return PXA_STATUS_INVALID_ARGUMENT;
    pxa_audio_format_t sink;
    pxa_status_t status = audio_open(context, PXA_AUDIO_USAGE_MEDIA, &sink, session);
    if (status) return status;
    product_host_t *host = context;
    int voice = audio_voice(host, *session);
    SDL_LockAudioDevice(host->audio_device);
    status = pxa_audio_mixer_configure(&host->audio_mixer.voices[voice],
        source->sample_rate, source->channels, sink.sample_rate);
    if (!status) *info = (pxa_audio_pcm_info_t){sink.sample_rate,
        4u * (source->sample_rate / 50u), sink.channels};
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}

static pxa_status_t audio_open_pcm_buffered(void *context, const pxa_audio_format_t *format,
    pxa_audio_pcm_info_t *info, uint64_t *session) {
    pxa_status_t status = audio_open_pcm(context, format, info, session);
    if (status) return status;
    product_host_t *host = context;
    SDL_LockAudioDevice(host->audio_device);
    for (unsigned i=0; i<PXA_AUDIO_MIXER_VOICES; ++i) if(host->audio_sessions[i]==*session) {
        status=pxa_audio_mixer_buffered(&host->audio_mixer.voices[i]);
        info->queue_frames=host->audio_mixer.voices[i].queue_limit*(format->sample_rate/50u);
        break;
    }
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}

static pxa_status_t audio_commit(void *context, uint64_t session,
                                  const pxa_audio_graph_t *graph) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status = pxa_audio_mixer_commit(&host->audio_mixer.voices[voice], graph);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}
static pxa_status_t audio_submit(void *context, uint64_t session,
                                  const uint8_t *pcm, size_t size) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status = pxa_audio_mixer_write(&host->audio_mixer.voices[voice], pcm, size);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}
static pxa_status_t audio_play_tone(void *context, uint64_t session,
                                     const pxa_audio_tone_t *tone) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status = pxa_audio_mixer_tone(&host->audio_mixer.voices[voice], tone);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}

static pxa_status_t audio_play_effect(void *context, uint64_t session,
    const pxa_audio_tone_t *tones, size_t count, uint8_t track) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status = pxa_audio_mixer_effect(&host->audio_mixer.voices[voice], tones, count, track);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}
static pxa_status_t audio_stop_effect(void *context, uint64_t session, uint8_t track) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status = pxa_audio_mixer_stop_effect(&host->audio_mixer.voices[voice], track);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}

typedef struct {
    product_host_t *host;
    uint64_t token;
    pxa_asset_stream_t stream;
    pxa_posix_asset_input_t file;
    pxa_asset_input_t raw;
    uint64_t io_us; /* Worker-only: subtract callback I/O from codec wall time. */
} product_music_input_t;

static int music_input_cancelled(void *context) {
    product_music_input_t *input=context;
    if (SDL_AtomicGet(&input->host->music_stop)) return 1;
    SDL_LockAudioDevice(input->host->audio_device);
    int cancelled=input->token!=input->host->music_token;
    SDL_UnlockAudioDevice(input->host->audio_device);
    return cancelled;
}
static pxa_status_t music_input_load(void *context,const pxa_asset_block_t *block,
    uint8_t *buffer,size_t capacity) {
    product_music_input_t *input=context;
    uint64_t started=now_us(NULL);
    pxa_status_t status=pxa_posix_asset_select_range(&input->file,block->offset,block->bytes);
    if (!status) status=pxa_asset_load_block(block,&input->raw,buffer,capacity);
    input->io_us+=now_us(NULL)-started;
    return status;
}
static void music_input_close(product_music_input_t *input) {
    pxa_posix_asset_close(&input->file);
    if (input->host) {
        SDL_LockAudioDevice(input->host->audio_device);
        input->host->music_read_bytes+=input->stream.read_bytes;
        input->host->music_read_calls+=input->stream.read_calls;
        SDL_UnlockAudioDevice(input->host->audio_device);
    }
    memset(&input->stream,0,sizeof(input->stream));
}
static pxa_status_t music_input_open(product_music_input_t *input,product_host_t *host,
    uint64_t token,const pxa_asset_block_map_t *map) {
    input->host=host; input->token=token;
    pxa_status_t status=pxa_posix_asset_open(&input->file,host->package_root,
        map->info.path,map->info.stored_bytes,&input->raw);
    input->file.gate=host->storage_gate; input->file.storage_lane=PXA_STORAGE_MUSIC;
    input->file.cancel_context=input; input->file.cancelled=music_input_cancelled;
    if (!status) status=pxa_asset_stream_init(&input->stream,map,
        input,music_input_load,music_input_cancelled);
    return status;
}
static size_t music_vorbis_read(void *output,size_t size,size_t count,void *context) {
    product_music_input_t *input=context;
    if (!size || count>SIZE_MAX/size) return 0;
    size_t total=0, wanted=size*count;
    while (total<wanted) {
        size_t bytes=0;
        if (pxa_asset_stream_read(&input->stream,(uint8_t*)output+total,wanted-total,&bytes) || !bytes) break;
        total+=bytes;
    }
    return total/size;
}
static int music_input_seek(void *context,int64_t offset,int whence) {
    product_music_input_t *input=context;
    uint32_t base;
    if (whence==SEEK_SET) base=0;
    else if (whence==SEEK_CUR) base=input->stream.position;
    else if (whence==SEEK_END) base=input->stream.map.info.stored_bytes;
    else return -1;
    if (offset<-(int64_t)base || offset>(int64_t)input->stream.map.info.stored_bytes-base) return -1;
    return pxa_asset_stream_seek(&input->stream,(uint32_t)((int64_t)base+offset)) ? -1 : 0;
}
static int music_vorbis_seek(void *context,ogg_int64_t offset,int whence) {
    return music_input_seek(context,offset,whence);
}
static long music_vorbis_tell(void *context) {
    product_music_input_t *input=context;
#if LONG_MAX < UINT32_MAX
    if (input->stream.position>LONG_MAX) return -1;
#endif
    return (long)input->stream.position;
}
static int music_opus_read(void *context,unsigned char *output,int capacity) {
    product_music_input_t *input=context; size_t count=0;
    if (capacity<0 || pxa_asset_stream_read(&input->stream,output,(size_t)capacity,&count)) return -1;
    return (int)count;
}
static int music_opus_seek(void *context,opus_int64 offset,int whence) {
    return music_input_seek(context,offset,whence);
}
static opus_int64 music_opus_tell(void *context) {
    return ((product_music_input_t*)context)->stream.position;
}

/* All decoder/file I/O runs on this worker. SDL's callback only consumes a
 * bounded ring; a long music file does not increase resident PCM memory. */
static void audio_music_publish_locked(product_host_t *host,uint64_t token) {
    if (pxa_audio_buffer_publish(&host->music_buffer,host->music_count,host->music_finished)) {
        pxa_audio_playback_ready(&host->music_events,token);
        uint64_t elapsed=now_us(NULL)-host->music_accepted_us;
        if (elapsed>host->music_ready_max_us) host->music_ready_max_us=elapsed;
        SDL_AtomicSet(&host->asset_ready,1);
    }
}
static int audio_music_worker(void *context) {
    product_host_t *host = context;
    OggVorbis_File file;
    OggOpusFile *opus = NULL;
    SDL_AudioStream *converter = NULL;
    product_music_input_t source={0}; source.file.fd=-1;
    uint64_t token = 0;
    int opened = 0, eof = 0, loop = 0;
    int16_t input[2048];
    int16_t output[2048];
    while (!SDL_AtomicGet(&host->music_stop)) {
        pxa_asset_block_map_t map;
        int pending, paused;
        uint64_t requested;
        uint32_t room;
        SDL_LockAudioDevice(host->audio_device);
        requested = host->music_token;
        pending = host->music_pending;
        paused = host->music_paused;
        room = 8192u - host->music_count;
        if (pending) {
            map=host->music_map;
            loop = host->music_loop;
            host->music_pending = 0;
        }
        SDL_UnlockAudioDevice(host->audio_device);
        if (requested != token || pending) {
            if (opened) ov_clear(&file);
            if (opus) { op_free(opus); opus = NULL; }
            if (converter) SDL_FreeAudioStream(converter);
            music_input_close(&source);
            opened = 0; converter = NULL; eof = 0; token = requested;
        }
        if (pending) {
            pxa_status_t status=music_input_open(&source,host,token,&map);
            const ov_callbacks vorbis_callbacks={music_vorbis_read,music_vorbis_seek,NULL,music_vorbis_tell};
            const OpusFileCallbacks opus_callbacks={music_opus_read,music_opus_seek,music_opus_tell,NULL};
            if (!status && map.info.encoding==PXA_ASSET_ENCODING_OGG_VORBIS &&
                ov_open_callbacks(&source,&file,NULL,0,vorbis_callbacks)==0) {
                opened = 1;
                vorbis_info *info = ov_info(&file, -1);
                if (info && info->channels >= 1 && info->channels <= 2 &&
                    info->rate >= 8000 && info->rate <= 96000) {
                    converter = SDL_NewAudioStream(AUDIO_S16SYS, (uint8_t)info->channels,
                        (int)info->rate, AUDIO_S16SYS, 1, 16000);
                    if (!converter) status=PXA_STATUS_RESOURCE_LIMIT;
                } else status=PXA_STATUS_UNSUPPORTED;
            }
            if (!status && map.info.encoding==PXA_ASSET_ENCODING_OGG_OPUS) {
                int error = 0;
                opus = op_open_callbacks(&source,&opus_callbacks,NULL,0,&error);
                if (opus && op_channel_count(opus,-1)>=1 && op_channel_count(opus, -1) <= 2) {
                    converter = SDL_NewAudioStream(AUDIO_S16SYS, 2, 48000,
                                                   AUDIO_S16SYS, 1, 16000);
                    if (!converter) status=PXA_STATUS_RESOURCE_LIMIT;
                } else if (opus) status=PXA_STATUS_UNSUPPORTED;
            }
            if (!converter) {
                if (opened) { ov_clear(&file); opened = 0; }
                if (opus) { op_free(opus); opus = NULL; }
                if (!status) status=source.stream.status ? source.stream.status : PXA_STATUS_PROTOCOL_ERROR;
                music_input_close(&source);
                fprintf(stderr, "PXA audio: Ogg input/decode failed status=%d\n",(int)status);
                SDL_LockAudioDevice(host->audio_device);
                if (host->music_token == token) {
                    host->music_error=status;
                    host->music_finished = 1;
                    audio_finish_music_locked(host,host->music_error);
                }
                SDL_UnlockAudioDevice(host->audio_device);
            }
        }
        if (!converter || paused || room < 2048) { SDL_Delay(5); continue; }
        int available = SDL_AudioStreamAvailable(converter);
        if (available == 0 && !eof) {
            int bitstream = 0;
            long count;
            uint64_t decode_started=now_us(NULL), io_before=source.io_us;
            if (opus) {
                int frames = op_read_stereo(opus, (opus_int16 *)input,
                                             sizeof(input) / sizeof(opus_int16));
                count = frames > 0 ? frames * 4 : frames;
            } else {
                count = ov_read(&file, (char *)input, sizeof(input),
                    SDL_BYTEORDER == SDL_BIG_ENDIAN, 2, 1, &bitstream);
            }
            uint64_t decode_elapsed=now_us(NULL)-decode_started-(source.io_us-io_before);
            SDL_LockAudioDevice(host->audio_device);
            ++host->music_decode_calls; host->music_decode_us+=decode_elapsed;
            if (decode_elapsed>host->music_decode_max_us) host->music_decode_max_us=decode_elapsed;
            SDL_UnlockAudioDevice(host->audio_device);
            if (source.stream.status) count=-1;
            if (count==0 && loop && (opus ? op_pcm_total(opus,-1)>0 : ov_pcm_total(&file,-1)>0)) {
                if ((opus ? op_pcm_seek(opus,0) : ov_pcm_seek(&file,0))==0) continue;
                count=-1; /* A failed loop rewind is not natural completion. */
            }
            if (count > 0) {
                if (SDL_AudioStreamPut(converter, input, (int)count) != 0) {
                    SDL_LockAudioDevice(host->audio_device);
                    if (host->music_token==token) host->music_error=PXA_STATUS_RESOURCE_LIMIT;
                    SDL_UnlockAudioDevice(host->audio_device);
                    eof = 1;
                }
            } else {
                if (count < 0 || source.stream.status) {
                    SDL_LockAudioDevice(host->audio_device);
                    if (host->music_token==token) host->music_error=source.stream.status ? source.stream.status : PXA_STATUS_PROTOCOL_ERROR;
                    SDL_UnlockAudioDevice(host->audio_device);
                }
                SDL_AudioStreamFlush(converter);
                eof = 1;
            }
            available = SDL_AudioStreamAvailable(converter);
        }
        int count = SDL_AudioStreamGet(converter, output, sizeof(output));
        if (count > 0) {
            SDL_LockAudioDevice(host->audio_device);
            if (host->music_token == token) {
                for (int i = 0; i < count / 2; ++i) {
                    host->music_ring[(host->music_read + host->music_count) % 8192u] = output[i];
                    ++host->music_count;
                }
                audio_music_publish_locked(host,token);
            }
            SDL_UnlockAudioDevice(host->audio_device);
        } else if (eof || available < 0 || count < 0) {
            SDL_LockAudioDevice(host->audio_device);
            if (host->music_token == token) {
                if (available < 0 || count < 0) host->music_error=PXA_STATUS_IO_ERROR;
                host->music_finished = 1;
                audio_music_publish_locked(host,token);
                if (!host->music_count || host->music_error)
                    audio_finish_music_locked(host,host->music_error);
            }
            SDL_UnlockAudioDevice(host->audio_device);
            SDL_FreeAudioStream(converter); converter = NULL;
            if (opened) ov_clear(&file);
            if (opus) { op_free(opus); opus = NULL; }
            music_input_close(&source);
            opened = 0;
        }
    }
    if (converter) SDL_FreeAudioStream(converter);
    if (opened) ov_clear(&file);
    if (opus) op_free(opus);
    music_input_close(&source);
    return 0;
}

static void audio_stop_worker(product_host_t *host) {
    if (host->music_thread) {
        SDL_AtomicSet(&host->music_stop, 1);
        SDL_WaitThread(host->music_thread, NULL);
        host->music_thread = NULL;
    }
}

static pxa_status_t audio_play_sound_ex(void *context, uint64_t session,
    pxa_asset_object_t *asset, const pxa_audio_sound_options_t *options) {
    product_host_t *host = context;
    int voice = audio_voice(host,session);
    if (voice < 0 || !host->audio_device) return PXA_STATUS_NOT_FOUND;
    if (!host->audio_mixer.voices[voice].committed) return PXA_STATUS_BAD_STATE;
    int32_t gain = (int32_t)(32768.0 * pow(10.0,options->gain_db_q8/5120.0));
    pxa_status_t status = PXA_STATUS_WOULD_BLOCK;
    product_sound_voice_t *selected = NULL;
    SDL_LockAudioDevice(host->audio_device);
    for (unsigned i=0;i<PRODUCT_AUDIO_SOUND_VOICES;++i) {
        product_sound_voice_t *v = &host->sound_voices[i];
        if (options->track != PXA_AUDIO_SOUND_APPEND && v->asset &&
            v->voice == session && v->track == options->track) { selected=v; break; }
    }
    if (!selected) for (unsigned i=0;i<PRODUCT_AUDIO_SOUND_VOICES;++i)
        if (!host->sound_voices[i].asset) { selected=&host->sound_voices[i]; break; }
    if (selected) status = pxa_audio_sound_start(selected,asset,session,
        options->track,options->loop,gain) ? PXA_STATUS_OK : PXA_STATUS_INVALID_ARGUMENT;
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}
static pxa_status_t audio_play_sound(void *context,uint64_t session,pxa_asset_object_t *asset,int16_t gain) {
    const pxa_audio_sound_options_t options = {gain,PXA_AUDIO_SOUND_APPEND,0};
    return audio_play_sound_ex(context,session,asset,&options);
}
static pxa_status_t audio_control_sound(void *context, uint64_t session,
    const pxa_audio_sound_control_t *control) {
    product_host_t *host=context;
    if (audio_voice(host,session)<0 || !host->audio_device) return PXA_STATUS_NOT_FOUND;
    int32_t gain=(int32_t)(32768.0 * pow(10.0,control->gain_db_q8/5120.0));
    SDL_LockAudioDevice(host->audio_device);
    for (unsigned i=0;i<PRODUCT_AUDIO_SOUND_VOICES;++i) {
        product_sound_voice_t *v=&host->sound_voices[i];
        if (v->asset && v->voice==session && v->track==control->track)
            pxa_audio_sound_control(v,control->action,gain);
    }
    SDL_UnlockAudioDevice(host->audio_device);
    return PXA_STATUS_OK;
}
static void audio_release_sound(product_sound_voice_t *sound) {
    pxa_audio_sound_release(sound);
}
static void audio_release_all_sounds(product_host_t *host) {
    for (unsigned i=0;i<PRODUCT_AUDIO_SOUND_VOICES;++i) audio_release_sound(&host->sound_voices[i]);
}

static pxa_status_t audio_play_music(void *context, uint64_t session,
                                     const pxa_audio_asset_t *asset, uint64_t *instance) {
    product_host_t *host = context;
    if (!instance) return PXA_STATUS_INVALID_ARGUMENT;
    *instance=0;
    pxa_asset_block_map_t map;
    if (audio_voice(host, session) < 0 || host->audio_device == 0) return PXA_STATUS_NOT_FOUND;
    if (!host->audio_mixer.voices[audio_voice(host, session)].committed)
        return PXA_STATUS_BAD_STATE;
    if (asset == NULL || asset->path == NULL || asset->path_size < 12 ||
        !pxa_asset_path_valid((pxa_bytes_t){asset->path,asset->path_size}) ||
        asset->gain_db_q8>0 || asset->gain_db_q8 < -60*256 ||
        (asset->flags & ~PXA_AUDIO_ASSET_LOOP))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (!host->asset_worker) return PXA_STATUS_UNSUPPORTED;
    pxa_status_t found=pxa_posix_asset_worker_block_map(host->asset_worker,
        (pxa_bytes_t){asset->path,asset->path_size},&map);
    if (found) return found;
    if (map.info.kind!=PXA_ASSET_AUDIO ||
        (map.info.encoding!=PXA_ASSET_ENCODING_OGG_VORBIS && map.info.encoding!=PXA_ASSET_ENCODING_OGG_OPUS))
        return PXA_STATUS_UNSUPPORTED;
    SDL_LockAudioDevice(host->audio_device);
    int busy = host->music_session && host->music_session != session;
    SDL_UnlockAudioDevice(host->audio_device);
    if (busy) return PXA_STATUS_WOULD_BLOCK;
    if (!host->music_thread) {
        SDL_AtomicSet(&host->music_stop, 0);
        host->music_thread = SDL_CreateThread(audio_music_worker, "pxa_music", host);
        if (!host->music_thread) return PXA_STATUS_RESOURCE_LIMIT;
    }
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t admission=pxa_audio_playback_begin(&host->music_events,session,instance);
    if (admission!=PXA_STATUS_OK) { SDL_UnlockAudioDevice(host->audio_device); return admission; }
    pxa_audio_playback_finish(&host->music_events,host->music_token,PXA_AUDIO_PLAYBACK_REPLACED,PXA_STATUS_OK);
    host->music_map=map;
    host->music_token=*instance;
    host->music_pending = 1;
    host->music_finished = 0;
    host->music_error=PXA_STATUS_OK;
    host->music_read = host->music_count = 0;
    pxa_audio_buffer_start(&host->music_buffer,4096);
    host->music_accepted_us=now_us(NULL);
    host->music_output_gain_q15 = host->music_source_gain_q15 = 0;
    host->music_last_sample = 0;
    host->music_session = session;
    host->music_loop = (asset->flags & PXA_AUDIO_ASSET_LOOP) != 0;
    host->music_paused = 0;
    host->music_gain_db_q8 = asset->gain_db_q8;
    host->music_gain_q15 = (int32_t)(32768.0 *
        pow(10.0, asset->gain_db_q8 / (20.0 * 256.0)));
    SDL_UnlockAudioDevice(host->audio_device);
    return PXA_STATUS_OK;
}

static pxa_status_t audio_play_asset(void *context, uint64_t session, const pxa_audio_asset_t *asset) {
    uint64_t instance;
    return audio_play_music(context,session,asset,&instance);
}
static pxa_status_t audio_playback_peek(void *context, pxa_audio_playback_event_t *event) {
    product_host_t *host=context;
    if (!host->audio_device) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status=pxa_audio_playback_peek(&host->music_events,event);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}
static pxa_status_t audio_playback_consume(void *context, const pxa_audio_playback_event_t *event) {
    product_host_t *host=context;
    if (!host->audio_device) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    pxa_status_t status=pxa_audio_playback_consume(&host->music_events,event);
    SDL_UnlockAudioDevice(host->audio_device);
    return status;
}

static pxa_status_t audio_control_asset_impl(void *,uint64_t,const pxa_audio_asset_control_t *,int);
static pxa_status_t audio_control_asset(void *c,uint64_t s,const pxa_audio_asset_control_t *v) {
    return audio_control_asset_impl(c,s,v,0);
}
static pxa_status_t audio_control_music(void *c,uint64_t s,const pxa_audio_asset_control_t *v) {
    return audio_control_asset_impl(c,s,v,1);
}
static pxa_status_t audio_control_asset_impl(void *context, uint64_t session,
                                        const pxa_audio_asset_control_t *control, int music_only) {
    product_host_t *host = context;
    if (audio_voice(host, session) < 0 || host->audio_device == 0) return PXA_STATUS_NOT_FOUND;
    if (control == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    SDL_LockAudioDevice(host->audio_device);
    if (control->action < PXA_AUDIO_ASSET_PAUSE || control->action > PXA_AUDIO_ASSET_SET_GAIN) {
        SDL_UnlockAudioDevice(host->audio_device);
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < PRODUCT_AUDIO_SOUND_VOICES; ++i) {
        product_sound_voice_t *v = &host->sound_voices[i];
        if (music_only || v->voice != session) continue;
        switch (control->action) {
            case PXA_AUDIO_ASSET_STOP: audio_release_sound(v); break;
            case PXA_AUDIO_ASSET_PAUSE: v->paused = 1; break;
            case PXA_AUDIO_ASSET_RESUME: v->paused = 0; break;
            case PXA_AUDIO_ASSET_SET_GAIN:
                v->gain_q15 = v->target_gain_q15 = (int32_t)(32768.0 * pow(10.0, control->gain_db_q8 / 5120.0)); break;
        }
    }
    if (host->music_session != session) {
        SDL_UnlockAudioDevice(host->audio_device);
        return PXA_STATUS_OK;
    }
    switch (control->action) {
        case PXA_AUDIO_ASSET_STOP:
            pxa_audio_playback_finish(&host->music_events,host->music_token,PXA_AUDIO_PLAYBACK_STOPPED,PXA_STATUS_OK);
            host->music_token=0;
            host->music_pending = 0;
            host->music_read = host->music_count = 0;
            host->music_session = 0;
            host->music_output_gain_q15 = host->music_source_gain_q15 = 0;
            host->music_last_sample = 0;
            break;
        case PXA_AUDIO_ASSET_PAUSE: host->music_paused = 1; break;
        case PXA_AUDIO_ASSET_RESUME: host->music_paused = 0; break;
        case PXA_AUDIO_ASSET_SET_GAIN:
            host->music_gain_db_q8 = control->gain_db_q8;
            host->music_gain_q15 = (int32_t)(32768.0 *
                pow(10.0, control->gain_db_q8 / (20.0 * 256.0)));
            break;
        default:
            SDL_UnlockAudioDevice(host->audio_device);
            return PXA_STATUS_INVALID_ARGUMENT;
    }
    SDL_UnlockAudioDevice(host->audio_device);
    return PXA_STATUS_OK;
}

static pxa_status_t audio_flush(void *context, uint64_t session) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    pxa_audio_asset_control_t stop = {0, PXA_AUDIO_ASSET_STOP};
    (void)audio_control_asset(context, session, &stop);
    SDL_LockAudioDevice(host->audio_device);
    pxa_audio_mixer_flush(&host->audio_mixer.voices[voice]);
    SDL_UnlockAudioDevice(host->audio_device);
    return PXA_STATUS_OK;
}
static void audio_close(void *context, uint64_t session) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (voice < 0) return;
    audio_flush(context, session);
    SDL_LockAudioDevice(host->audio_device);
    pxa_audio_mixer_reset(&host->audio_mixer.voices[voice]);
    host->audio_sessions[voice] = 0;
    pxa_audio_playback_close(&host->music_events,session);
    unsigned active = 0;
    for (unsigned i = 0; i < PXA_AUDIO_MIXER_VOICES; ++i)
        active += host->audio_sessions[i] != 0;
    SDL_UnlockAudioDevice(host->audio_device);
    if (!active) {
        audio_stop_worker(host);
        SDL_CloseAudioDevice(host->audio_device);
        host->audio_device = 0;
        audio_release_all_sounds(host);
    }
}
static pxa_status_t audio_query(void *context, uint64_t session,
                                 pxa_audio_state_t *state) {
    product_host_t *host = context;
    int voice = audio_voice(host, session);
    if (!state) return PXA_STATUS_INVALID_ARGUMENT;
    if (voice < 0) return PXA_STATUS_NOT_FOUND;
    SDL_LockAudioDevice(host->audio_device);
    *state = host->audio_mixer.voices[voice].state;
    SDL_UnlockAudioDevice(host->audio_device);
    return PXA_STATUS_OK;
}

#if PXA_ENABLE_PERMISSIONS
static pxa_status_t permission_load(void *context, pxa_bytes_t identity,
                                    pxa_bytes_t name, pxa_bytes_t scope,
                                    pxa_permission_decision_t *decision) {
    /* Desktop development auto-grants declared permissions: the product
     * simulator has no permission UI and would otherwise deny every optional
     * request. Products configure permissions through their own store. */
    (void)context;
    (void)identity;
    (void)name;
    (void)scope;
    if (decision == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    *decision = PXA_PERMISSION_ALLOW;
    return PXA_STATUS_OK;
}

static pxa_status_t permission_save(void *context, pxa_bytes_t identity,
                                    pxa_bytes_t name, pxa_bytes_t scope,
                                    pxa_permission_decision_t decision) {
    (void)context;
    (void)identity;
    (void)name;
    (void)scope;
    (void)decision;
    return PXA_STATUS_OK;
}

#endif

#ifndef PXSYS_PRODUCT_RUNNER_LIBRARY
static void print_usage(const char *program) {
    fprintf(stderr, "Usage: %s --package DIR --publisher-key DER [--state-root DIR] [--locale TAG] [--pxadb-control-socket PATH] [--width PX --height PX] [--density-dpi DPI] [--safe-insets T,R,B,L] [--corner-radius PX|--round] [--shape-background matte|black]\n",
            program);
}

static int parse_options(int argc, char **argv, options_t *options) {
    int index;
    memset(options, 0, sizeof(*options));
    options->width = 296;
    options->height = 240;
    options->density_dpi = 160;
    options->locale = "en-US";
    options->shape_background_matte = 1;
    for (index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--package") == 0 && index + 1 < argc)
            options->package_path = argv[++index];
        else if (strcmp(argv[index], "--publisher-key") == 0 && index + 1 < argc)
            options->publisher_key = argv[++index];
        else if (strcmp(argv[index], "--state-root") == 0 && index + 1 < argc)
            options->state_root = argv[++index];
        else if (strcmp(argv[index], "--locale") == 0 && index + 1 < argc)
            options->locale = argv[++index];
        else if (strcmp(argv[index], "--pxadb-control-socket") == 0 && index + 1 < argc)
            options->pxadb_control_socket = argv[++index];
        else if (strcmp(argv[index], "--width") == 0 && index + 1 < argc)
            options->width = (uint32_t)strtoul(argv[++index], NULL, 10);
        else if (strcmp(argv[index], "--height") == 0 && index + 1 < argc)
            options->height = (uint32_t)strtoul(argv[++index], NULL, 10);
        else if (strcmp(argv[index], "--density-dpi") == 0 && index + 1 < argc) {
            char *end = NULL;
            unsigned long dpi = strtoul(argv[++index], &end, 10);
            if (*end != '\0' || dpi < 48 || dpi > 640) return 0;
            options->density_dpi = (uint32_t)dpi;
        }
        else if (strcmp(argv[index], "--safe-insets") == 0 && index + 1 < argc) {
            if (sscanf(argv[++index], "%u,%u,%u,%u", &options->safe_insets[0],
                       &options->safe_insets[1], &options->safe_insets[2],
                       &options->safe_insets[3]) != 4)
                return 0;
        }
        else if (strcmp(argv[index], "--corner-radius") == 0 && index + 1 < argc) {
            char *end = NULL;
            const char *value = argv[++index];
            unsigned long radius;
            if (value[0] == '-' || value[0] == '\0') return 0;
            radius = strtoul(value, &end, 10);
            if (*end != '\0' || radius > UINT32_MAX) return 0;
            options->corner_radius = (uint32_t)radius;
            options->display_shape = options->corner_radius ? 1u : 0u;
        }
        else if (strcmp(argv[index], "--round") == 0) {
            options->display_shape = 2u;
        }
        else if (strcmp(argv[index], "--shape-background") == 0 && index + 1 < argc) {
            const char *background = argv[++index];
            if (strcmp(background, "matte") == 0)
                options->shape_background_matte = 1;
            else if (strcmp(background, "black") == 0)
                options->shape_background_matte = 0;
            else return 0;
        }
        else return 0;
    }
    return options->package_path != NULL && options->publisher_key != NULL &&
           options->width > 0 && options->height > 0 &&
           (options->display_shape != 1u ||
            options->corner_radius <= (options->width < options->height
                                           ? options->width : options->height) / 2u);
}
#endif

static pxa_status_t desktop_get_mac(void *context, uint16_t kind,
                                    uint8_t output[6], uint32_t *flags) {
    /* Locally administered identity so store clients see a stable device. */
    static const uint8_t hardware_mac[6] = {0x02, 0x50, 0x58, 0x41, 0x00, 0x01};
    (void)context;
    if (output == NULL || flags == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    switch (kind) {
        case PXA_DEVICE_MAC_KIND_WIFI_STATION_HARDWARE:
            memcpy(output, hardware_mac, sizeof(hardware_mac));
            *flags = PXA_DEVICE_MAC_FLAG_HARDWARE |
                     PXA_DEVICE_MAC_FLAG_LOCALLY_ADMINISTERED;
            return PXA_STATUS_OK;
        case PXA_DEVICE_MAC_KIND_WIFI_STATION_CURRENT:
            memcpy(output, hardware_mac, sizeof(hardware_mac));
            *flags = PXA_DEVICE_MAC_FLAG_CURRENT |
                     PXA_DEVICE_MAC_FLAG_LOCALLY_ADMINISTERED;
            return PXA_STATUS_OK;
        default:
            return PXA_STATUS_UNSUPPORTED;
    }
}

static void desktop_net_completion_ready(void *context) {
    product_host_t *host = (product_host_t *)context;
    if (host != NULL) __atomic_store_n(&host->net_completion_ready, 1, __ATOMIC_RELEASE);
}

static pxa_status_t desktop_sensor_subscribe(void *context, uint16_t id,
                                            uint32_t period_ms, void **subscription) {
    (void)period_ms;
    if (context == NULL || subscription == NULL || id != 1)
        return PXA_STATUS_NOT_FOUND;
    *subscription = context;
    return PXA_STATUS_OK;
}

static pxa_status_t desktop_sensor_read(void *context, void *subscription,
    uint16_t id, int32_t values[PXA_SENSOR_MAX_DIMENSIONS]) {
    product_host_t *host = context;
    if (host == NULL || subscription != context || id != 1)
        return PXA_STATUS_NOT_FOUND;
    values[0] = host->sensor_temperature_milli_celsius;
    return PXA_STATUS_OK;
}

static void desktop_sensor_unsubscribe(void *context, void *subscription, uint16_t id) {
    (void)context; (void)subscription; (void)id;
}

static void drain_net_completions(product_host_t *host) {
    pxa_component_t affected[4];
    size_t count = 0;
    if (host == NULL || host->net == NULL ||
        !__atomic_exchange_n(&host->net_completion_ready, 0, __ATOMIC_ACQ_REL))
        return;
    (void)pxa_net_poll(host->net, affected,
                       sizeof(affected) / sizeof(affected[0]), &count);
    /* A completion is delivered as an event; wake the waiting Guest so its
     * response handler runs in this loop turn. */
    if (count != 0) dispatch_component_events(host);
    if (host->io_waits) {
        (void)pxa_lease_revoke_expired(host->io_waits, affected, 4, &count);
        if (count) dispatch_component_events(host);
    }
}

/* Run only native maintenance while a Core 2.1 Guest owns the stack. The
 * normal event dispatcher already refuses Guest re-entry while the engine is
 * busy. Home cancels the call; instance teardown stays in the outer loop. */
static pxa_status_t desktop_native_cooperate(void *context,
    pxa_component_t component, uint64_t deadline_us) {
    product_host_t *host = context;
    pxa_component_t affected[PRODUCT_COMPONENTS];
    size_t count = 0;
    (void)component;
    if (host == NULL || host->native_control == NULL ||
        host->native_controller == NULL) return PXA_STATUS_BAD_STATE;
    pxsys_pxadb_control_poll(host->native_control);
    if (host->native_pump != NULL) host->native_pump(host->native_pump_context);
    if (host->exit_requested || SDL_AtomicGet(&host->home_requested) ||
        lv_display_get_default() == NULL) return PXA_STATUS_CANCELLED;
    sync_host_theme(host, host->native_ui, host->native_theme);
    dispatch_lifecycle(host);
    if (SDL_AtomicGet(&host->back_requested) &&
        (desktop_media_import_back(host->media_root) ||
         pxa_window_queue_back(host->window, host->active_component) == PXA_STATUS_OK))
        SDL_AtomicSet(&host->back_requested, 0);
    dispatch_controller(host, host->native_controller,
        host->native_controller_previous, host->native_controller_refreshed);
    dispatch_volume_keys(host);
    if (host->media_root) desktop_media_import_poll(host->media_root);
    pxsys_desktop_host_extensions_poll(host->host_extensions);
    if (host->assets) (void)pxa_assets_service_poll(host->assets);
    if (host->audio) pxa_audio_service_poll(host->audio);
    if(host->fs)pxa_fs_service_poll(host->fs);
    if (host->sensor && pxa_sensor_has_active_subscriptions(host->sensor))
        (void)pxa_sensor_poll(host->sensor, now_us(NULL), affected,
            PRODUCT_COMPONENTS, &count);
    if (host->ipc) (void)pxa_ipc_flush(host->ipc);
    drain_net_completions(host);
    if (host->io_waits)
        (void)pxa_lease_revoke_expired(host->io_waits, affected,
            PRODUCT_COMPONENTS, &count);
    dispatch_clock_tick(host);
    if (drain_surface_updates(host) < 0) return PXA_STATUS_INTERNAL;
    (void)lv_timer_handler();
    if (host->exit_requested || SDL_AtomicGet(&host->home_requested) ||
        lv_display_get_default() == NULL) return PXA_STATUS_CANCELLED;
    if (drain_surface_updates(host) < 0) return PXA_STATUS_INTERNAL;
    if (deadline_us != 0) {
        if (now_us(NULL) >= deadline_us) return PXA_STATUS_WOULD_BLOCK;
        SDL_Delay(1);
    }
    return PXA_STATUS_OK;
}

static int run_product_simulator(const options_t *input,
                                 lv_display_t *embedded_display,
                                 lv_obj_t *parent,
                                 pxsys_product_simulator_pump_fn pump,
                                 void *pump_context,
                                 pxsys_product_simulator_window_fn window_changed,
                                 void *window_context,
                                 pxsys_product_simulator_control_bind_fn control_bind,
                                 const pxsys_display_profile_t *host_display,
                                 const pxsys_insets_t *host_bar_insets,
                                 const pxsys_theme_snapshot_t *host_theme) {
    const options_t options = *input;
    product_host_t host = {0};
    pxa_package_limits_t limits;
    pxa_posix_installer_config_t installer_config = {0};
    pxa_posix_installer_t *installer = NULL;
    pxa_posix_installer_result_t package_result = {0};
    pxa_package_manifest_t *manifest = NULL;
    pxa_openssl_publisher_key_t key = {0};
    pxa_runtime_limits_t runtime_limits;
    pxa_ui_config_t ui_config;
    pxa_lvgl_ui_config_t lvgl_config = {0};
    pxa_lvgl_ui_t *lvgl_ui = NULL;
    pxa_ui_backend_t ui_backend;
    pxa_audio_config_t audio_config = {0};
    pxa_audio_backend_t audio_backend = {0};
    pxa_permission_config_t permission_config = {0};
    pxa_posix_storage_config_t posix_storage_config = {0};
    pxa_storage_config_t storage_config = {0};
    pxa_storage_backend_t storage_backend = {0};
    pxa_posix_storage_t *posix_storage = NULL;
    pxa_storage_service_t *storage = NULL;
    pxa_posix_fs_config_t posix_fs_config = {0};
    pxa_fs_config_t fs_config = {0};
    pxa_fs_backend_t fs_backend = {0};
    pxa_posix_fs_t *posix_fs = NULL;
    pxa_fs_service_t *fs = NULL;
    desktop_fs_executor_t fs_executor={0};
    void *fs_atomic_workspace=NULL;
    desktop_media_root_t media_root = {0};
    pxa_ipc_limits_t ipc_limits;
    pxa_surface_config_t surface_config = {0};
    pxa_game_render_config_t game_render_config = {0};
    pxa_assets_config_t assets_config = {0};
    pxa_device_config_t device_config = {0};
    pxa_sensor_config_t sensor_config = {0};
    pxa_sensor_descriptor_t sensor_descriptor = {0};
    pxa_net_config_t net_config = {0};
    pxa_net_backend_t net_backend = {0};
    pxa_scheduler_config_t scheduler_config;
    pxa_posix_scheduler_store_config_t scheduler_store_config = {0};
    pxa_posix_scheduler_store_t *scheduler_store = NULL;
    pxa_scheduler_store_t scheduler_storage = {0};
    pxa_bytes_t job_components[PRODUCT_COMPONENTS];
    uint16_t job_component_count = 0;
    pxa_log_config_t log_config = {0};
    pxa_service_ops_t clock_service = {0};
    pxa_service_ops_t store_installer_service = {0};
    pxa_wamr_engine_config_t engine_config = {0};
    pxa_package_service_capability_t capabilities[23] = {0};
    pxa_package_activation_profile_t activation = {0};
    pxa_package_host_profile_t profile = {0};
    pxa_activation_plan_t *plan = NULL;
    void *installer_workspace = NULL;
    void *runtime_workspace = NULL, *window_workspace = NULL, *ui_workspace = NULL;
    void *permission_workspace = NULL, *audio_workspace = NULL, *storage_workspace = NULL;
    void *storage_service_workspace = NULL, *lvgl_workspace = NULL, *engine_workspace = NULL;
    void *fs_backend_workspace = NULL, *fs_service_workspace = NULL;
    void *ipc_workspace = NULL;
    void *scheduler_workspace = NULL;
    void *scheduler_store_workspace = NULL;
    void *surface_workspace = NULL, *game_render_workspace = NULL;
    void *device_workspace = NULL, *net_workspace = NULL;
    void *io_wait_workspace = NULL;
    void *sensor_workspace = NULL;
    void *bluetooth_workspace = NULL;
    void *haptics_workspace = NULL;
    void *video_workspace = NULL;
    void *log_workspace = NULL, *assets_workspace = NULL;
    void *plan_workspace = NULL, *coordinator_workspace = NULL;
    uint8_t *public_key = NULL;
    size_t public_key_size = 0;
    char root[1024] = {0};
    char *default_state_root = NULL;
    char *storage_parent = NULL;
    char *storage_path = NULL;
    char *fs_parent = NULL;
    char *fs_path = NULL;
    char publisher_hex[2u * PXA_PACKAGE_DIGEST_BYTES + 1u] = {0};
    lv_display_t *display = NULL;
    lv_indev_t *mouse = NULL;
    lv_indev_t *keyboard = NULL;
    pxsys_pxadb_control_t pxadb_control = {.listener = -1};
    shape_mask_image_t shape_mask = {0};
    pxa_component_t component;
    pxa_status_t status;
    const char *stage = "arguments";
    const int owns_display = embedded_display == NULL;
    int key_event_watch_added = 0;
    desktop_controller_t controller = {0};
    int controller_started = 0;
    uint32_t controller_previous = UINT32_MAX;
    uint64_t controller_refreshed = 0;
    const char *loop_perf_env = getenv("PXA_SIMULATOR_PERF");
    const int trace_loop = owns_display && loop_perf_env != NULL &&
                           strcmp(loop_perf_env, "1") == 0;
    uint64_t perf_window_start_us = 0, previous_loop_start_us = 0;
    uint64_t loop_gap_total_us = 0, loop_gap_max_us = 0;
    uint64_t pre_total_us = 0, pre_max_us = 0;
    uint64_t lvgl_total_us = 0, lvgl_max_us = 0;
    uint64_t post_total_us = 0, post_max_us = 0;
    uint64_t sleep_total_us = 0, sleep_max_us = 0;
    uint32_t perf_loops = 0;
#ifdef PXSYS_PRODUCT_FRAME_OBSERVER
    /* Test-only CPU path: Guest tick + Surface execution, then the next
     * LVGL timer pass. Deliberately excludes sleep and device presentation. */
    uint64_t pending_frame_id = 0;
    uint64_t pending_tick_cpu_us = 0;
#endif
    int result = 1;

    host.window_changed = window_changed;
    host.window_context = window_context;
    host.host_theme = host_theme;
    host.focused = owns_display ? 1u : 0u;
    host.pending_lifecycle = owns_display ? 1u : 2u;
    host.next_instance_id = 1;
    const char *ime_directory = options.ime_package ? options.ime_package : getenv("PXA_IME_PACKAGE");
    if (ime_directory && *ime_directory) host.ime_directory = strdup(ime_directory);
    host.running_work_component = PXA_COMPONENT_INVALID;

    {
        struct stat metadata;
        if (options.package_path == NULL || options.publisher_key == NULL ||
            options.width == 0 || options.height == 0) {
            return 2;
        }
        if (stat(options.package_path, &metadata) != 0 ||
            !S_ISDIR(metadata.st_mode)) {
            fprintf(stderr, "PXA product simulator requires an unpacked package directory: %s\n",
                    options.package_path);
            return 2;
        }
    }
    stage = "resource budget";
    if (resource_memory_init(&host,
        asset_setting("PXA_RESOURCE_INTERNAL_BYTES", 128u * 1024u, 1024u * 1024u),
        asset_setting("PXA_RESOURCE_EXTERNAL_BYTES", 4u * 1024u * 1024u, 32u * 1024u * 1024u),
        asset_setting("PXA_RESOURCE_TEMPORARY_INTERNAL_BYTES", 16u * 1024u, 1024u * 1024u),
        asset_setting("PXA_RESOURCE_TEMPORARY_EXTERNAL_BYTES", 2u * 1024u * 1024u, 32u * 1024u * 1024u)) != PXA_STATUS_OK)
        goto done;
    stage = "publisher key";
    {
        FILE *file = fopen(options.publisher_key, "rb");
        long size;
        if (file == NULL || fseek(file, 0, SEEK_END) != 0 ||
            (size = ftell(file)) <= 0 || size > 4096)
            goto done;
        rewind(file);
        public_key = malloc((size_t)size);
        if (public_key == NULL || fread(public_key, 1, (size_t)size, file) != (size_t)size) {
            fclose(file); goto done;
        }
        fclose(file);
        public_key_size = (size_t)size;
    }
    key.spki = public_key; key.spki_size = public_key_size;
    stage = "package installer";
    pxa_package_limits_init(&limits);
    installer_config.struct_size = sizeof(installer_config);
    installer_config.storage_root = ".";
    installer_config.trust.struct_size = sizeof(installer_config.trust);
    installer_config.trust.keys = &key; installer_config.trust.key_count = 1;
    installer_config.limits = limits;
    installer_workspace = malloc(pxa_posix_installer_workspace_size(&installer_config));
    if (installer_workspace == NULL ||
        pxa_posix_installer_init(installer_workspace,
            pxa_posix_installer_workspace_size(&installer_config), &installer_config,
            &installer) != PXA_STATUS_OK)
        goto done;
    package_result.struct_size = sizeof(package_result);
    package_result.manifest = &manifest; package_result.root = root;
    package_result.root_capacity = sizeof(root);
    stage = "installed package manifest";
    if (pxa_posix_installer_load_directory_owned(installer, options.package_path,
                                                &package_result) != PXA_STATUS_OK)
        goto done;
    stage = "display";
    if (strlen(root) >= sizeof(host.package_root)) goto done;
    if (options.locale == NULL || strlen(options.locale) < 2u ||
        strlen(options.locale) > PRODUCT_LOCALE_MAX_BYTES)
        goto done;
    strcpy(host.package_root, root);
    strcpy(host.locale, options.locale);
    host.width = options.width;
    host.height = options.height;
    host.native_width = options.width;
    host.native_height = options.height;
    {
        const char *mode = getenv("PXA_SIM_NAV_MODE");
        host.navigation_mode = (uint8_t)pxsys_simulator_navigation_mode(mode);
    }
    memcpy(host.safe_insets, options.safe_insets, sizeof(host.safe_insets));
    host.display_shape = options.display_shape;
    host.corner_radius = options.display_shape == 2u
        ? (options.width < options.height ? options.width : options.height) / 2u
        : options.corner_radius;
    for (size_t index = 0; index < 4; ++index)
        host.corner_radii[index] = host.corner_radius;
    host.host_bar_insets.bottom = host.navigation_mode == 1u ? 2u :
        host.navigation_mode == 2u ? 36u : PRODUCT_SYSTEM_GESTURE_HOME_HEIGHT;
    if (host_display != NULL) {
        pxsys_insets_t safe;
        if (pxsys_display_effective_insets(host_display, &safe) ==
            PXSYS_STATUS_OK) {
            host.safe_insets[0] = safe.top;
            host.safe_insets[1] = safe.right;
            host.safe_insets[2] = safe.bottom;
            host.safe_insets[3] = safe.left;
        }
        host.display_shape = host_display->shape;
        host.corner_radii[0] = host_display->corner_radii.top_left;
        host.corner_radii[1] = host_display->corner_radii.top_right;
        host.corner_radii[2] = host_display->corner_radii.bottom_right;
        host.corner_radii[3] = host_display->corner_radii.bottom_left;
    }
    host.host_bar_insets.left = host.navigation_mode == 2u ? 0u :
        host.safe_insets[3] + PRODUCT_SYSTEM_GESTURE_EDGE_WIDTH;
    if (host_bar_insets != NULL) host.host_bar_insets = *host_bar_insets;
    memcpy(host.native_safe_insets, host.safe_insets, sizeof(host.safe_insets));
    memcpy(host.native_corner_radii, host.corner_radii, sizeof(host.corner_radii));
    if (owns_display) {
        lv_init();
        display = lv_sdl_window_create((int32_t)options.width,
                                       (int32_t)options.height);
        mouse = lv_sdl_mouse_create();
        keyboard = lv_sdl_keyboard_create();
        if (display == NULL || mouse == NULL || keyboard == NULL) goto done;
        lv_indev_set_display(mouse, display);
        lv_indev_set_display(keyboard, display);
        lv_sdl_window_set_title(display, "PXA Product Simulator");
    } else {
        display = embedded_display;
        if (display == NULL) goto done;
    }
    host.display = display;
    host.content_parent = parent != NULL ? parent : lv_screen_active();
    if (control_bind != NULL)
        control_bind(window_context, product_focus_changed,
                     product_request_exit, &host);
    pxa_runtime_limits_init(&runtime_limits); runtime_limits.max_components = PRODUCT_COMPONENTS;
    stage = "runtime";
    runtime_workspace = malloc(pxa_runtime_workspace_size(&runtime_limits));
    if (runtime_workspace == NULL || pxa_runtime_init(runtime_workspace,
        pxa_runtime_workspace_size(&runtime_limits), &runtime_limits, &host.runtime) != PXA_STATUS_OK)
        goto done;
    window_workspace = malloc(pxa_window_service_workspace_size(PRODUCT_COMPONENTS));
    stage = "window service";
    if (window_workspace == NULL || pxa_window_service_init(window_workspace,
        pxa_window_service_workspace_size(PRODUCT_COMPONENTS), host.runtime,
        PRODUCT_COMPONENTS, &host.window) != PXA_STATUS_OK ||
        pxa_window_service_register(host.window) != PXA_STATUS_OK) goto done;
    pxa_ui_config_init(&ui_config);
    host.ime_installer = installer;
    if (manifest_uses_service(manifest,PXA_IME_SERVICE_ID)) {
        host.ime_workspace = malloc(pxa_ime_service_workspace_size());
        pxa_ime_config_t ime_config = {sizeof(ime_config), &host, ime_present};
        if (!host.ime_workspace || pxa_ime_service_init(host.ime_workspace,pxa_ime_service_workspace_size(),
            host.runtime,&ime_config,&host.ime_service) != PXA_STATUS_OK ||
            pxa_ime_service_register(host.ime_service) != PXA_STATUS_OK) goto done;
    }
    stage = "ui service";
    if (host_theme != NULL)
        ui_config.color_scheme =
            host_theme->effective_scheme == PXSYS_COLOR_SCHEME_DARK
                ? PXA_UI_COLOR_SCHEME_DARK : PXA_UI_COLOR_SCHEME_LIGHT;
    ui_config.allocate = allocate_memory; ui_config.release = release_memory;
    ui_config.resize = reallocate_memory;
    ui_config.now_us = now_us; ui_config.features = PXA_UI_FEATURE_CANVAS |
        PXA_UI_FEATURE_VIRTUAL_LIST | PXA_UI_FEATURE_GRID |
        PXA_UI_FEATURE_RGB565_BITMAP |
        PXA_UI_FEATURE_CONTROLLER_INPUT | PXA_UI_FEATURE_CONTROLLER_AXES | PXA_UI_FEATURE_MULTIPLE_SURFACES |
        PXA_UI_FEATURE_CANVAS_STREAM_IO;
    if (!owns_display || host.ime_directory) ui_config.features |= PXA_UI_FEATURE_TEXT_INPUT_CONTROL;
    ui_config.features |= PXA_UI_FEATURE_DYNAMIC_TEXT | PXA_UI_FEATURE_PASSWORD_INPUT | PXA_UI_FEATURE_FONT_GLYPH | PXA_UI_FEATURE_IMAGE_SAMPLING;
#ifdef PXSYS_DESKTOP_TEXT_FONT
    ui_config.features |= PXA_UI_FEATURE_SIZED_TEXT;
#endif
    ui_config.primary_width = options.width; ui_config.primary_height = options.height;
    ui_config.density_q16 = (uint32_t)((((uint64_t)
        (options.density_dpi ? options.density_dpi : 160u) << 16) + 80u) / 160u);
    for (size_t index = 0; index < 4; ++index)
        ui_config.safe_insets[index] = host.safe_insets[index];
    ui_config.display_shape = host.display_shape;
    for (size_t index = 0; index < 4; ++index)
        ui_config.corner_radii[index] = host.corner_radii[index];
    const pxa_window_insets_t combined_insets = {
        .top = host.host_bar_insets.top, .right = host.host_bar_insets.right,
        .bottom = host.host_bar_insets.bottom, .left = host.host_bar_insets.left};
    split_ui_insets(host.navigation_mode, &combined_insets,
        ui_config.system_bar_insets, ui_config.system_gesture_insets);
    ui_workspace = malloc(pxa_ui_service_workspace_size());
    if (ui_workspace == NULL || pxa_ui_service_init(ui_workspace,
        pxa_ui_service_workspace_size(), host.runtime, &ui_config, &host.ui) != PXA_STATUS_OK ||
        pxa_ui_service_register(host.ui) != PXA_STATUS_OK) goto done;
    stage = "permission service";
    permission_config.struct_size = sizeof(permission_config);
    permission_config.app_identity = manifest->app_id;
    permission_config.declarations =
        (const pxa_permission_declaration_t *)manifest->permissions;
    permission_config.declaration_count = manifest->permission_count;
    permission_config.max_authorities = 8;
    permission_config.max_pending_prompts = 0;
#if PXA_ENABLE_PERMISSIONS
    permission_config.store.struct_size = sizeof(permission_config.store);
    permission_config.store.load = permission_load;
    permission_config.store.save = permission_save;
#endif
    permission_workspace = malloc(pxa_permission_service_workspace_size(&permission_config));
    if (permission_workspace == NULL || pxa_permission_service_init(permission_workspace,
        pxa_permission_service_workspace_size(&permission_config), host.runtime,
        &permission_config, &host.permissions) != PXA_STATUS_OK ||
        pxa_permission_policy_load(host.permissions) != PXA_STATUS_OK ||
        pxa_permission_service_register(host.permissions) != PXA_STATUS_OK) goto done;
    stage = "storage service";
    {
        static const char hex[] = "0123456789abcdef";
        const char *state_root = options.state_root;
        if (manifest->management_key_id == NULL) goto done;
        for (size_t index = 0; index < PXA_PACKAGE_DIGEST_BYTES; ++index) {
            publisher_hex[2u * index] =
                hex[manifest->management_key_id[index] >> 4];
            publisher_hex[2u * index + 1u] =
                hex[manifest->management_key_id[index] & 15u];
        }
        if (state_root == NULL) {
            const size_t package_path_size = strlen(options.package_path);
            default_state_root = malloc(package_path_size + sizeof(".state"));
            if (default_state_root == NULL) goto done;
            snprintf(default_state_root, package_path_size + sizeof(".state"),
                     "%s.state", options.package_path);
            if (mkdir(default_state_root, 0700) != 0 && errno != EEXIST)
                goto done;
            state_root = default_state_root;
        }
        size_t state_root_size = strlen(state_root);
        storage_parent = malloc(state_root_size + sizeof("/app-data"));
        if (storage_parent == NULL) goto done;
        snprintf(storage_parent, state_root_size + sizeof("/app-data"),
                 "%s/app-data", state_root);
        if (mkdir(storage_parent, 0700) != 0 && errno != EEXIST) goto done;
        storage_path = malloc(strlen(storage_parent) + 1u +
                              sizeof(publisher_hex) - 1u + 1u +
                              manifest->app_id.size + 1u);
        if (storage_path == NULL) goto done;
        snprintf(storage_path, strlen(storage_parent) + 1u +
                               sizeof(publisher_hex) - 1u + 1u +
                               manifest->app_id.size + 1u,
                 "%s/%s-%.*s", storage_parent, publisher_hex,
                 (int)manifest->app_id.size,
                 (const char *)manifest->app_id.data);
    }
    posix_storage_config.struct_size = sizeof(posix_storage_config);
    posix_storage_config.root_path = storage_path;
    posix_storage_config.max_keys = 128;
    posix_storage_config.max_value_bytes = PXA_STORAGE_MAX_VALUE_BYTES;
    posix_storage_config.quota_bytes = 256u * 1024u;
    storage_workspace = malloc(pxa_posix_storage_workspace_size(&posix_storage_config));
    if (storage_workspace == NULL ||
        pxa_posix_storage_init(storage_workspace,
            pxa_posix_storage_workspace_size(&posix_storage_config),
            &posix_storage_config, &posix_storage, &storage_backend) != PXA_STATUS_OK) goto done;
    storage_config.struct_size = sizeof(storage_config);
    storage_config.max_value_bytes = PXA_STORAGE_MAX_VALUE_BYTES;
    storage_config.backend = storage_backend;
    storage_service_workspace = malloc(pxa_storage_service_workspace_size(&storage_config));
    if (storage_service_workspace == NULL ||
        pxa_storage_service_init(storage_service_workspace,
            pxa_storage_service_workspace_size(&storage_config), host.runtime,
            &storage_config, &storage) != PXA_STATUS_OK ||
        pxa_storage_service_register(storage) != PXA_STATUS_OK) goto done;
    stage = "private FS service";
    {
        const char *state_root = options.state_root != NULL
                                     ? options.state_root : default_state_root;
        size_t parent_size;
        if (state_root == NULL) goto done;
        fs_parent = malloc(strlen(state_root) + sizeof("/private-files"));
        if (fs_parent == NULL) goto done;
        snprintf(fs_parent, strlen(state_root) + sizeof("/private-files"),
                 "%s/private-files", state_root);
        if (mkdir(fs_parent, 0700) != 0 && errno != EEXIST) goto done;
        parent_size = strlen(fs_parent);
        fs_path = malloc(parent_size + 1u + sizeof(publisher_hex) - 1u + 1u +
                         manifest->app_id.size + 1u);
        if (fs_path == NULL) goto done;
        snprintf(fs_path, parent_size + 1u + sizeof(publisher_hex) - 1u + 1u +
                          manifest->app_id.size + 1u,
                 "%s/%s-%.*s", fs_parent, publisher_hex,
                 (int)manifest->app_id.size,
                 (const char *)manifest->app_id.data);
    }
    posix_fs_config.struct_size = sizeof(posix_fs_config);
    posix_fs_config.root_path = fs_path;
    /* Desktop cameras produce much larger files than embedded test fixtures.
     * This is a disk quota, not a memory reservation. Keep it configurable. */
    posix_fs_config.quota_bytes = asset_setting("PXA_SIM_PRIVATE_FS_BYTES",
        256u * 1024u * 1024u, 2u * 1024u * 1024u * 1024u);
    posix_fs_config.max_open_resources = 16;
    fs_backend_workspace = malloc(pxa_posix_fs_workspace_size(&posix_fs_config));
    if (fs_backend_workspace == NULL ||
        pxa_posix_fs_init(fs_backend_workspace,
                          pxa_posix_fs_workspace_size(&posix_fs_config),
                          &posix_fs_config, &posix_fs,
                          &fs_backend) != PXA_STATUS_OK) goto done;
    fs_config.struct_size = sizeof(fs_config);
    fs_config.max_open_resources = 16;
    fs_config.backend = fs_backend;
    stage = "app media FS service";
    if (!desktop_media_init(&media_root, options.state_root != NULL
            ? options.state_root : default_state_root, manifest,host.locale)) goto done;
    fs_config.permissions = host.permissions;
    fs_config.roots = &media_root.api;
    fs_service_workspace = malloc(pxa_fs_service_workspace_size(&fs_config));
    if (fs_service_workspace == NULL ||
        pxa_fs_service_init(fs_service_workspace,
                            pxa_fs_service_workspace_size(&fs_config),
                            host.runtime, &fs_config, &fs) != PXA_STATUS_OK) goto done;
    fs_atomic_workspace=malloc(pxa_fs_service_atomic_workspace_size(2));
    fs_executor.queue_mutex=SDL_CreateMutex();fs_executor.backend_mutex=SDL_CreateMutex();
    fs_executor.condition=SDL_CreateCond();fs_executor.host=&host;
    if(!fs_atomic_workspace || !fs_executor.queue_mutex || !fs_executor.backend_mutex || !fs_executor.condition)goto done;
    fs_executor.thread=SDL_CreateThread(desktop_fs_worker,"pxa-fs",&fs_executor);
    if(!fs_executor.thread || pxa_fs_service_enable_async_atomic(fs,fs_atomic_workspace,
        pxa_fs_service_atomic_workspace_size(2),2,pxa_posix_fs_close_checked,desktop_fs_submit,&fs_executor,
        desktop_fs_enter,desktop_fs_leave,&fs_executor)!=PXA_STATUS_OK ||
        pxa_fs_service_register(fs)!=PXA_STATUS_OK)goto done;
    host.fs=fs;
    media_root.service=fs; host.media_root=&media_root;
    stage = "IPC broker";
    pxa_ipc_limits_init(&ipc_limits);
    ipc_limits.max_endpoints = manifest->ipc_endpoint_count == 0
                                   ? 1 : manifest->ipc_endpoint_count;
    ipc_limits.max_pending_calls = 16;
    ipc_workspace = malloc(pxa_ipc_broker_workspace_size(&ipc_limits));
    if (ipc_workspace == NULL ||
        pxa_ipc_broker_init(ipc_workspace,
                            pxa_ipc_broker_workspace_size(&ipc_limits),
                            host.runtime, &ipc_limits, &host.ipc) !=
            PXA_STATUS_OK ||
        pxa_ipc_broker_register(host.ipc) != PXA_STATUS_OK ||
        pxa_ipc_broker_set_allocator(host.ipc, NULL, ipc_allocate,
                                      ipc_release) != PXA_STATUS_OK) goto done;
    audio_backend.struct_size = sizeof(audio_backend);
    audio_backend.context = &host;
    stage = "audio service";
    audio_backend.open_capture = desktop_capture_open;
    audio_backend.capture_io = desktop_capture_io;
    audio_backend.close_capture = desktop_capture_close;
    audio_backend.open = audio_open; audio_backend.open_pcm = audio_open_pcm; audio_backend.open_pcm_buffered = audio_open_pcm_buffered;
    audio_backend.commit = audio_commit;
    audio_backend.submit = audio_submit; audio_backend.close = audio_close;
    audio_backend.query = audio_query; audio_backend.flush = audio_flush;
    audio_backend.play_tone = audio_play_tone;
    audio_backend.play_effect = audio_play_effect;
    audio_backend.stop_effect = audio_stop_effect;
    audio_backend.play_asset = audio_play_asset;
    audio_backend.play_sound = audio_play_sound;
    audio_backend.play_sound_ex = audio_play_sound_ex;
    audio_backend.control_sound = audio_control_sound;
    audio_backend.control_music = audio_control_music;
    audio_backend.play_music = audio_play_music;
    audio_backend.playback_peek = audio_playback_peek;
    audio_backend.playback_consume = audio_playback_consume;
    audio_backend.control_asset = audio_control_asset;
    audio_config.struct_size = sizeof(audio_config);
    audio_config.max_sessions = 3; audio_config.max_sessions_per_component = 3;
    audio_config.max_eq_bands = PXA_AUDIO_MAX_EQ_BANDS;
    audio_config.backend = audio_backend;
    audio_config.permissions = host.permissions;
    audio_workspace = malloc(pxa_audio_service_workspace_size(&audio_config));
    if (audio_workspace == NULL || pxa_audio_service_init(audio_workspace,
        pxa_audio_service_workspace_size(&audio_config), host.runtime,
        &audio_config, &host.audio) != PXA_STATUS_OK ||
        pxa_audio_service_register(host.audio) != PXA_STATUS_OK) goto done;
    clock_service.struct_size = sizeof(clock_service);
    clock_service.service_id = PRODUCT_CLOCK_SERVICE;
    clock_service.major = PXA_CLOCK_SERVICE_MAJOR;
    clock_service.minor = PXA_CLOCK_SERVICE_MINOR;
    clock_service.features = PXA_CLOCK_FEATURE_TIMING;
    clock_service.context = &host;
    clock_service.control = clock_control;
    if (pxa_service_register(host.runtime, &clock_service) != PXA_STATUS_OK) goto done;
    store_installer_service.struct_size = sizeof(store_installer_service);
    store_installer_service.service_id = PXA_STORE_INSTALLER_SERVICE_ID;
    store_installer_service.major = 0;
    store_installer_service.minor = 5;
    store_installer_service.control = store_installer_sim_control;
    if (pxa_service_register(host.runtime, &store_installer_service) !=
        PXA_STATUS_OK) goto done;
    lvgl_config.struct_size = sizeof(lvgl_config);
    stage = "LVGL adapter";
    lvgl_config.allocate = allocate_memory; lvgl_config.release = release_memory;
    lvgl_config.execute = execute_inline; lvgl_config.resolve_asset = resolve_asset;
    lvgl_config.acquire_image = acquire_ui_image;
    lvgl_config.release_asset = release_asset; lvgl_config.event_callback = ui_event;
    lvgl_config.now_us = now_us; lvgl_config.callback_user_data = &host;
    lvgl_config.asset_user_data = &host;
    lvgl_config.primary_environment.surface = PXA_UI_PRIMARY_SURFACE;
    lvgl_config.parent_object = host.content_parent;
    lvgl_config.primary_environment.width = options.width;
    lvgl_config.primary_environment.height = options.height;
    lvgl_config.primary_environment.density_q16 = ui_config.density_q16;
    lvgl_config.primary_environment.font_scale_q16 = UINT32_C(1) << 16;
    lvgl_config.primary_environment.display_shape = host.display_shape;
    for (size_t index = 0; index < 4; ++index) {
        lvgl_config.primary_environment.corner_radii[index] = host.corner_radii[index];
        lvgl_config.primary_environment.safe_insets[index] = host.safe_insets[index];
        lvgl_config.primary_environment.system_bar_insets[index] = ui_config.system_bar_insets[index];
        lvgl_config.primary_environment.system_gesture_insets[index] = ui_config.system_gesture_insets[index];
    }
    pxa_lvgl_ui_theme_init(&lvgl_config.theme);
    if (host_theme != NULL)
        map_host_theme(host_theme, lvgl_config.theme.rgba);
    const uint32_t font_density = lvgl_config.primary_environment.density_q16;
    const uint32_t font_scale = lvgl_config.primary_environment.font_scale_q16;
    lvgl_config.theme.icon_font = pxa_lvgl_ui_icon_font(font_density);
    host.caption_font = load_product_font(product_font_pixels(12,font_density,font_scale), &lv_font_montserrat_14);
    host.label_font = load_product_font(product_font_pixels(14,font_density,font_scale), &lv_font_montserrat_14);
    host.body_font = load_product_font(product_font_pixels(16,font_density,font_scale), &lv_font_montserrat_16);
    host.title_font = load_product_font(product_font_pixels(20,font_density,font_scale), &lv_font_montserrat_20);
    host.headline_font = load_product_font(product_font_pixels(24,font_density,font_scale), &lv_font_montserrat_20);
    host.display_font = load_product_font(product_font_pixels(28,font_density,font_scale), &lv_font_montserrat_20);
    lvgl_config.theme.caption_font = host.caption_font != NULL
                                        ? host.caption_font
                                        : &lv_font_montserrat_14;
    lvgl_config.theme.label_font = host.label_font != NULL
                                      ? host.label_font
                                      : lvgl_config.theme.caption_font;
    lvgl_config.theme.body_font = host.body_font != NULL
                                      ? host.body_font
                                      : &lv_font_montserrat_14;
    lvgl_config.theme.title_font = host.title_font != NULL
                                       ? host.title_font
                                       : &lv_font_montserrat_20;
    lvgl_config.theme.headline_font = host.headline_font != NULL
                                          ? host.headline_font
                                          : lvgl_config.theme.title_font;
    lvgl_config.theme.display_font = host.display_font != NULL
                                         ? host.display_font
                                         : lvgl_config.theme.title_font;
#ifdef PXSYS_DESKTOP_TEXT_FONT
    lvgl_config.sized_text_font_path=pxsys_desktop_font_path();
#endif
    host.ime_preferences_root=options.state_root;
    host.ime_config = (pxa_lvgl_ime_config_t){.struct_size=sizeof(host.ime_config),.parent=lv_layer_top(),
        .theme=lvgl_config.theme,.environment=lvgl_config.primary_environment,.context=&host,
        .input=ime_input,.focus=ime_focus_changed,.sized_text_font_path=lvgl_config.sized_text_font_path};
    lvgl_config.text_input_focus = ime_editor_focus; lvgl_config.text_input_context = &host;
    lvgl_workspace = malloc(pxa_lvgl_ui_workspace_size());
    if (lvgl_workspace == NULL || pxa_lvgl_ui_init(lvgl_workspace,
        pxa_lvgl_ui_workspace_size(), &lvgl_config, &lvgl_ui, &ui_backend) != PXA_STATUS_OK)
        goto done;
    /* The UI backend is bound during prepare_start. */
    host.ui_backend = ui_backend;
    host.ui_adapter = lvgl_ui;
    sync_host_theme(&host, lvgl_ui, &lvgl_config.theme);
    const pxa_lvgl_dialog_fonts_t *fonts = options.dialog_fonts;
    pxa_lvgl_file_picker_config_t *picker = &media_root.picker_config;
    picker->body_font = fonts && fonts->body ? fonts->body : lvgl_config.theme.body_font;
    picker->title_font = fonts && fonts->title ? fonts->title : lvgl_config.theme.title_font;
    picker->caption_font = fonts && fonts->caption ? fonts->caption : lvgl_config.theme.caption_font;
    picker->style.label_font = fonts && fonts->label ? fonts->label : lvgl_config.theme.label_font;
    picker->style.spacing = picker->style.radius = product_font_pixels(4, font_density, UINT32_C(65536));
    desktop_media_import_theme(&media_root,&lvgl_config.theme,host.host_theme,host.locale);
    stage = "surface service";
    surface_config.struct_size = sizeof(surface_config);
    surface_config.max_surfaces = 1;
    surface_config.max_surfaces_per_component = 1;
    surface_config.max_width = UINT16_MAX;
    surface_config.max_height = UINT16_MAX;
    surface_config.max_frame_bytes = UINT32_MAX;
    surface_config.min_buffer_count = 2;
    surface_config.max_buffer_count = 3;
    surface_config.backend.struct_size = sizeof(surface_config.backend);
    surface_config.backend.context = &host;
    surface_config.backend.create = surface_create;
    surface_config.backend.write = surface_write;
    surface_config.backend.queue = surface_queue;
    surface_config.backend.configure = surface_configure;
    surface_config.backend.query = surface_query;
    surface_config.backend.close = surface_close;
    surface_config.backend.register_buffers = surface_register_buffers;
    surface_config.backend.acquire_buffer = surface_acquire_buffer;
    surface_config.backend.present_buffer = surface_present_buffer;
    surface_config.backend.peek_release = surface_peek_release;
    surface_config.backend.consume_release = surface_consume_release;
    surface_workspace = malloc(pxa_surface_service_workspace_size(&surface_config));
    if (surface_workspace == NULL || pxa_surface_service_init(surface_workspace,
        pxa_surface_service_workspace_size(&surface_config), host.runtime,
        &surface_config, &host.surfaces) != PXA_STATUS_OK ||
        pxa_surface_service_register(host.surfaces) != PXA_STATUS_OK) goto done;
    stage = "game render service";
    game_render_config.struct_size = sizeof(game_render_config);
    game_render_config.now_us = now_us;
    game_render_config.max_contexts = 2;
    game_render_config.max_contexts_per_component = 2;
    game_render_config.min_buffer_count = 2;
    game_render_config.max_buffer_count = 3;
    game_render_config.backend.struct_size = sizeof(game_render_config.backend);
    game_render_config.backend.context = &host;
    game_render_config.backend.create = game_render_create;
    game_render_config.backend.upload = surface_raster_upload;
    game_render_config.backend.submit = surface_raster_submit;
    game_render_config.backend.query = surface_raster_query;
    game_render_config.backend.close = surface_close;
    game_render_config.backend.bind_assets = surface_raster_bind_assets;
    game_render_workspace = malloc(
        pxa_game_render_service_workspace_size(&game_render_config));
    if (game_render_workspace == NULL ||
        pxa_game_render_service_init(
            game_render_workspace,
            pxa_game_render_service_workspace_size(&game_render_config),
            host.runtime, &game_render_config, &host.game_render) !=
            PXA_STATUS_OK ||
        pxa_game_render_service_register(host.game_render) != PXA_STATUS_OK)
        goto done;
    stage = "asset worker";
    if (manifest_uses_service(manifest,PXA_ASSETS_SERVICE_ID) ||
        (manifest_uses_service(manifest,PXA_AUDIO_SERVICE_ID) && manifest_has_music(manifest))) {
        if (pxa_package_file_find(manifest, (pxa_bytes_t){(const uint8_t *)PXA_ASSET_INDEX_PATH, sizeof(PXA_ASSET_INDEX_PATH) - 1})) {
            pxa_posix_asset_worker_config_t wc = {0};
            wc.package_root = host.package_root;
            wc.manifest = manifest;
            wc.cache.max_entries = 64;
            wc.cache.max_requests = 48;
            wc.cache.max_requests_per_owner = 32;
            wc.cache.max_pending = 16;
            if (!manifest_uses_service(manifest,PXA_ASSETS_SERVICE_ID)) {
                // Music borrows catalog metadata and uses its decoder task;
                // no Guest Assets requests can consume a resident cache here.
                wc.cache.max_entries=wc.cache.max_requests=wc.cache.max_requests_per_owner=wc.cache.max_pending=1;
            }
            wc.cache.resident_limit[0] = asset_setting("PXA_ASSET_INTERNAL_BYTES", 64u * 1024u, 1024u * 1024u);
            wc.cache.resident_limit[1] = asset_setting("PXA_ASSET_EXTERNAL_BYTES", 512u * 1024u, 16u * 1024u * 1024u);
            wc.cache.owner_limit[0] = wc.cache.resident_limit[0];
            wc.cache.owner_limit[1] = wc.cache.resident_limit[1];
            wc.max_catalog_bytes = 64u * 1024u;
            wc.metadata_allocator = &host.resource_allocators[PXA_MEMORY_EXTERNAL][PXA_MEMORY_METADATA];
            wc.temporary_allocator = &host.resource_allocators[PXA_MEMORY_EXTERNAL][PXA_MEMORY_TEMPORARY];
            static const pxa_image_codec_t *const cached_image_codecs[] = {&pxa_stream_png_codec};
            static const pxa_image_backend_t cached_image_backend = {cached_image_codecs, 1};
            wc.image_allocator = &host.resource_allocators[PXA_MEMORY_EXTERNAL][PXA_MEMORY_IMAGE];
            wc.image_backend = &cached_image_backend;
            wc.allocator_context = &host;
            wc.allocate = asset_allocate;
            wc.release = raster_asset_free;
            wc.notify_context = &host;
            wc.notify = asset_notify;
            wc.read_delay_us = (uint32_t)asset_setting("PXA_ASSET_READ_DELAY_US", 0, 1000000);
            pxa_posix_storage_gate_config_t io_config={
                asset_setting("PXA_STORAGE_BYTES_PER_SECOND",0,1000000000),
                (uint32_t)asset_setting("PXA_STORAGE_LATENCY_US",0,1000000)};
            fprintf(stderr,"PXA STORAGE CONFIG bytes_per_second=%llu latency_us=%u max_read=4096\n",
                (unsigned long long)io_config.bytes_per_second,io_config.latency_us);
            status=pxa_posix_storage_gate_create(&io_config,wc.metadata_allocator,&host.storage_gate);
            if(status) goto done;
            wc.storage_gate=host.storage_gate;
            status = pxa_posix_asset_worker_create(&wc, &host.asset_worker);
            if (status != PXA_STATUS_OK) {
                fprintf(stderr, "PXA asset worker status=%d\n", (int)status);
                goto done;
            }
        }
    }
    if (manifest_uses_service(manifest,PXA_ASSETS_SERVICE_ID)) {
        stage = "assets service";
        assets_config.struct_size = sizeof(assets_config);
        assets_config.max_pending = assets_config.max_pending_per_component = 16;
        assets_config.max_resources = assets_config.max_resources_per_component = 32;
        /* Product composition keeps the headless POSIX adapter independent
         * of LVGL while sharing the embedded scanline GIF implementation. */
        static const pxa_image_codec_t *const image_codecs[] = {
            &pxa_stream_png_codec, &pxa_posix_jpeg_codec, &pxa_lvgl_gif_codec};
        static const pxa_image_backend_t image_backend = {
            image_codecs, sizeof(image_codecs) / sizeof(image_codecs[0])};
        assets_config.image_backend = &image_backend;
        assets_config.image_allocator = &host.resource_allocators[PXA_MEMORY_EXTERNAL][PXA_MEMORY_IMAGE];
        assets_config.image_temporary_allocator = &host.resource_allocators[PXA_MEMORY_EXTERNAL][PXA_MEMORY_TEMPORARY];
        /* POSIX JPEG retains charged source chunks, PNG decodes incrementally;
         * GIF's independent ordinary/animation ceiling remains unchanged. */
        assets_config.image_max_encoded_bytes = PXA_IMAGE_ENCODED_MAX_BYTES;
        assets_config.backend = (pxa_assets_backend_t){&host, asset_find, asset_request, asset_query, asset_acquire, asset_release, asset_prefetch, asset_inspect,
            asset_read,asset_read_result,asset_read_release};
        assets_workspace = malloc(pxa_assets_service_workspace_size(&assets_config));
        if (!assets_workspace || pxa_assets_service_init(assets_workspace,
            pxa_assets_service_workspace_size(&assets_config), host.runtime, &assets_config, &host.assets) != PXA_STATUS_OK ||
            pxa_assets_service_register(host.assets) != PXA_STATUS_OK) goto done;
    }
    const pxsys_desktop_host_extensions_config_t extension_config = {
        host.runtime, host.permissions, host.assets,
        &host.resource_allocators[PXA_MEMORY_EXTERNAL][PXA_MEMORY_FRAME]};
    host.host_extensions = pxsys_desktop_host_extensions_create(&extension_config);
    stage = "log service";
    log_config.struct_size = sizeof(log_config);
    log_config.write = simulator_log_write;
    log_config.app_id = manifest->app_id;
    log_config.max_message_bytes = PXA_LOG_MAX_MESSAGE_BYTES;
    log_workspace = malloc(pxa_log_service_workspace_size(&log_config));
    if (log_workspace == NULL ||
        pxa_log_service_init(log_workspace,
                             pxa_log_service_workspace_size(&log_config),
                             host.runtime, &log_config, &host.log) !=
            PXA_STATUS_OK ||
        pxa_log_service_register(host.log) != PXA_STATUS_OK)
        goto done;
    stage = "device service";
    device_config.struct_size = sizeof(device_config);
    device_config.get_mac = desktop_get_mac;
    device_config.permissions = host.permissions;
    device_config.target =
#ifdef _WIN32
        "windows-x86_64";
#else
        "linux-x86_64";
#endif
    device_config.architecture = "x86_64";
    device_config.engine = "wamr";
    device_config.engine_abi = PXSYS_WAMR_ENGINE_ABI;
    device_config.formats = PXA_DEVICE_FORMAT_WASM | PXA_DEVICE_FORMAT_AOT;
    device_workspace = malloc(pxa_device_service_workspace_size(&device_config));
    if (device_workspace == NULL ||
        pxa_device_service_init(device_workspace,
                                pxa_device_service_workspace_size(
                                    &device_config),
                                host.runtime, &device_config, &host.device) !=
            PXA_STATUS_OK ||
        pxa_device_service_register(host.device) != PXA_STATUS_OK)
        goto done;
    if (manifest_uses_service(manifest, PXA_SENSOR_SERVICE_ID)) {
        stage = "sensor service";
        const char *temperature = getenv("PXA_SIM_SENSOR_TEMPERATURE_MILLI_CELSIUS");
        if (temperature != NULL) {
            char *end;
            errno = 0;
            long value = strtol(temperature, &end, 10);
            if (errno || end == temperature || *end || value < INT32_MIN || value > INT32_MAX) {
                fprintf(stderr, "Invalid PXA_SIM_SENSOR_TEMPERATURE_MILLI_CELSIUS\n");
                goto done;
            }
            host.sensor_temperature_milli_celsius = (int32_t)value;
            sensor_descriptor.id = 1;
            static const uint8_t temperature_semantic[] = "ambient.temperature";
            sensor_descriptor.semantic = (pxa_bytes_t){temperature_semantic,
                sizeof(temperature_semantic) - 1};
            sensor_descriptor.unit = PXA_SENSOR_UNIT_MILLI_CELSIUS;
            sensor_descriptor.dimensions = 1;
            sensor_descriptor.min_period_ms = 100;
            sensor_descriptor.max_period_ms = 60000;
            sensor_config.descriptors = &sensor_descriptor;
            sensor_config.descriptor_count = 1;
            fprintf(stderr, "PXA SIM SENSOR ambient.temperature=%ld milli-celsius\n", value);
        }
        sensor_config.struct_size = sizeof(sensor_config);
        sensor_config.max_subscriptions = PRODUCT_COMPONENTS * 2;
        sensor_config.max_subscriptions_per_component = 2;
        sensor_config.provider_context = &host;
        sensor_config.subscribe = desktop_sensor_subscribe;
        sensor_config.read = desktop_sensor_read;
        sensor_config.unsubscribe = desktop_sensor_unsubscribe;
        sensor_config.permissions = host.permissions;
        size_t workspace_size = pxa_sensor_service_workspace_size(&sensor_config);
        sensor_workspace = malloc(workspace_size);
        if (sensor_workspace == NULL || !workspace_size ||
            pxa_sensor_service_init(sensor_workspace, workspace_size, host.runtime,
                                    &sensor_config, &host.sensor) != PXA_STATUS_OK ||
            pxa_sensor_service_register(host.sensor) != PXA_STATUS_OK) goto done;
    }
    {
        size_t bytes=pxa_video_service_workspace_size(); video_workspace=malloc(bytes);
        if (!video_workspace || pxa_video_service_init(video_workspace,bytes,host.runtime,NULL,&host.video) ||
            pxa_video_service_register(host.video)) goto done;
    }
    if (options.bluetooth && manifest_uses_service(manifest, PXA_BLUETOOTH_SERVICE_ID)) {
        size_t bytes = pxa_bluetooth_service_workspace_size();
        bluetooth_workspace = malloc(bytes);
        if (!bluetooth_workspace || pxa_bluetooth_service_init(bluetooth_workspace, bytes,
                host.runtime, host.permissions, options.bluetooth, &host.bluetooth) != PXA_STATUS_OK ||
            pxa_bluetooth_service_register(host.bluetooth) != PXA_STATUS_OK) goto done;
    }
    // The simulator reports the standard service with no physical actuator.
    {
        size_t workspace_size = pxa_haptics_service_workspace_size();
        haptics_workspace = malloc(workspace_size);
        if (!haptics_workspace || pxa_haptics_service_init(haptics_workspace, workspace_size,
            host.runtime, host.permissions, NULL, &host.haptics) != PXA_STATUS_OK ||
            pxa_haptics_service_register(host.haptics) != PXA_STATUS_OK) goto done;
    }
    if (manifest_uses_service(manifest, PXA_NET_SERVICE_ID)) {
        pxa_lease_limits_t wait_limits;
        pxa_lease_limits_init(&wait_limits);
        wait_limits.max_leases = 4;
        wait_limits.max_leases_per_component = 2;
        size_t wait_size = pxa_lease_service_workspace_size(&wait_limits);
        io_wait_workspace = malloc(wait_size);
        if (!io_wait_workspace || pxa_lease_service_init(io_wait_workspace,
            wait_size, host.runtime, &wait_limits, &host.io_waits) != PXA_STATUS_OK ||
            pxa_lease_service_register(host.io_waits) != PXA_STATUS_OK) goto done;
    }
    stage = "net service";
    if (!pxsys_desktop_net_backend(&net_backend,
                                   desktop_net_completion_ready, &host))
        goto done;
    net_config.struct_size = sizeof(net_config);
    net_config.max_pending_requests = 4;
    net_config.max_requests_per_component = 12;
    net_config.max_response_streams = 16;
    net_config.max_headers = PXA_NET_MAX_HEADERS;
    net_config.max_response_bytes = 262144;
    net_config.max_inline_body_bytes = 65536;
    net_config.max_request_header_bytes = 1024;
    net_config.max_response_header_bytes = 1024;
    net_config.min_timeout_ms = 100;
    net_config.default_timeout_ms = 15000;
    net_config.max_timeout_ms = PXA_NET_MAX_STREAM_TIMEOUT_MS;
    net_config.backend = net_backend;
    net_config.permissions = host.permissions;
    net_config.local = pxsys_desktop_lan_backend();
    net_workspace = malloc(pxa_net_service_workspace_size(&net_config));
    if (net_workspace == NULL ||
        pxa_net_service_init(net_workspace,
                             pxa_net_service_workspace_size(&net_config),
                             host.runtime, &net_config, &host.net) !=
            PXA_STATUS_OK ||
        pxa_net_service_register(host.net) != PXA_STATUS_OK)
        goto done;
    stage = "work service";
    for (uint16_t index = 0; index < manifest->component_count; ++index) {
        if (manifest->components[index].kind != PXA_COMPONENT_KIND_JOB)
            continue;
        if (job_component_count == PRODUCT_COMPONENTS) goto done;
        job_components[job_component_count++] = manifest->components[index].id;
    }
    pxa_scheduler_config_init(&scheduler_config);
    scheduler_config.job_components = job_components;
    scheduler_config.job_component_count = job_component_count;
    scheduler_config.clock = work_now_ms;
    scheduler_store_config.struct_size = sizeof(scheduler_store_config);
    scheduler_store_config.backend = storage_backend;
    scheduler_store_config.key = (pxa_bytes_t){
        (const uint8_t *)"work.v1", sizeof("work.v1") - 1u};
    scheduler_store_config.max_entries = scheduler_config.max_entries;
    scheduler_store_config.epoch = now_us(NULL) ^
        ((uint64_t)getpid() << 32);
    if (scheduler_store_config.epoch == 0) scheduler_store_config.epoch = 1;
    scheduler_store_workspace = malloc(
        pxa_posix_scheduler_store_workspace_size(&scheduler_store_config));
    if (scheduler_store_workspace == NULL ||
        pxa_posix_scheduler_store_init(
            scheduler_store_workspace,
            pxa_posix_scheduler_store_workspace_size(&scheduler_store_config),
            &scheduler_store_config, &scheduler_store,
            &scheduler_storage) != PXA_STATUS_OK) goto done;
    scheduler_config.store = scheduler_storage;
    scheduler_config.work_context = &host;
    scheduler_config.complete_work = work_complete;
    scheduler_config.cancel_work = work_cancel;
    scheduler_workspace = malloc(
        pxa_scheduler_service_workspace_size(&scheduler_config));
    if (scheduler_workspace == NULL ||
        pxa_scheduler_service_init(scheduler_workspace,
            pxa_scheduler_service_workspace_size(&scheduler_config),
            host.runtime, &scheduler_config, &host.scheduler) != PXA_STATUS_OK ||
        pxa_scheduler_load(host.scheduler) != PXA_STATUS_OK ||
        pxa_scheduler_service_register(host.scheduler) != PXA_STATUS_OK)
        goto done;
    engine_config.struct_size = sizeof(engine_config); engine_config.host_context = &host;
    stage = "WAMR engine";
    engine_config.open_artifact = pxa_wamr_open_artifact_file; engine_config.now_us = now_us;
    engine_config.prepare_start = prepare_start; engine_config.max_components = PRODUCT_COMPONENTS;
    engine_config.wasi_enabled = 1; engine_config.allocate_artifact = allocate_memory;
    engine_config.release_artifact = release_memory; engine_config.allocate_runtime = allocate_memory;
    engine_config.reallocate_runtime = reallocate_memory;
    engine_config.release_runtime = release_memory;
    /* Main-loop Guests also run inside the system shell. Their event waits
     * must service the shell's controls and lifecycle while owning the stack. */
    engine_config.cooperate = desktop_native_cooperate;
    engine_workspace = malloc(pxa_wamr_engine_workspace_size(&engine_config));
    if (engine_workspace == NULL || pxa_wamr_engine_init(engine_workspace,
        pxa_wamr_engine_workspace_size(&engine_config), &engine_config, &host.engine,
        &host.engine_ops) != PXA_STATUS_OK) goto done;
    pxa_wamr_engine_set_runtime(host.engine, host.runtime);
    stage = "start configuration";
    if (configure_start_locale(&host, 1, &ui_config) != PXA_STATUS_OK) goto done;
    capabilities[0].service = PXA_SERVICE_CORE; capabilities[0].version.major = 0; capabilities[0].version.minor = PXA_CORE_SERVICE_MINOR;
    capabilities[1].service = PXA_WINDOW_SERVICE_ID; capabilities[1].version.major = PXA_WINDOW_SERVICE_MAJOR; capabilities[1].version.minor = PXA_WINDOW_SERVICE_MINOR;
    capabilities[2].service = PXA_UI_SERVICE_ID; capabilities[2].version.major = PXA_UI_SERVICE_MAJOR; capabilities[2].version.minor = PXA_UI_SERVICE_MINOR;
    capabilities[2].features = ui_config.features;
    capabilities[3].service = PRODUCT_CLOCK_SERVICE;
    capabilities[3].version.major = PXA_CLOCK_SERVICE_MAJOR;
    capabilities[3].version.minor = PXA_CLOCK_SERVICE_MINOR;
    capabilities[3].features = PXA_CLOCK_FEATURE_TIMING;
    capabilities[4].service = PXA_AUDIO_SERVICE_ID; capabilities[4].version.major = PXA_AUDIO_SERVICE_MAJOR; capabilities[4].version.minor = PXA_AUDIO_SERVICE_MINOR;
    capabilities[5].service = PXA_PERMISSION_SERVICE_ID; capabilities[5].version.major = 0; capabilities[5].version.minor = 1;
    capabilities[6].service = PXA_STORAGE_SERVICE_ID; capabilities[6].version.major = 0; capabilities[6].version.minor = 1;
    capabilities[7].service = PXA_SURFACE_SERVICE_ID;
    capabilities[7].version = (pxa_package_version_t){PXA_SURFACE_SERVICE_MAJOR, PXA_SURFACE_SERVICE_MINOR};
    capabilities[8].service = PXA_GAME_RENDER_SERVICE_ID; capabilities[8].version.major = PXA_GAME_RENDER_SERVICE_MAJOR; capabilities[8].version.minor = PXA_GAME_RENDER_SERVICE_MINOR;
    capabilities[9].service = PXA_LOG_SERVICE_ID; capabilities[9].version.major = PXA_LOG_SERVICE_MAJOR; capabilities[9].version.minor = PXA_LOG_SERVICE_MINOR;
    capabilities[10].service = PXA_DEVICE_SERVICE_ID; capabilities[10].version.major = PXA_DEVICE_SERVICE_MAJOR; capabilities[10].version.minor = PXA_DEVICE_SERVICE_MINOR;
    capabilities[11].service = PXA_NET_SERVICE_ID; capabilities[11].version.major = PXA_NET_SERVICE_MAJOR; capabilities[11].version.minor = PXA_NET_SERVICE_MINOR;
    capabilities[12].service = PXA_FS_SERVICE_ID; capabilities[12].version.major = PXA_FS_SERVICE_MAJOR; capabilities[12].version.minor = PXA_FS_SERVICE_MINOR;
    capabilities[12].features = PXA_FS_FEATURE_SCOPED_ROOTS |
        PXA_FS_FEATURE_APP_MEDIA_ROOT | PXA_FS_FEATURE_APP_MEDIA_PATH | PXA_FS_FEATURE_READ_AT | PXA_FS_FEATURE_FILE_IMPORT | PXA_FS_FEATURE_ASYNC_ATOMIC_WRITE;
    capabilities[13].service = PXA_IPC_SERVICE_ID; capabilities[13].version.major = PXA_IPC_SERVICE_MAJOR; capabilities[13].version.minor = PXA_IPC_SERVICE_MINOR;
    capabilities[14].service = PXA_WASI_SERVICE_ID; capabilities[14].version.major = PXA_WASI_SERVICE_MAJOR; capabilities[14].version.minor = PXA_WASI_SERVICE_MINOR;
    capabilities[14].features = PXA_WASI_FEATURE_CLOCKS | PXA_WASI_FEATURE_RANDOM;
    capabilities[15].service = PXA_STORE_INSTALLER_SERVICE_ID;
    capabilities[15].version.major = 0;
    /* Browsing supports the current identity-aware wire interface. Optional
     * installation/namespace commands complete as unsupported, and no resource
     * or placement features are advertised by this standalone browser. */
    capabilities[15].version.minor = 7;
    activation.core_version.major = PXA_CORE_VERSION_MAJOR;
    activation.core_version.minor = PXA_CORE_VERSION_MINOR;
    activation.execution_models = pxa_wamr_engine_execution_models(host.engine);
    capabilities[8].features |= PXA_GAME_RENDER_FEATURE_ASSET_BINDINGS |
        PXA_GAME_RENDER_FEATURE_EXACT_INDEXED_BLIT |
        PXA_GAME_RENDER_FEATURE_PRIORITY_TILE_BATCHES |
        PXA_GAME_RENDER_FEATURE_BORROWED_INDEXED_BLIT;
    capabilities[16].service = PXA_ASSETS_SERVICE_ID;
    capabilities[16].version.major = PXA_ASSETS_SERVICE_MAJOR;
    capabilities[16].version.minor = PXA_ASSETS_SERVICE_MINOR;
    capabilities[16].features = PXA_ASSETS_FEATURE_IMAGE_DECODE | PXA_ASSETS_FEATURE_IMAGE_FRAMES |
        PXA_ASSETS_FEATURE_LARGE_IMAGES | PXA_ASSETS_FEATURE_IMAGE_INPUT_LIMITS;
    capabilities[17].service = PXA_SENSOR_SERVICE_ID;
    capabilities[17].version.major = PXA_SENSOR_SERVICE_MAJOR;
    capabilities[17].version.minor = PXA_SENSOR_SERVICE_MINOR;
    capabilities[18].service = PXA_WORK_SERVICE_ID;
    capabilities[18].version.major = PXA_WORK_SERVICE_MAJOR;
    capabilities[18].version.minor = PXA_WORK_SERVICE_MINOR;
    capabilities[19].service = PXA_IME_SERVICE_ID;
    capabilities[19].version = (pxa_package_version_t){PXA_IME_SERVICE_MAJOR, PXA_IME_SERVICE_MINOR};
    capabilities[19].features = PXA_IME_FEATURE_ALL;
    capabilities[20].service = PXA_HAPTICS_SERVICE_ID;
    capabilities[20].version = (pxa_package_version_t){PXA_HAPTICS_SERVICE_MAJOR, PXA_HAPTICS_SERVICE_MINOR};
    capabilities[21].service = PXA_VIDEO_SERVICE_ID;
    capabilities[21].version = (pxa_package_version_t){PXA_VIDEO_SERVICE_MAJOR,PXA_VIDEO_SERVICE_MINOR};
    activation.services = capabilities; activation.service_count = 22;
    if (options.bluetooth) {
        capabilities[22].service = PXA_BLUETOOTH_SERVICE_ID;
        capabilities[22].features = options.bluetooth->capabilities;
        capabilities[22].version = (pxa_package_version_t){PXA_BLUETOOTH_SERVICE_MAJOR, PXA_BLUETOOTH_SERVICE_MINOR};
        activation.service_count++;
    }
    host.ime_capabilities = &activation; host.ime_profile = &profile;
#ifdef _WIN32
    profile.target = (pxa_bytes_t){(const uint8_t *)"windows-x86_64", sizeof("windows-x86_64") - 1u};
#else
    profile.target = (pxa_bytes_t){(const uint8_t *)"linux-x86_64", sizeof("linux-x86_64") - 1u};
#endif
    profile.engine = (pxa_bytes_t){(const uint8_t *)"wamr", 4};
    profile.engine_abi = (pxa_bytes_t){(const uint8_t *)PXSYS_WAMR_ENGINE_ABI,
                                       sizeof(PXSYS_WAMR_ENGINE_ABI) - 1u};
    profile.memory_model = PXA_MEMORY_WASM32;
    plan_workspace = malloc(pxa_activation_plan_workspace_size(manifest->component_count));
    stage = "activation plan";
    status = plan_workspace == NULL ? PXA_STATUS_RESOURCE_LIMIT :
        pxa_activation_plan_prepare(plan_workspace,
            pxa_activation_plan_workspace_size(manifest->component_count), manifest, &activation,
            &profile, (pxa_bytes_t){(const uint8_t *)host.package_root, strlen(host.package_root)}, &plan);
    if (status != PXA_STATUS_OK) {
        /* A stale package built against an older engine/service profile is the
         * common cause; name it so the fix (rebuild + reinstall) is obvious. */
        fprintf(stderr,
                "PXA activation plan status=%d for %.*s %.*s "
                "(rebuild and reinstall the package if the ABI changed)\n",
                (int)status, (int)manifest->app_id.size,
                (const char *)manifest->app_id.data,
                (int)manifest->version.size,
                (const char *)manifest->version.data);
        goto done;
    }
    coordinator_workspace = malloc(pxa_activation_coordinator_workspace_size(plan));
    stage = "activation coordinator";
    if (coordinator_workspace == NULL || pxa_activation_coordinator_init(coordinator_workspace,
        pxa_activation_coordinator_workspace_size(plan), host.runtime, plan, &host.engine_ops,
        &host.coordinator) != PXA_STATUS_OK) goto done;
    host.manifest = manifest;
    if (pxa_ipc_broker_set_endpoint_resolver(host.ipc, &host,
                                              resolve_ipc_endpoint) !=
        PXA_STATUS_OK) goto done;
    for (uint16_t index = 0; index < manifest->ipc_endpoint_count; ++index)
        if (pxa_ipc_endpoint_declare(
                host.ipc, manifest->ipc_endpoints[index].name) !=
            PXA_STATUS_OK) goto done;
    stage = "main component start";
    status = pxa_activation_activate(host.coordinator,
        (pxa_bytes_t){(const uint8_t *)"main", 4}, 1, &component);
    if (status != PXA_STATUS_OK) {
        fprintf(stderr, "PXA main component start status=%d\n", (int)status);
        goto done;
    }
    pxsys_desktop_host_extensions_foreground(host.host_extensions,
        host.focused ? component : PXA_COMPONENT_INVALID);
    /* An embedded system UI owns Home and Back; installing the standalone
     * strips would shadow its gesture handling. */
    if (owns_display) {
        install_system_gestures(&host);
        host.input_window_id = SDL_GetWindowID(lv_sdl_window_get_window(display));
        SDL_AddEventWatch(product_key_event_watch, &host);
        key_event_watch_added = 1;
    }
    desktop_controller_init(&controller,
        SDL_GetWindowID(lv_sdl_window_get_window(display)));
    controller_started = 1;
    stage = "shape mask";
    if (owns_display && !install_shape_mask(display, &options, &shape_mask))
        goto done;
    stage = "PXADB control socket";
    if (owns_display && options.pxadb_control_socket != NULL &&
        !pxsys_pxadb_control_start(&pxadb_control,
                                   options.pxadb_control_socket, display,
                                   NULL, NULL))
        goto done;
    host.native_control = &pxadb_control;
    host.native_pump = pump;
    host.native_pump_context = pump_context;
    host.native_ui = lvgl_ui;
    pxadb_control.inspect_context = &host;
    pxadb_control.inspect_ui = pxsys_product_simulator_inspect_ui;
    pxadb_control.runtime_info = pxsys_product_simulator_runtime_info;
    host.native_theme = &lvgl_config.theme;
    host.native_controller = &controller;
    host.native_controller_previous = &controller_previous;
    host.native_controller_refreshed = &controller_refreshed;
    stage = "event loop";
    /* A main-loop callback may run until Home; input and screenshot controls
     * must be ready before delivering even the startup completion events. */
    status = pxa_window_flush_metrics(host.window, component);
    dispatch_component_events(&host);
    if (status == PXA_STATUS_RESOURCE_LIMIT) {
        (void)pxa_window_flush_metrics(host.window, component);
        dispatch_component_events(&host);
    }
    while (lv_display_get_default() != NULL) {
        const uint64_t loop_start_us = trace_loop ? now_us(NULL) : 0;
        uint64_t pre_end_us = 0, lvgl_end_us = 0, post_end_us = 0;
        if (trace_loop) {
            if (perf_window_start_us == 0) perf_window_start_us = loop_start_us;
            if (previous_loop_start_us != 0) {
                const uint64_t gap = loop_start_us - previous_loop_start_us;
                loop_gap_total_us += gap;
                if (gap > loop_gap_max_us) loop_gap_max_us = gap;
            }
            previous_loop_start_us = loop_start_us;
        }
        pxsys_pxadb_control_poll(&pxadb_control);
        if (pump != NULL) pump(pump_context);
        if (SDL_AtomicGet(&host.home_requested)) host.exit_requested = 1;
        if (host.exit_requested) break;
        if (SDL_AtomicGet(&host.back_requested) &&
            (desktop_media_import_back(host.media_root) ||
             pxa_window_queue_back(host.window, host.active_component) == PXA_STATUS_OK))
            SDL_AtomicSet(&host.back_requested, 0);
        sync_host_theme(&host, lvgl_ui, &lvgl_config.theme);
        dispatch_lifecycle(&host);
        desktop_media_import_theme(&media_root,&lvgl_config.theme,host.host_theme,host.locale);
        desktop_media_import_poll(&media_root);
        dispatch_controller(&host, &controller, &controller_previous, &controller_refreshed);
        dispatch_volume_keys(&host);
        /* Services can complete without producing a UI or clock event. */
        dispatch_component_events(&host);
        if (pump_work(&host) != PXA_STATUS_OK) {
            stage = "work dispatch";
            goto done;
        }
        if (trace_loop) pre_end_us = now_us(NULL);
#ifdef PXSYS_PRODUCT_FRAME_OBSERVER
        const uint64_t lvgl_start_us = now_us(NULL);
#endif
        uint32_t delay = lv_timer_handler();
        if (lv_display_get_default() == NULL) break;
#ifdef PXSYS_PRODUCT_FRAME_OBSERVER
        if (pending_frame_id != 0) {
            PXSYS_PRODUCT_FRAME_OBSERVER(pump_context, &host,
                pending_frame_id, pending_tick_cpu_us +
                now_us(NULL) - lvgl_start_us);
            pending_frame_id = 0;
        }
#endif
        if (trace_loop) lvgl_end_us = now_us(NULL);
        if (drain_surface_updates(&host) < 0) goto done;
#ifdef PXSYS_PRODUCT_FRAME_OBSERVER
        const uint64_t rendered_before_tick = host.raster_telemetry.rendered_frames;
        const uint64_t tick_start_us = now_us(NULL);
#endif
        drain_net_completions(&host);
        if (host.io_waits) {
            pxa_component_t waiting[4];
            size_t waiting_count = 0;
            (void)pxa_lease_revoke_expired(host.io_waits, waiting, 4, &waiting_count);
            if (waiting_count) dispatch_component_events(&host);
        }
        dispatch_clock_tick(&host);
        if (drain_surface_updates(&host) < 0) goto done;
#ifdef PXSYS_PRODUCT_FRAME_OBSERVER
        if (host.raster_telemetry.rendered_frames > rendered_before_tick) {
            pending_frame_id = host.raster_telemetry.rendered_frames;
            pending_tick_cpu_us = now_us(NULL) - tick_start_us;
        }
#endif
        if (trace_loop) post_end_us = now_us(NULL);
        if (delay < 1) delay = 1;
        if (delay > 16) delay = 16;
        delay = limit_delay_to_clock_deadline(&host, delay);
        if (SDL_AtomicGet(&host.asset_ready)) delay = 1;
        if (!pxsys_desktop_net_wait(&net_backend, delay)) SDL_Delay(delay);
        if (trace_loop) {
            const uint64_t sleep_end_us = now_us(NULL);
            const uint64_t pre_us = pre_end_us - loop_start_us;
            const uint64_t lvgl_us = lvgl_end_us - pre_end_us;
            const uint64_t post_us = post_end_us - lvgl_end_us;
            const uint64_t sleep_us = sleep_end_us - post_end_us;
            pre_total_us += pre_us;
            lvgl_total_us += lvgl_us;
            post_total_us += post_us;
            sleep_total_us += sleep_us;
            if (pre_us > pre_max_us) pre_max_us = pre_us;
            if (lvgl_us > lvgl_max_us) lvgl_max_us = lvgl_us;
            if (post_us > post_max_us) post_max_us = post_us;
            if (sleep_us > sleep_max_us) sleep_max_us = sleep_us;
            ++perf_loops;
            if (sleep_end_us - perf_window_start_us >= UINT64_C(2000000)) {
                fprintf(stderr,
                        "PXA SIM LOOP samples=%u gap_avg_us=%llu gap_max_us=%llu "
                        "pre_avg_us=%llu pre_max_us=%llu "
                        "lvgl_avg_us=%llu lvgl_max_us=%llu "
                        "post_avg_us=%llu post_max_us=%llu "
                        "sleep_avg_us=%llu sleep_max_us=%llu\n",
                        perf_loops,
                        (unsigned long long)(loop_gap_total_us / perf_loops),
                        (unsigned long long)loop_gap_max_us,
                        (unsigned long long)(pre_total_us / perf_loops),
                        (unsigned long long)pre_max_us,
                        (unsigned long long)(lvgl_total_us / perf_loops),
                        (unsigned long long)lvgl_max_us,
                        (unsigned long long)(post_total_us / perf_loops),
                        (unsigned long long)post_max_us,
                        (unsigned long long)(sleep_total_us / perf_loops),
                        (unsigned long long)sleep_max_us);
                perf_window_start_us = sleep_end_us;
                loop_gap_total_us = loop_gap_max_us = 0;
                pre_total_us = pre_max_us = 0;
                lvgl_total_us = lvgl_max_us = 0;
                post_total_us = post_max_us = 0;
                sleep_total_us = sleep_max_us = 0;
                perf_loops = 0;
            }
        }
    }
    result = 0;
done:
    desktop_media_import_cleanup(&media_root);
    if (controller_started) desktop_controller_deinit(&controller);
    if (key_event_watch_added) SDL_DelEventWatch(product_key_event_watch, &host);
    if (control_bind != NULL) control_bind(window_context, NULL, NULL, NULL);
    pxsys_pxadb_control_stop(&pxadb_control);
    if (result != 0) fprintf(stderr, "PXA product simulator failed at %s\n", stage);
    if (host.ime_keyboard) { pxa_lvgl_ime_destroy(host.ime_keyboard); host.ime_keyboard = NULL; }
    ime_stop(&host);
    if (host.coordinator != NULL && lv_display_get_default() != NULL)
        pxa_activation_deactivate_all(host.coordinator, PXA_STOP_SHUTDOWN);
    audio_stop_worker(&host);
    fprintf(stderr,"PXA MUSIC INPUT read_bytes=%llu read_calls=%llu\n",
        (unsigned long long)host.music_read_bytes,
        (unsigned long long)host.music_read_calls);
    if (host.audio_device != 0) SDL_CloseAudioDevice(host.audio_device);
    audio_release_all_sounds(&host);
    if (host.engine != NULL) pxa_wamr_engine_deinit(host.engine);
    if (lv_display_get_default() != NULL) {
        if (lvgl_ui != NULL) pxa_lvgl_ui_deinit(lvgl_ui);
        if (host.ui != NULL) pxa_ui_service_deinit(host.ui);
    }
    if (host.display_font != NULL) lv_freetype_font_delete(host.display_font);
    if (host.headline_font != NULL) lv_freetype_font_delete(host.headline_font);
    if (host.title_font != NULL) lv_freetype_font_delete(host.title_font);
    if (host.body_font != NULL) lv_freetype_font_delete(host.body_font);
    if (host.label_font != NULL) lv_freetype_font_delete(host.label_font);
    if (host.caption_font != NULL) lv_freetype_font_delete(host.caption_font);
    pxa_bluetooth_service_deinit(host.bluetooth);
    if (host.runtime != NULL) pxa_runtime_deinit(host.runtime);
    pxsys_desktop_host_extensions_destroy(host.host_extensions);
    host.host_extensions = NULL;
    pxa_fs_service_atomic_shutdown_begin(fs);
    if(fs_executor.thread) {
        SDL_LockMutex(fs_executor.queue_mutex);fs_executor.stopping=1;
        SDL_CondSignal(fs_executor.condition);SDL_UnlockMutex(fs_executor.queue_mutex);
        SDL_WaitThread(fs_executor.thread,NULL);
    }
    pxa_fs_service_atomic_shutdown_finish(fs);
    if(fs_executor.condition)SDL_DestroyCond(fs_executor.condition);
    if(fs_executor.backend_mutex)SDL_DestroyMutex(fs_executor.backend_mutex);
    if(fs_executor.queue_mutex)SDL_DestroyMutex(fs_executor.queue_mutex);
    free(fs_atomic_workspace);
    pxsys_desktop_net_shutdown(&net_backend);
    if (host.asset_worker != NULL) {
        pxa_asset_cache_stats_t stats;
        size_t metadata;
        pxa_posix_asset_worker_stats(host.asset_worker, &stats, &metadata);
        fprintf(stderr, "PXA ASSETS peak_internal=%zu peak_external=%zu metadata=%zu native_stack=%zu hits=%llu evictions=%llu failures=%llu pressure_retries=%llu prefetch_requests=%llu prefetch_failures=%llu\n",
            stats.peak_charged[0], stats.peak_charged[1], metadata,
            pxa_posix_asset_worker_stack_bytes(host.asset_worker),
            (unsigned long long)stats.cache_hits, (unsigned long long)stats.evictions,
            (unsigned long long)stats.load_failures, (unsigned long long)stats.pressure_retries,
            (unsigned long long)stats.prefetch_requests, (unsigned long long)stats.prefetch_failures);
        while (pxa_posix_asset_worker_destroy(host.asset_worker) == PXA_STATUS_WOULD_BLOCK) SDL_Delay(1);
        host.asset_worker = NULL;
    }
    pxa_posix_storage_stats_t io_stats;
    pxa_posix_storage_gate_stats(host.storage_gate,&io_stats);
    for (unsigned lane=0;lane<2;++lane) {
        pxa_posix_storage_lane_t *s=&io_stats.lanes[lane];
        fprintf(stderr,"PXA STORAGE lane=%u reads=%llu bytes=%llu wait_us=%llu max_wait_us=%llu service_us=%llu max_service_us=%llu max_read=%u errors=%llu elapsed_us=%llu stalls=%llu stall_us=%llu\n",
            lane,(unsigned long long)s->reads,(unsigned long long)s->bytes,(unsigned long long)s->wait_us,
            (unsigned long long)s->max_wait_us,(unsigned long long)s->service_us,(unsigned long long)s->max_service_us,
            s->max_read_bytes,(unsigned long long)s->errors,(unsigned long long)io_stats.elapsed_us,
            (unsigned long long)io_stats.stalls,(unsigned long long)io_stats.stall_requested_us);
    }
    fprintf(stderr,"PXA MUSIC BUFFER underruns=%llu recoveries=%llu missing_samples=%llu consumed=%llu high_water=%u low_water=%u low_water_valid=%u ready_max_us=%llu\n",
        (unsigned long long)host.music_buffer.underruns,(unsigned long long)host.music_buffer.recoveries,
        (unsigned long long)host.music_buffer.missing_samples,(unsigned long long)host.music_buffer.consumed_samples,
        host.music_buffer.high_water,host.music_buffer.low_water,host.music_buffer.low_water_valid,
        (unsigned long long)host.music_ready_max_us);
    fprintf(stderr,"PXA MUSIC DECODE calls=%llu total_us=%llu max_us=%llu excludes_input_io=1\n",
        (unsigned long long)host.music_decode_calls,(unsigned long long)host.music_decode_us,
        (unsigned long long)host.music_decode_max_us);
    pxa_posix_storage_gate_destroy(host.storage_gate); host.storage_gate=NULL;
    if (host.resource_mutex) {
        pxa_memory_stats_t stats;
        pxa_memory_budget_stats(&host.resource_budget, 0, &stats);
        fprintf(stderr, "PXA RESOURCE BUDGET peak_internal=%zu peak_external=%zu remaining_internal=%zu remaining_external=%zu denied=%llu counter_storage=%zu allocator_storage=%zu\n",
            stats.peak[0], stats.peak[1], stats.charged[0], stats.charged[1],
            (unsigned long long)stats.denied, sizeof(host.resource_budget), sizeof(host.resource_allocators));
        fprintf(stderr, "PXA TEMPORARY BUDGET peak_internal=%zu peak_external=%zu limit_internal=%zu limit_external=%zu\n",
            stats.temporary_peak[0], stats.temporary_peak[1],
            host.resource_budget.config.temporary_limit[0], host.resource_budget.config.temporary_limit[1]);
        if (resource_memory_end(&host) != PXA_STATUS_OK) {
            fprintf(stderr, "PXA resource allocations remain at shutdown\n");
            result = 1;
        }
    }
    free(host.ime_workspace); free(host.ime_directory);
    free(assets_workspace);
    if (posix_fs != NULL) pxa_posix_fs_deinit(posix_fs);
    desktop_media_deinit(&media_root);
    if (scheduler_store != NULL) pxa_posix_scheduler_store_deinit(scheduler_store);
    if (posix_storage != NULL) pxa_posix_storage_deinit(posix_storage);
    if (installer != NULL) pxa_posix_installer_deinit(installer);
    free(coordinator_workspace); free(plan_workspace); free(engine_workspace); free(lvgl_workspace);
    free(log_workspace); free(game_render_workspace); free(surface_workspace);
    free(device_workspace); free(net_workspace); free(io_wait_workspace);
    free(sensor_workspace);
    free(bluetooth_workspace);
    free(haptics_workspace); free(video_workspace);
    free(ui_workspace); free(window_workspace); free(permission_workspace); free(runtime_workspace); free(package_result.manifest_workspace);
    free(fs_service_workspace); free(fs_backend_workspace); free(fs_path); free(fs_parent);
    free(ipc_workspace);
    free(scheduler_workspace);
    free(scheduler_store_workspace);
    free(storage_service_workspace); free(storage_workspace); free(storage_path); free(storage_parent); free(default_state_root);
    free(package_result.encoded); free(installer_workspace); free(public_key);
    if (owns_display && display != NULL && lv_display_get_default() != NULL) {
        lv_display_delete(display);
        // SDL retains its init flag and event timer outside LVGL's globals.
        // Reset them before lv_deinit frees the timer, so a second standalone
        // run installs a fresh tick callback and input event pump.
        lv_sdl_quit();
        lv_deinit();
    }
    free(shape_mask.pixels);
    return result;
}

bool pxsys_product_simulator_update_input_method(void *runner, const char *directory) {
    product_host_t *host=runner;
    if (!host || (directory && strlen(directory)>1023)) return false;
    char *copy=directory && *directory ? strdup(directory) : NULL;
    if (directory && *directory && !copy) return false;
    if (host->ime_keyboard) pxa_lvgl_ime_close(host->ime_keyboard);
    free(host->ime_directory); host->ime_directory=copy;
    host->ime_failed=0; host->ime_dirty=1;
    return true;
}

bool pxsys_product_simulator_update_locale(void *runner,
    const pxsys_locale_snapshot_t *locale) {
    product_host_t *host = runner;
    uint8_t payload[9u + PRODUCT_LOCALE_MAX_BYTES];
    pxa_writer_t writer;
    if (host == NULL || host->runtime == NULL ||
        host->active_component == PXA_COMPONENT_INVALID ||
        pxsys_locale_snapshot_validate(locale) != PXSYS_STATUS_OK) return false;
    pxa_writer_init(&writer, payload, sizeof(payload));
    const uint8_t direction = (uint8_t)locale->direction;
    if (pxa_writer_record(&writer, PRODUCT_SYSTEM_CONFIGURATION_LOCALE,
            locale->tag, locale->tag_size) != PXA_STATUS_OK ||
        pxa_writer_record(&writer, UINT16_C(0x8002), &direction, 1) != PXA_STATUS_OK)
        return false;
    if (pxa_event_post_message(host->runtime, host->active_component, 17, 0x8004,
            0, (pxa_bytes_t){writer.data, writer.size}, 0,
            UINT64_C(0x001100008004)) != PXA_STATUS_OK) return false;
    memcpy(host->locale, locale->tag, locale->tag_size);
    host->locale[locale->tag_size] = '\0';
    return true;
}

int pxsys_product_simulator_run_embedded(const char *package_path,
                                         const char *publisher_key,
                                         const char *state_root,
                                         const char *locale,
                                         uint32_t width, uint32_t height,
                                         lv_display_t *display, lv_obj_t *parent,
                                         pxsys_product_simulator_pump_fn pump,
                                         void *pump_context,
                                         pxsys_product_simulator_window_fn window_changed,
                                         void *window_context,
                                         pxsys_product_simulator_control_bind_fn control_bind,
                                         const pxsys_display_profile_t *host_display,
                                         const pxsys_insets_t *host_bar_insets,
                                         const pxsys_theme_snapshot_t *host_theme,
                                         const pxa_lvgl_dialog_fonts_t *dialog_fonts,
                                         const char *ime_package,
                                         const pxa_bluetooth_backend_t *bluetooth) {
    const options_t options = {
        .package_path = package_path,
        .ime_package = ime_package,
        .dialog_fonts = dialog_fonts,
        .bluetooth = bluetooth,
        .publisher_key = publisher_key,
        .state_root = state_root,
        .locale = locale,
        .width = width,
        .height = height,
        .density_dpi = host_display != NULL ? host_display->density_dpi : 160u,
    };
    return run_product_simulator(&options, display, parent, pump, pump_context,
                                 window_changed, window_context, control_bind,
                                 host_display, host_bar_insets, host_theme);
}

#ifndef PXSYS_PRODUCT_RUNNER_LIBRARY
int main(int argc, char **argv) {
    SDL_SetMainReady();
    options_t options;
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("PXA product simulator %s\n", PXA_VERSION_STRING);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        print_usage(argv[0]);
        return 0;
    }
    if (!parse_options(argc, argv, &options)) {
        print_usage(argv[0]);
        return 2;
    }
    return run_product_simulator(&options, NULL, NULL, NULL, NULL, NULL, NULL,
                                 NULL, NULL, NULL, NULL);
}
#endif

#define _POSIX_C_SOURCE 200809L
#include "simulator_defaults.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include "png_writer.h"
#include "desktop_resources.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(_WIN32)
#include <direct.h>
#endif

#include <SDL2/SDL.h>

#include "lvgl.h"
#include "pxa/package.h"
#include "pxa/permission.h"
#include "pxa/version.h"
#include "pxa/posix/pxa_posix_ime.h"
#include "pxa/lvgl/pxa_lvgl_ime.h"
#include "pxsys/lvgl_renderer.h"
#include "pxsys/pxa_catalog.h"
#include "pxsys/reference_lvgl.h"
#include "pxsys/reference_layout.h"
#include "pxsys/lvgl_flags.h"
#include "pxsys/standard_system.h"
#include "pxadb_control.h"
#include "package_store.h"
#include "simulator_runtime.h"
#include "pxsys/bluetooth_guest.h"
#include "volume_key_input.h"
#include "src/core/lv_obj_event_private.h"
#include "src/drivers/sdl/lv_sdl_private.h"
#include "include/lvgl/drivers/sdl/lv_sdl_keyboard.h"
#include "include/lvgl/drivers/sdl/lv_sdl_mouse.h"
#include "include/lvgl/drivers/sdl/lv_sdl_window.h"
#include "src/misc/cache/instance/lv_image_cache.h"

typedef struct {
    size_t allocations;
} simulator_memory_t;

#define PXSYS_DESKTOP_ICON_MAX_BYTES (256u * 1024u)
#define PXSYS_DESKTOP_ICON_MAX_DIMENSION 512u
#define PXSYS_DESKTOP_MANIFEST_MAX_BYTES (128u * 1024u)
#define PXSYS_DESKTOP_RUNTIME_ID "pxa-sim"

typedef struct {
    const char* installed_packages_root;
} simulator_icon_resolver_t;

typedef struct {
    lv_image_dsc_t descriptor;
    uint8_t* bytes;
} simulator_icon_t;

typedef struct {
    lv_font_t* display;
    lv_font_t* headline;
    lv_font_t* title;
    lv_font_t* body;
    lv_font_t* label;
    lv_font_t* caption;
} simulator_ui_fonts_t;

typedef struct {
    pxsys_standard_system_t* system;
    pxsys_reference_lvgl_t* ui;
    pxsys_desktop_runtime_t *runtime;
    const char* installed_packages_root;
    const char* state_root;
    pxsys_desktop_data_scan_t *data_scan;
    char pending_id[PXSYS_REFERENCE_MANAGED_APP_IDENTITY_MAX];
    pxsys_reference_app_action_t pending_action;
} simulator_catalog_t;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t storage_bytes;
    uint16_t density_dpi;
} simulator_device_info_t;

typedef struct {
    char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
    pxsys_reference_wifi_saved_t saved[PXSYS_REFERENCE_WIFI_NETWORK_MAX];
    size_t saved_count;
    bool connected;
} simulator_wifi_t;

typedef struct {
    pxsys_standard_system_t* system;
    char path[512];
    uint8_t loaded;
    uint8_t theme_seen;
    uint8_t status_seen;
    pxsys_bt_snapshot_t bluetooth;
    pxsys_bt_identity_t bt_identity;
    uint32_t bt_visibility_started, bt_link_started;
    uint16_t bt_visibility_seconds;
    bool bt_name_loaded;
    uint8_t bt_scan_transport;
    uint32_t bt_scan_started, bt_cache_session;
    uint8_t scheme;
    uint8_t palette;
    uint8_t contrast;
    uint8_t volume;
    uint8_t brightness;
} simulator_preferences_t;

static void simulator_preferences_init(simulator_preferences_t* prefs,
                                       const char* state_root) {
    const char* root = state_root != NULL ? state_root : getenv("HOME");
    unsigned version, scheme, palette, volume, brightness, contrast;
    FILE* file;
    if (root == NULL || snprintf(prefs->path, sizeof(prefs->path), "%s/%s",
                                 root, state_root != NULL ? "user-preferences" :
                                 ".pxa-simulator-user-preferences") >=
                            (int)sizeof(prefs->path))
        return;
    file = fopen(prefs->path, "rb");
    if (file == NULL) return;
    const int fields = fscanf(file, "%u %u %u %u %u %u", &version, &scheme, &palette,
                              &volume, &brightness, &contrast);
    if (fields >= 5 && version == 1 &&
        scheme <= PXSYS_COLOR_SCHEME_DARK &&
        palette < PXSYS_THEME_PALETTE_COUNT &&
        volume <= 100 && brightness >= 2 && brightness <= 100) {
        prefs->loaded = 1;
        prefs->scheme = (uint8_t)scheme;
        prefs->palette = (uint8_t)palette;
        prefs->contrast = fields == 6 && contrast <= PXSYS_CONTRAST_HIGH
            ? (uint8_t)contrast : PXSYS_CONTRAST_NORMAL;
        prefs->volume = (uint8_t)volume;
        prefs->brightness = (uint8_t)brightness;
    }
    fclose(file);
}

static void simulator_preferences_save(simulator_preferences_t* prefs) {
    char temp[sizeof(prefs->path) + 5];
    FILE* file;
    if (prefs->path[0] == '\0' ||
        snprintf(temp, sizeof(temp), "%s.tmp", prefs->path) >=
            (int)sizeof(temp))
        return;
    file = fopen(temp, "wb");
    if (file == NULL) return;
    int ok = fprintf(file, "1 %u %u %u %u %u\n", prefs->scheme, prefs->palette,
                     prefs->volume, prefs->brightness, prefs->contrast) > 0;
    if (fclose(file) != 0) ok = 0;
    if (!ok || rename(temp, prefs->path) != 0) (void)unlink(temp);
}

static void simulator_preferences_theme_changed(
    void* context, const pxsys_theme_snapshot_t* theme) {
    simulator_preferences_t* prefs = context;
    if (!prefs->theme_seen) {
        prefs->theme_seen = 1;
        return;
    }
    uint8_t palette = PXSYS_THEME_PALETTE_BLUE;
    if (theme->theme_id_size != 0) {
        int found = 0;
        for (uint8_t index = PXSYS_THEME_PALETTE_TEAL;
             index < PXSYS_THEME_PALETTE_COUNT; ++index) {
            const char* name = pxsys_theme_palette_name(
                (pxsys_theme_palette_t)index);
            if (theme->theme_id_size == strlen(name) &&
                memcmp(theme->theme_id, name, theme->theme_id_size) == 0) {
                palette = index;
                found = 1;
                break;
            }
        }
        if (!found) return;
    }
    if (prefs->scheme == (uint8_t)theme->effective_scheme &&
        prefs->palette == palette && prefs->contrast == (uint8_t)theme->contrast) return;
    prefs->scheme = (uint8_t)theme->effective_scheme;
    prefs->palette = palette;
    prefs->contrast = (uint8_t)theme->contrast;
    simulator_preferences_save(prefs);
}

static void simulator_preferences_status_changed(
    void* context, const pxsys_system_status_snapshot_t* status) {
    simulator_preferences_t* prefs = context;
    if (!prefs->status_seen) {
        prefs->status_seen = 1;
        return;
    }
    const uint8_t volume = status->volume_supported
                               ? status->volume_percent : prefs->volume;
    const uint8_t brightness =
        status->brightness_supported && status->brightness_percent >= 2
            ? status->brightness_percent : prefs->brightness;
    if (volume == prefs->volume && brightness == prefs->brightness) return;
    prefs->volume = volume;
    prefs->brightness = brightness;
    simulator_preferences_save(prefs);
}

static pxsys_status_t simulator_set_level(void* context,
                                           pxsys_level_control_t control,
                                           uint8_t percent) {
    simulator_preferences_t* prefs = context;
    pxsys_system_status_snapshot_t status = {.struct_size = sizeof(status)};
    if (prefs->system == NULL ||
        pxsys_system_status_service_get(
            pxsys_standard_system_status(prefs->system), &status) != PXSYS_STATUS_OK)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (control == PXSYS_LEVEL_CONTROL_VOLUME)
        status.volume_percent = percent;
    else if (control == PXSYS_LEVEL_CONTROL_BRIGHTNESS)
        status.brightness_percent = percent;
    else
        return PXSYS_STATUS_UNSUPPORTED;
    return pxsys_system_status_service_update(
        pxsys_standard_system_status(prefs->system), &status);
}

static simulator_ui_fonts_t simulator_ui_fonts;

typedef struct {
    pxsys_reference_lvgl_t* ui;
    simulator_preferences_t* prefs;
    pxsys_volume_key_input_t volume_events;
    lv_obj_t* screen_off_overlay;
    uint32_t window_id;
    uint32_t pressed_at_ms;
    uint8_t screen_off;
    uint8_t key_down;
    uint8_t press_woke_screen;
    uint8_t long_press_handled;
    uint8_t short_press_pending;
    uint8_t restart_pending;
    uint8_t quit_requested;
} simulator_power_state_t;

static void simulator_screen_off(simulator_power_state_t* state) {
    if (state == NULL || state->ui == NULL || state->screen_off) return;
    if (pxsys_reference_lvgl_set_locked(state->ui, true) != PXSYS_STATUS_OK)
        return;
    state->screen_off_overlay = lv_obj_create(lv_layer_top());
    if (state->screen_off_overlay == NULL) return;
    lv_obj_set_size(state->screen_off_overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(state->screen_off_overlay, 0, 0);
    lv_obj_set_style_bg_color(state->screen_off_overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(state->screen_off_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(state->screen_off_overlay, 0, 0);
    lv_obj_set_style_radius(state->screen_off_overlay, 0, 0);
    lv_obj_set_style_pad_all(state->screen_off_overlay, 0, 0);
    pxsys_lvgl_add_flags(state->screen_off_overlay, LV_OBJ_FLAG_CLICKABLE);
    pxsys_lvgl_remove_flags(state->screen_off_overlay, LV_OBJ_FLAG_SCROLLABLE);
    state->screen_off = 1;
}

static void simulator_screen_wake(simulator_power_state_t* state) {
    if (state == NULL || !state->screen_off) return;
    if (state->screen_off) {
        if (state->screen_off_overlay != NULL)
            lv_obj_delete(state->screen_off_overlay);
        state->screen_off_overlay = NULL;
        state->screen_off = 0;
    }
}

static int simulator_power_event_watch(void* context, SDL_Event* event) {
    simulator_power_state_t* state = (simulator_power_state_t*)context;
    if (state != NULL && event != NULL && state->prefs != NULL &&
        (event->type == SDL_KEYDOWN || event->type == SDL_KEYUP) &&
        (state->window_id == 0 || event->key.windowID == state->window_id)) {
        const uint32_t key = pxsys_volume_key_from_sdl(event);
        if (key) (void)pxsys_volume_key_push(&state->volume_events, key);
    }
    if (state == NULL || event == NULL ||
        (event->type != SDL_KEYDOWN && event->type != SDL_KEYUP) ||
        (event->key.keysym.sym != SDLK_p &&
         event->key.keysym.sym != SDLK_POWER) ||
        (state->window_id != 0 && event->key.windowID != state->window_id))
        return 1;
    if (event->type == SDL_KEYDOWN) {
        if (event->key.repeat || state->key_down) return 1;
        state->key_down = 1;
        state->long_press_handled = 0;
        state->press_woke_screen = state->screen_off;
        state->pressed_at_ms = SDL_GetTicks();
    } else if (state->key_down) {
        if (!state->long_press_handled && !state->press_woke_screen)
            state->short_press_pending = 1;
        state->key_down = 0;
    }
    return 1;
}

static void simulator_power_action(
    void* context, pxsys_reference_power_action_t action) {
    simulator_power_state_t* state = (simulator_power_state_t*)context;
    if (state == NULL) return;
    if (action == PXSYS_REFERENCE_POWER_ACTION_SHUTDOWN)
        state->quit_requested = 1;
    else
        state->restart_pending = 1;
}

static void simulator_power_poll(simulator_power_state_t* state) {
    if (state == NULL || state->ui == NULL) return;
    if (state->press_woke_screen && state->screen_off)
        simulator_screen_wake(state);
    if (state->key_down && !state->press_woke_screen &&
        !state->long_press_handled &&
        SDL_GetTicks() - state->pressed_at_ms >= 1500u) {
        state->long_press_handled = 1;
        (void)pxsys_reference_lvgl_show_power_menu(state->ui);
    }
    if (state->short_press_pending) {
        state->short_press_pending = 0;
        simulator_screen_off(state);
    }
    if (state->restart_pending) {
        state->restart_pending = 0;
        simulator_screen_wake(state);
        (void)pxsys_reference_lvgl_set_locked(state->ui, false);
        (void)pxsys_reference_lvgl_home(state->ui);
    }
}

static void simulator_volume_poll(simulator_power_state_t* state,
                                  pxsys_desktop_runtime_t* runtime) {
    int steps = 0;
    uint32_t key;
    while ((key = pxsys_volume_key_front(&state->volume_events)) != 0) {
        if (!pxsys_desktop_runtime_volume_key(runtime, key)) {
            if (key == 1) ++steps;
            else if (key == 2) --steps;
        }
        pxsys_volume_key_pop(&state->volume_events);
    }
    if (steps && state->prefs && state->prefs->system) {
        pxsys_system_status_snapshot_t status = {.struct_size = sizeof(status)};
        if (pxsys_system_status_service_get(
                pxsys_standard_system_status(state->prefs->system), &status) == PXSYS_STATUS_OK) {
            int next = (int)status.volume_percent + steps * 10;
            if (next < 0) next = 0;
            if (next > 100) next = 100;
            (void)simulator_set_level(state->prefs, PXSYS_LEVEL_CONTROL_VOLUME, (uint8_t)next);
        }
    }
}

static int create_ui_font(lv_font_t** destination, uint32_t size,
                          const lv_font_t* symbol_fallback) {
    *destination = lv_freetype_font_create(
        pxsys_desktop_font_path(), LV_FREETYPE_FONT_RENDER_MODE_BITMAP, size,
        LV_FREETYPE_FONT_STYLE_NORMAL);
    if (*destination == NULL) return 0;
    if (size >= 24) symbol_fallback = &lv_font_montserrat_24;
    (*destination)->fallback = symbol_fallback;
    return 1;
}

static int create_ui_fonts(uint16_t density_dpi) {
    pxsys_display_profile_t profile;
    pxsys_display_profile_init(&profile, 480, 480);
    profile.density_dpi = density_dpi;
    if (!create_ui_font(&simulator_ui_fonts.display,
                        pxsys_reference_display_scale_px(&profile, 28),
                        &lv_font_montserrat_28) ||
        !create_ui_font(&simulator_ui_fonts.headline,
                        pxsys_reference_display_scale_px(&profile, 24),
                        &lv_font_montserrat_24) ||
        !create_ui_font(&simulator_ui_fonts.title,
                        pxsys_reference_display_scale_px(&profile, 20),
                        &lv_font_montserrat_20) ||
        !create_ui_font(&simulator_ui_fonts.body,
                        pxsys_reference_display_scale_px(&profile, 16),
                        &lv_font_montserrat_16) ||
        !create_ui_font(&simulator_ui_fonts.label,
                        pxsys_reference_display_scale_px(&profile, 14),
                        &lv_font_montserrat_14) ||
        !create_ui_font(&simulator_ui_fonts.caption,
                        pxsys_reference_display_scale_px(&profile, 12),
                        &lv_font_montserrat_12))
        return 0;
    return 1;
}

static void destroy_ui_fonts(void) {
    lv_font_t** fonts[] = {
        &simulator_ui_fonts.display,
        &simulator_ui_fonts.headline,
        &simulator_ui_fonts.title,
        &simulator_ui_fonts.body,
        &simulator_ui_fonts.label,
        &simulator_ui_fonts.caption,
    };
    size_t index;
    for (index = 0; index < sizeof(fonts) / sizeof(fonts[0]); ++index) {
        if (*fonts[index] != NULL) {
            lv_freetype_font_delete(*fonts[index]);
            *fonts[index] = NULL;
        }
    }
}

typedef enum {
    SIMULATOR_SHAPE_BACKGROUND_BLACK = 0,
    SIMULATOR_SHAPE_BACKGROUND_MATTE,
} simulator_shape_background_t;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t duration_ms;
    pxsys_color_scheme_t scheme;
    pxsys_navigation_mode_t navigation;
    const char* locale;
    const char* launch_app;
    const char* screenshot;
    pxsys_display_shape_t shape;
    uint16_t corner_radius;
    uint16_t density_dpi;
    simulator_shape_background_t shape_background;
    pxsys_insets_t safe_insets;
    uint8_t custom_theme;
    uint8_t self_test;
    uint8_t hour;
    uint8_t minute;
    uint8_t battery;
    uint8_t network_signal;
    pxsys_network_type_t network;
    uint8_t permission_allowed;
    uint8_t locked;
    uint32_t storage_bytes;
    const char* installed_packages_root;
    const char* product_runner;
    const char* publisher_key;
    const char* state_root;
    const char* pxadb_control_socket;
    uint8_t no_navigation_bar;
} simulator_options_t;

static pxsys_display_profile_t s_display_profile;
static simulator_shape_background_t s_shape_background =
    SIMULATOR_SHAPE_BACKGROUND_MATTE;

typedef struct {
    pxsys_reference_input_method_emit_fn emit; void *context; const char *selected;
} simulator_ime_list_t;
static void simulator_ime_emit(void *context,const char *identity,pxa_bytes_t name) {
    simulator_ime_list_t *list=context;
    list->emit(list->context,identity,(pxsys_string_t){(const char *)name.data,name.size},!strcmp(identity,list->selected));
}
static void simulator_ime_list(void *context,pxsys_reference_input_method_emit_fn emit,void *emit_context) {
    simulator_catalog_t *catalog=context; char selected[131]="",path[1536];
    if (catalog->state_root && snprintf(path,sizeof(path),"%s/input-method",catalog->state_root)>0)
        (void)pxa_posix_ime_selection_read(path,selected,sizeof(selected));
    emit(emit_context,"",pxsys_string_from_cstr("系统键盘 / System keyboard"),!*selected);
    if (catalog->installed_packages_root) {
        simulator_ime_list_t list={emit,emit_context,selected};
        (void)pxa_posix_ime_registry_visit(catalog->installed_packages_root,simulator_ime_emit,&list);
    }
}
static bool simulator_ime_select(void *context,const char *identity) {
    simulator_catalog_t *catalog=context; char directory[1024]="",path[1536];
    if (!catalog->state_root || !catalog->installed_packages_root) return false;
    if (*identity && pxa_posix_ime_registry_resolve(catalog->installed_packages_root,identity,directory,sizeof(directory)) != PXA_STATUS_OK) return false;
    int n=snprintf(path,sizeof(path),"%s/input-method",catalog->state_root);
    if (n<0 || (size_t)n>=sizeof(path) || pxa_posix_ime_selection_write(path,identity)!=PXA_STATUS_OK) return false;
    pxsys_desktop_runtime_update_input_method(catalog->runtime,directory); return true;
}
static bool simulator_ime_preferences(void *context,pxsys_reference_input_method_preferences_t *value,bool save) {
    simulator_catalog_t *catalog=context; char path[1536];
    if (!catalog->state_root) { if (!save) *value=(pxsys_reference_input_method_preferences_t){0}; return !save; }
    int n=snprintf(path,sizeof(path),"%s/input-method-preferences",catalog->state_root);
    if (n<0 || (size_t)n>=sizeof(path)) return false;
    pxa_ime_preferences_t preferences={value->layout,value->language};
    bool success=(save?pxa_posix_ime_preferences_write(path,preferences):pxa_posix_ime_preferences_read(path,&preferences))==PXA_STATUS_OK;
    if (success) *value=(pxsys_reference_input_method_preferences_t){preferences.layout,preferences.language};
    return success;
}
static bool simulator_ime_managed(void *context,void *textarea) {
    (void)context; return pxa_lvgl_ime_owns_textarea(textarea);
}

static uint32_t read_be_u32(const uint8_t* value) {
    return ((uint32_t)value[0] << 24) | ((uint32_t)value[1] << 16) |
           ((uint32_t)value[2] << 8) | (uint32_t)value[3];
}

static int path_part_is_safe(const char* data, size_t size) {
    size_t index;
    if (data == NULL || size == 0 || (size == 1 && data[0] == '.') ||
        (size == 2 && data[0] == '.' && data[1] == '.'))
        return 0;
    for (index = 0; index < size; ++index) {
        if (data[index] == '\\' || (unsigned char)data[index] < 0x20u)
            return 0;
    }
    return 1;
}

static int icon_path_is_safe(pxsys_string_t path) {
    size_t part_start = 0;
    size_t index;
    if (path.data == NULL || path.size == 0 ||
        path.size > PXSYS_APP_ICON_REFERENCE_MAX_BYTES || path.data[0] == '/')
        return 0;
    for (index = 0; index <= path.size; ++index) {
        if (index != path.size && path.data[index] != '/') continue;
        if (!path_part_is_safe(path.data + part_start, index - part_start))
            return 0;
        part_start = index + 1;
    }
    return 1;
}

static int app_id_is_safe(pxsys_string_t app_id) {
    size_t index;
    if (app_id.data == NULL || app_id.size == 0 || app_id.size > 120) return 0;
    for (index = 0; index < app_id.size; ++index) {
        unsigned char character = (unsigned char)app_id.data[index];
        if (!(character == '-' || character == '_' || character == '.' ||
              (character >= '0' && character <= '9') ||
              (character >= 'a' && character <= 'z')))
            return 0;
    }
    return 1;
}

static void release_launcher_icon(void* context) {
    simulator_icon_t* icon = (simulator_icon_t*)context;
    if (icon == NULL) return;
    if (icon->descriptor.header.magic == LV_IMAGE_HEADER_MAGIC)
        lv_image_cache_drop(&icon->descriptor);
    free(icon->bytes);
    free(icon);
}

static int read_icon_file(const char* path,
                          pxsys_reference_lvgl_app_icon_t* output) {
    static const uint8_t png_signature[] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
    };
    struct stat metadata;
    simulator_icon_t* icon;
    int descriptor;
    size_t offset = 0;
    if (path == NULL || output == NULL) return 0;
    descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor < 0 || fstat(descriptor, &metadata) != 0 ||
        !S_ISREG(metadata.st_mode) || metadata.st_size < 24 ||
        (uintmax_t)metadata.st_size > PXSYS_DESKTOP_ICON_MAX_BYTES) {
        if (descriptor >= 0) close(descriptor);
        return 0;
    }
    icon = calloc(1, sizeof(*icon));
    if (icon == NULL) {
        close(descriptor);
        return 0;
    }
    icon->bytes = malloc((size_t)metadata.st_size);
    if (icon->bytes == NULL) {
        close(descriptor);
        free(icon);
        return 0;
    }
    while (offset < (size_t)metadata.st_size) {
        ssize_t count = read(descriptor, icon->bytes + offset,
                             (size_t)metadata.st_size - offset);
        if (count <= 0) {
            close(descriptor);
            release_launcher_icon(icon);
            return 0;
        }
        offset += (size_t)count;
    }
    close(descriptor);
    if (memcmp(icon->bytes, png_signature, sizeof(png_signature)) != 0 ||
        memcmp(icon->bytes + 12, "IHDR", 4) != 0 ||
        read_be_u32(icon->bytes + 16) == 0 ||
        read_be_u32(icon->bytes + 20) == 0 ||
        read_be_u32(icon->bytes + 16) > PXSYS_DESKTOP_ICON_MAX_DIMENSION ||
        read_be_u32(icon->bytes + 20) > PXSYS_DESKTOP_ICON_MAX_DIMENSION) {
        release_launcher_icon(icon);
        return 0;
    }
    icon->descriptor.header.magic = LV_IMAGE_HEADER_MAGIC;
    icon->descriptor.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
    icon->descriptor.header.w = read_be_u32(icon->bytes + 16);
    icon->descriptor.header.h = read_be_u32(icon->bytes + 20);
    icon->descriptor.data_size = (size_t)metadata.st_size;
    icon->descriptor.data = icon->bytes;
    output->source = &icon->descriptor;
    output->release = release_launcher_icon;
    output->release_context = icon;
    return 1;
}

static bool resolve_launcher_icon(
    void* context, const pxsys_app_descriptor_t* app,
    pxsys_reference_lvgl_app_icon_t* output) {
    const simulator_icon_resolver_t* resolver =
        (const simulator_icon_resolver_t*)context;
    char path[1400];
    if (app == NULL || output == NULL || !app_id_is_safe(app->identity.app_id) ||
        !icon_path_is_safe(app->icon_reference))
        return false;
    memset(output, 0, sizeof(*output));
    if (resolver != NULL && resolver->installed_packages_root != NULL &&
        snprintf(path, sizeof(path), "%s/%.*s/current/%.*s",
                 resolver->installed_packages_root,
                 (int)app->identity.app_id.size, app->identity.app_id.data,
                 (int)app->icon_reference.size, app->icon_reference.data) <
            (int)sizeof(path) &&
        read_icon_file(path, output))
        return true;
    if (resolver != NULL && resolver->installed_packages_root != NULL &&
        snprintf(path, sizeof(path), "%s/%.*s/%.*s",
                 resolver->installed_packages_root,
                 (int)app->identity.app_id.size, app->identity.app_id.data,
                 (int)app->icon_reference.size, app->icon_reference.data) <
            (int)sizeof(path) &&
        read_icon_file(path, output))
        return true;
    if (snprintf(path, sizeof(path), "%s/%.*s/%.*s",
                 PXSYS_DESKTOP_APP_SOURCE_ROOT,
                 (int)app->identity.app_id.size, app->identity.app_id.data,
                 (int)app->icon_reference.size, app->icon_reference.data) >=
        (int)sizeof(path))
        return false;
    return read_icon_file(path, output) != 0;
}

static int read_regular_file(const char* path, size_t maximum_size,
                             uint8_t** output, size_t* output_size) {
    struct stat metadata;
    uint8_t* bytes;
    int descriptor;
    size_t offset = 0;
    if (path == NULL || output == NULL || output_size == NULL) return 0;
    *output = NULL;
    *output_size = 0;
    descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor < 0 || fstat(descriptor, &metadata) != 0 ||
        !S_ISREG(metadata.st_mode) || metadata.st_size <= 0 ||
        (uintmax_t)metadata.st_size > maximum_size) {
        if (descriptor >= 0) close(descriptor);
        return 0;
    }
    bytes = malloc((size_t)metadata.st_size);
    if (bytes == NULL) {
        close(descriptor);
        return 0;
    }
    while (offset < (size_t)metadata.st_size) {
        ssize_t count = read(descriptor, bytes + offset,
                             (size_t)metadata.st_size - offset);
        if (count <= 0) {
            close(descriptor);
            free(bytes);
            return 0;
        }
        offset += (size_t)count;
    }
    close(descriptor);
    *output = bytes;
    *output_size = (size_t)metadata.st_size;
    return 1;
}

static int manifest_app_id_matches(const pxa_package_manifest_t* manifest,
                                   const char* app_id) {
    const size_t app_id_size = app_id == NULL ? 0 : strlen(app_id);
    return manifest != NULL && manifest->app_id.size == app_id_size &&
           memcmp(manifest->app_id.data, app_id, app_id_size) == 0;
}

static pxsys_status_t publish_installed_package(
    pxsys_app_registry_t* apps, const char* root, const char* app_id,
    const pxsys_locale_snapshot_t* locale) {
    char manifest_path[1400];
    uint8_t* encoded = NULL;
    size_t encoded_size = 0;
    pxa_package_limits_t limits;
    pxa_package_manifest_t* manifest = NULL;
    pxa_package_manifest_t localized_manifest;
    pxa_package_metadata_t localized_metadata;
    void* workspace = NULL;
    size_t workspace_size;
    pxsys_pxa_catalog_change_t change;
    pxsys_status_t result = PXSYS_STATUS_INVALID_ARGUMENT;
    if (apps == NULL || root == NULL || app_id == NULL ||
        snprintf(manifest_path, sizeof(manifest_path), "%s/manifest.pxm", root) >=
            (int)sizeof(manifest_path) ||
        !read_regular_file(manifest_path, PXSYS_DESKTOP_MANIFEST_MAX_BYTES,
                           &encoded, &encoded_size))
        return PXSYS_STATUS_NOT_FOUND;
    pxa_package_limits_init(&limits);
    workspace_size = pxa_package_manifest_workspace_size(&limits);
    workspace = malloc(workspace_size);
    if (workspace == NULL) {
        result = PXSYS_STATUS_NO_MEMORY;
        goto done;
    }
    if (pxa_package_manifest_parse(
            workspace, workspace_size, (pxa_bytes_t){encoded, encoded_size},
            &limits, &manifest) != PXA_STATUS_OK ||
        !manifest_app_id_matches(manifest, app_id)) {
        result = PXSYS_STATUS_INVALID_ARGUMENT;
        goto done;
    }
    if (locale != NULL &&
        pxa_package_metadata_resolve(
            manifest, (pxa_bytes_t){(const uint8_t*)locale->tag,
                                     locale->tag_size},
            &localized_metadata) == PXA_STATUS_OK) {
        localized_manifest = *manifest;
        localized_manifest.name = localized_metadata.name;
        localized_manifest.description = localized_metadata.description;
        localized_manifest.icon_path = localized_metadata.icon_path;
        manifest = &localized_manifest;
    }
    uint32_t flags = PXSYS_APP_FLAG_REMOVABLE | PXSYS_APP_FLAG_LAUNCHER;
    char disabled[1450];
    struct stat metadata;
    // The package root's marker survives replacement installs and restarts.
    const char* suffix = strlen(root) >= 8 && !strcmp(root + strlen(root) - 8, "/current") ? "/../.disabled" : "/.disabled";
    if (snprintf(disabled, sizeof(disabled), "%s%s", root, suffix) >= (int)sizeof(disabled)) goto done;
    if (lstat(disabled, &metadata) != 0 && errno == ENOENT) flags |= PXSYS_APP_FLAG_ENABLED;
    result = pxsys_pxa_catalog_publish(
        apps, manifest, pxsys_string_from_cstr(PXSYS_DESKTOP_RUNTIME_ID),
        flags, &change);
done:
    free(workspace);
    free(encoded);
    return result;
}

static pxsys_status_t stop_managed_app(simulator_catalog_t* catalog,
                                       const pxsys_app_identity_t* identity);
static pxsys_status_t sync_installed_catalog(simulator_catalog_t* catalog) {
    DIR* directory;
    struct dirent* entry;
    pxsys_app_registry_t* apps;
    pxsys_locale_snapshot_t locale = {.struct_size = sizeof(locale)};
    if (catalog == NULL || catalog->system == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (catalog->installed_packages_root == NULL) return PXSYS_STATUS_OK;
    if (pxsys_locale_service_get(pxsys_standard_system_locale(catalog->system),
                                 &locale) != PXSYS_STATUS_OK)
        return PXSYS_STATUS_INTERNAL;
    directory = opendir(catalog->installed_packages_root);
    if (directory == NULL)
        return errno == ENOENT ? PXSYS_STATUS_OK : PXSYS_STATUS_UNAVAILABLE;
    apps = pxsys_standard_system_apps(catalog->system);
    // Installation scans add/update packages; they must also remove stale
    // registry entries so an uninstalled icon cannot survive until restart.
    size_t cursor = 0;
    const pxsys_app_descriptor_t* app;
    while ((app = pxsys_app_registry_next(apps, &cursor)) != NULL) {
        char id[131];
        if (!(app->flags & PXSYS_APP_FLAG_SYSTEM) &&
            app->identity.app_id.size < sizeof(id)) {
            memcpy(id, app->identity.app_id.data, app->identity.app_id.size);
            id[app->identity.app_id.size] = 0;
            if (!pxsys_desktop_package_installed(catalog->installed_packages_root, id) &&
                stop_managed_app(catalog, &app->identity) == PXSYS_STATUS_OK) {
                (void)pxsys_app_registry_unregister(apps, &app->identity);
            }
        }
    }
    while ((entry = readdir(directory)) != NULL) {
        char package_root[1400];
        char current_root[1400];
        struct stat metadata;
        pxsys_status_t status;
        pxsys_string_t app_id = pxsys_string_from_cstr(entry->d_name);
        const char* selected_root = package_root;
        if (!app_id_is_safe(app_id) ||
            snprintf(package_root, sizeof(package_root), "%s/%s",
                     catalog->installed_packages_root, entry->d_name) >=
                (int)sizeof(package_root) ||
            stat(package_root, &metadata) != 0 || !S_ISDIR(metadata.st_mode))
            continue;
        if (snprintf(current_root, sizeof(current_root), "%s/current",
                     package_root) < (int)sizeof(current_root) &&
            stat(current_root, &metadata) == 0 && S_ISDIR(metadata.st_mode))
            selected_root = current_root;
        status = publish_installed_package(apps, selected_root, entry->d_name,
                                           &locale);
        if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_ALREADY_EXISTS &&
            status != PXSYS_STATUS_INVALID_ARGUMENT &&
            status != PXSYS_STATUS_NOT_FOUND) {
            closedir(directory);
            return status;
        }
    }
    closedir(directory);
    return PXSYS_STATUS_OK;
}

static void catalog_locale_changed(
    void* context, const pxsys_locale_snapshot_t* locale) {
    simulator_catalog_t* catalog = (simulator_catalog_t*)context;
    (void)locale;
    if (catalog != NULL) (void)sync_installed_catalog(catalog);
}

static int refresh_installed_catalog(void* context) {
    simulator_catalog_t* catalog = (simulator_catalog_t*)context;
    if (sync_installed_catalog(catalog) != PXSYS_STATUS_OK) return 0;
    if (catalog->ui != NULL) pxsys_reference_lvgl_refresh_apps(catalog->ui);
    return 1;
}

static void copy_pxsys_string(char* destination, size_t capacity,
                              pxsys_string_t source) {
    size_t size;
    if (destination == NULL || capacity == 0) return;
    size = source.data == NULL ? 0 : source.size;
    if (size >= capacity) size = capacity - 1;
    if (size != 0) memcpy(destination, source.data, size);
    destination[size] = '\0';
}

static void simulator_device_info(
    void* context,
    char values[PXSYS_REFERENCE_DEVICE_FIELD_COUNT]
               [PXSYS_REFERENCE_DEVICE_VALUE_MAX]) {
    const simulator_device_info_t* info =
        (const simulator_device_info_t*)context;
    if (info == NULL || values == NULL) return;
    snprintf(values[PXSYS_REFERENCE_DEVICE_MODEL],
             PXSYS_REFERENCE_DEVICE_VALUE_MAX, "PXA Desktop Simulator");
    snprintf(values[PXSYS_REFERENCE_DEVICE_SYSTEM_VERSION],
             PXSYS_REFERENCE_DEVICE_VALUE_MAX, "%s", PXA_VERSION_STRING);
    snprintf(values[PXSYS_REFERENCE_DEVICE_DISPLAY],
             PXSYS_REFERENCE_DEVICE_VALUE_MAX, "%u × %u · %u dpi", info->width,
             info->height, (unsigned)info->density_dpi);
    if (info->storage_bytes >= 1024u * 1024u) {
        snprintf(values[PXSYS_REFERENCE_DEVICE_STORAGE], PXSYS_REFERENCE_DEVICE_VALUE_MAX,
                 "%.1f MiB", (double)info->storage_bytes / (1024.0 * 1024.0));
    } else {
        snprintf(values[PXSYS_REFERENCE_DEVICE_STORAGE], PXSYS_REFERENCE_DEVICE_VALUE_MAX,
                 "%lu KiB", (unsigned long)(info->storage_bytes / 1024u));
    }
}

static bool simulator_memory_info(void* context, uint64_t* available_bytes,
                                  uint64_t* total_bytes) {
#ifdef _WIN32
    (void)context;
    if(available_bytes==NULL || total_bytes==NULL)return false;
    MEMORYSTATUSEX status;memset(&status,0,sizeof(status));status.dwLength=sizeof(status);
    if(!GlobalMemoryStatusEx(&status))return false;
    *available_bytes=status.ullAvailPhys;*total_bytes=status.ullTotalPhys;
    return true;
#else
    long available_pages;
    long total_pages;
    long page_size;
    (void)context;
    if (available_bytes == NULL || total_bytes == NULL) return false;
    available_pages = sysconf(_SC_AVPHYS_PAGES);
    total_pages = sysconf(_SC_PHYS_PAGES);
    page_size = sysconf(_SC_PAGESIZE);
    if (available_pages < 0 || total_pages <= 0 || page_size <= 0) return false;
    *available_bytes = (uint64_t)available_pages * (uint64_t)page_size;
    *total_bytes = (uint64_t)total_pages * (uint64_t)page_size;
    return true;
#endif
}

/* A deterministic discovery fixture. The desktop never opens a host adapter. */
static void simulator_bluetooth_identity_changed(simulator_preferences_t* prefs) {
    if (!++prefs->bluetooth.identity_generation) ++prefs->bluetooth.identity_generation;
    prefs->bt_identity.generation = prefs->bluetooth.identity_generation;
}

static void simulator_bluetooth_advance(simulator_preferences_t* prefs) {
    pxsys_bt_snapshot_t* state = &prefs->bluetooth;
    if (state->scanning && lv_tick_elaps(prefs->bt_scan_started) >= 800) {
        state->count = 1;
        state->scanning = 0;
        state->session = 0;
        ++state->generation;
    }
    pxsys_bt_identity_t* id = &prefs->bt_identity;
    if (id->discoverable_transports && lv_tick_elaps(prefs->bt_visibility_started) >= prefs->bt_visibility_seconds * 1000u) {
        id->discoverable_transports = 0;
        simulator_bluetooth_identity_changed(prefs);
    }
    if ((id->link_state == PXSYS_BT_LINK_CONNECTING || id->link_state == PXSYS_BT_LINK_DISCONNECTING) &&
        lv_tick_elaps(prefs->bt_link_started) >= 600) {
        id->link_state = id->link_state == PXSYS_BT_LINK_CONNECTING ? PXSYS_BT_LINK_CONNECTED : PXSYS_BT_LINK_IDLE;
        simulator_bluetooth_identity_changed(prefs);
    }
}

static void simulator_bluetooth_read(void* context, uint32_t previous,
        pxsys_bt_snapshot_t* out, pxsys_bt_device_t* devices, size_t capacity) {
    simulator_preferences_t* prefs = context;
    pxsys_bt_snapshot_t* state = &prefs->bluetooth;
    static const pxsys_bt_device_t fixtures[] = {
        {{0x02,0,0,0,0,1}, 0, PXSYS_BT_LE, -48, "PXA BLE sensor", 1},
        {{0x02,0,0,0,0,2}, 0, PXSYS_BT_CLASSIC, -62, "PXA Classic controller", 0},
    };
    simulator_bluetooth_advance(prefs);
    *out = *state;
    if (devices && capacity && state->count && previous != state->generation)
        devices[0] = fixtures[prefs->bt_scan_transport == PXSYS_BT_CLASSIC];
}

static pxsys_status_t simulator_bluetooth_read_session(void* context, uint32_t token,
        uint32_t previous, pxsys_bt_snapshot_t* state, size_t first,
        pxsys_bt_device_t* devices, size_t capacity) {
    simulator_preferences_t* prefs = context;
    if (!token || !state) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (token != prefs->bt_cache_session) return PXSYS_STATUS_NOT_FOUND;
    simulator_bluetooth_read(context, previous, state, first ? NULL : devices, capacity);
    return PXSYS_STATUS_OK;
}
static pxsys_status_t simulator_bluetooth_start(void* context, uint8_t transport, uint32_t* token) {
    simulator_preferences_t* prefs = context;
    pxsys_bt_snapshot_t* state = &prefs->bluetooth;
    if (!token || (transport != PXSYS_BT_LE && transport != PXSYS_BT_CLASSIC))
        return PXSYS_STATUS_INVALID_ARGUMENT;
    simulator_bluetooth_advance(prefs);
    if (state->power != PXSYS_BT_ON) return PXSYS_STATUS_BAD_STATE;
    if (state->scanning || prefs->bt_identity.discoverable_transports || prefs->bt_identity.link_state != PXSYS_BT_LINK_IDLE)
        return PXSYS_STATUS_BUSY;
    prefs->bt_scan_transport = transport;
    prefs->bt_scan_started = lv_tick_get();
    state->scanning = 1;
    state->count = 0;
    if (!++state->generation) ++state->generation;
    *token = prefs->bt_cache_session = state->session = state->generation;
    return PXSYS_STATUS_OK;
}

static void simulator_bluetooth_stop(void* context, uint32_t token) {
    simulator_preferences_t* prefs = context;
    pxsys_bt_snapshot_t* state = &prefs->bluetooth;
    if (token && prefs->bt_cache_session == token) {
        prefs->bt_cache_session = 0;
        state->count = 0;
        state->scanning = 0;
        state->session = 0;
        ++state->generation;
    }
}

static pxsys_status_t simulator_bluetooth_power(void* context, pxsys_toggle_control_t control,
                                               uint8_t enabled) {
    simulator_preferences_t* prefs = context;
    if (control != PXSYS_TOGGLE_BLUETOOTH) return PXSYS_STATUS_UNSUPPORTED;
    pxsys_system_status_snapshot_t status = {.struct_size = sizeof(status)};
    pxsys_system_status_service_t* service = pxsys_standard_system_status(prefs->system);
    pxsys_status_t result = pxsys_system_status_service_get(service, &status);
    if (result != PXSYS_STATUS_OK) return result;
    status.bluetooth_enabled = enabled;
    if (prefs->bluetooth.power != (enabled ? PXSYS_BT_ON : PXSYS_BT_OFF)) {
        prefs->bluetooth.power = enabled ? PXSYS_BT_ON : PXSYS_BT_OFF;
        prefs->bluetooth.scanning = prefs->bluetooth.count = 0;
        prefs->bt_cache_session = prefs->bluetooth.session = 0;
        prefs->bt_identity.discoverable_transports = 0;
        prefs->bt_identity.link_state = PXSYS_BT_LINK_IDLE;
        simulator_bluetooth_identity_changed(prefs);
        ++prefs->bluetooth.generation;
    }
    return pxsys_system_status_service_update(service, &status);
}

static pxsys_status_t simulator_bluetooth_identity(void* ctx, pxsys_bt_identity_t* out) {
    simulator_preferences_t* prefs = ctx;
    if (!prefs->bt_name_loaded) {
        char path[sizeof(prefs->path) + sizeof(".bluetooth")];
        snprintf(path, sizeof(path), "%s.bluetooth", prefs->path);
        FILE* file = *prefs->path ? fopen(path, "rb") : NULL;
        if (file) {
            char name[PXSYS_BT_NAME_MAX];
            size_t n = fread(name, 1, sizeof(name), file);
            if (!ferror(file) && pxsys_display_text_validate(pxsys_string(name, n), sizeof(name) - 1)) {
                name[n] = 0;
                memcpy(prefs->bt_identity.name, name, n + 1);
            }
            fclose(file);
        }
        prefs->bt_name_loaded = true;
    }
    simulator_bluetooth_advance(prefs);
    *out = prefs->bt_identity;
    out->remaining_seconds = out->discoverable_transports ?
        prefs->bt_visibility_seconds - lv_tick_elaps(prefs->bt_visibility_started) / 1000u : 0;
    return PXSYS_STATUS_OK;
}

static pxsys_status_t simulator_bluetooth_name(void* ctx, const char* name) {
    simulator_preferences_t* prefs = ctx;
    pxsys_string_t text = pxsys_string_from_cstr(name);
    if (!pxsys_display_text_validate(text, PXSYS_BT_NAME_MAX - 1) || strspn(name, " ") == text.size)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (!strcmp(name, prefs->bt_identity.name)) return PXSYS_STATUS_OK;
    char path[sizeof(prefs->path) + sizeof(".bluetooth")], temp[sizeof(path) + 4];
    snprintf(path, sizeof(path), "%s.bluetooth", prefs->path);
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE* file = *prefs->path ? fopen(temp, "wb") : NULL;
    if (!file) return PXSYS_STATUS_UNAVAILABLE;
    const bool written = fwrite(name, 1, text.size, file) == text.size;
    if (fclose(file) != 0 || !written || rename(temp, path) != 0) {
        (void)unlink(temp);
        return PXSYS_STATUS_UNAVAILABLE;
    }
    prefs->bt_name_loaded = true;
    memcpy(prefs->bt_identity.name, name, text.size + 1);
    simulator_bluetooth_identity_changed(prefs);
    return PXSYS_STATUS_OK;
}

static pxsys_status_t simulator_bluetooth_visibility(void* ctx, uint8_t transports, uint16_t seconds) {
    simulator_preferences_t* prefs = ctx;
    if (prefs->bluetooth.power != PXSYS_BT_ON) return PXSYS_STATUS_BAD_STATE;
    if ((transports & ~prefs->bt_identity.discoverable_capabilities) || (!transports != !seconds) ||
        seconds > PXSYS_BT_DISCOVERABLE_SECONDS) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (transports && (prefs->bluetooth.scanning || prefs->bt_identity.link_state != PXSYS_BT_LINK_IDLE)) return PXSYS_STATUS_BUSY;
    prefs->bt_visibility_started = lv_tick_get();
    prefs->bt_visibility_seconds = seconds;
    prefs->bt_identity.discoverable_transports = transports;
    simulator_bluetooth_identity_changed(prefs);
    return PXSYS_STATUS_OK;
}

static pxsys_status_t simulator_bluetooth_connect(void* ctx, const uint8_t address[6], uint8_t type) {
    simulator_preferences_t* prefs = ctx;
    const uint8_t fixture_peer[6] = {2, 0, 0, 0, 0, 1};
    if (prefs->bluetooth.power != PXSYS_BT_ON || prefs->bt_identity.link_state != PXSYS_BT_LINK_IDLE)
        return PXSYS_STATUS_BAD_STATE;
    if (prefs->bt_identity.discoverable_transports || prefs->bluetooth.scanning) return PXSYS_STATUS_BUSY;
    if (!address || type || prefs->bt_scan_transport != PXSYS_BT_LE || !prefs->bluetooth.count ||
        memcmp(fixture_peer, address, sizeof(fixture_peer))) return PXSYS_STATUS_NOT_FOUND;
    memcpy(prefs->bt_identity.peer, address, sizeof(fixture_peer));
    prefs->bt_identity.peer_type = type;
    prefs->bt_identity.link_state = PXSYS_BT_LINK_CONNECTING;
    prefs->bt_link_started = lv_tick_get();
    simulator_bluetooth_identity_changed(prefs);
    return PXSYS_STATUS_PENDING;
}

static pxsys_status_t simulator_bluetooth_disconnect(void* ctx) {
    simulator_preferences_t* prefs = ctx;
    if (prefs->bt_identity.link_state != PXSYS_BT_LINK_CONNECTED && prefs->bt_identity.link_state != PXSYS_BT_LINK_CONNECTING)
        return PXSYS_STATUS_BAD_STATE;
    prefs->bt_identity.link_state = PXSYS_BT_LINK_DISCONNECTING;
    prefs->bt_link_started = lv_tick_get();
    simulator_bluetooth_identity_changed(prefs);
    return PXSYS_STATUS_PENDING;
}

static const pxsys_reference_wifi_details_t simulator_access_points[] = {
    {.ssid = "PXA Simulator", .bssid = {2, 0, 0, 0, 0, 1}, .channel = 36,
     .rssi = -46, .security = "WPA2-Personal"},
    {.ssid = "PXA Guest", .bssid = {2, 0, 0, 0, 0, 2}, .channel = 6,
     .rssi = -68, .security = "Open"},
};

static bool simulator_wifi_details(void* context, const char* ssid,
                                   pxsys_reference_wifi_details_t* out) {
    const simulator_wifi_t* wifi = context;
    if (!wifi || !out || (!ssid && !wifi->connected)) return false;
    const char* name = ssid ? ssid : wifi->ssid;
    *out = (pxsys_reference_wifi_details_t){0};
    for (size_t i = 0; i < sizeof(simulator_access_points) / sizeof(simulator_access_points[0]); ++i) {
        if (strcmp(name, simulator_access_points[i].ssid) == 0) {
            *out = simulator_access_points[i];
            break;
        }
    }
    if (ssid) return out->ssid[0] != 0;
    snprintf(out->ssid, sizeof(out->ssid), "%s", name);
    snprintf(out->ipv4, sizeof(out->ipv4), "192.0.2.2");
    return true;
}

static size_t simulator_wifi_scan(void* context,
                                  pxsys_reference_wifi_network_t* networks,
                                  size_t capacity) {
    size_t count = sizeof(simulator_access_points) / sizeof(simulator_access_points[0]);
    (void)context;
    if (count > capacity) count = capacity;
    for (size_t i = 0; networks && i < count; ++i) {
        const pxsys_reference_wifi_details_t* ap = &simulator_access_points[i];
        snprintf(networks[i].ssid, sizeof(networks[i].ssid), "%s", ap->ssid);
        networks[i].rssi = ap->rssi;
        networks[i].secured = strcmp(ap->security, "Open") != 0;
    }
    return count;
}

static bool simulator_wifi_connect(void* context, const char* ssid,
                                   const char* password) {
    simulator_wifi_t* wifi = (simulator_wifi_t*)context;
    size_t index;
    if (wifi == NULL || ssid == NULL || strlen(ssid) == 0 ||
        strlen(ssid) >= sizeof(wifi->ssid))
        return false;
    (void)password;
    for (index = 0; index < wifi->saved_count; ++index)
        if (strcmp(wifi->saved[index].ssid, ssid) == 0) break;
    if (index == wifi->saved_count &&
        wifi->saved_count < PXSYS_REFERENCE_WIFI_NETWORK_MAX) {
        snprintf(wifi->saved[wifi->saved_count].ssid,
                 sizeof(wifi->saved[wifi->saved_count].ssid), "%s", ssid);
        wifi->saved_count++;
    }
    snprintf(wifi->ssid, sizeof(wifi->ssid), "%s", ssid);
    wifi->connected = true;
    return true;
}

static bool simulator_wifi_current(void* context, char* ssid, size_t capacity) {
    const simulator_wifi_t* wifi = (const simulator_wifi_t*)context;
    if (wifi == NULL || ssid == NULL || capacity == 0 || !wifi->connected)
        return false;
    snprintf(ssid, capacity, "%s", wifi->ssid);
    return true;
}

static bool simulator_wifi_connect_saved(void* context, const char* ssid) {
    const simulator_wifi_t* wifi = (const simulator_wifi_t*)context;
    if (wifi == NULL || ssid == NULL) return false;
    for (size_t index = 0; index < wifi->saved_count; ++index)
        if (strcmp(wifi->saved[index].ssid, ssid) == 0)
            return simulator_wifi_connect(context, ssid, NULL);
    return false;
}

static size_t simulator_wifi_saved_list(
    void* context, pxsys_reference_wifi_saved_t* networks, size_t capacity) {
    const simulator_wifi_t* wifi = (const simulator_wifi_t*)context;
    size_t count;
    if (wifi == NULL) return 0;
    count = wifi->saved_count < capacity ? wifi->saved_count : capacity;
    if (networks != NULL && count != 0)
        memcpy(networks, wifi->saved, count * sizeof(*networks));
    return count;
}

static bool simulator_wifi_forget(void* context, const char* ssid) {
    simulator_wifi_t* wifi = (simulator_wifi_t*)context;
    size_t index;
    if (wifi == NULL || ssid == NULL) return false;
    for (index = 0; index < wifi->saved_count; ++index)
        if (strcmp(wifi->saved[index].ssid, ssid) == 0) break;
    if (index == wifi->saved_count) return false;
    if (wifi->connected && strcmp(wifi->ssid, ssid) == 0)
        wifi->connected = false;
    memmove(&wifi->saved[index], &wifi->saved[index + 1u],
            (wifi->saved_count - index - 1u) * sizeof(*wifi->saved));
    wifi->saved_count--;
    return true;
}

static int simulator_load_manifest(const simulator_catalog_t* catalog,
                                   const char* app_id, uint8_t** encoded,
                                   void** workspace, pxa_package_manifest_t** manifest);
static bool managed_data_publisher(const simulator_catalog_t* catalog,
                                    const char* id, uint8_t publisher[32]) {
    uint8_t* encoded = NULL; void* workspace = NULL;
    pxa_package_manifest_t* manifest = NULL;
    bool valid = simulator_load_manifest(catalog, id, &encoded, &workspace, &manifest) &&
                 manifest->management_key_id != NULL;
    if (valid) memcpy(publisher, manifest->management_key_id, 32);
    free(workspace); free(encoded);
    return valid;
}
static size_t simulator_list_apps(
    void* context, pxsys_reference_managed_app_t* output, size_t capacity,
    pxsys_reference_app_filter_t filter) {
    const simulator_catalog_t* catalog = (const simulator_catalog_t*)context;
    pxsys_app_registry_t* apps;
    size_t cursor = 0;
    size_t written = 0;
    if (catalog == NULL || catalog->system == NULL) return 0;
    apps = pxsys_standard_system_apps(catalog->system);
    if (output == NULL && filter == PXSYS_REFERENCE_APPS_ALL)
        return pxsys_app_registry_count(apps);
    const pxsys_app_descriptor_t* app;
    while ((app = pxsys_app_registry_next(apps, &cursor)) != NULL) {
        pxsys_reference_managed_app_t* managed;
        if (filter==PXSYS_REFERENCE_APPS_INPUT_METHODS &&
            !(app->flags&PXSYS_APP_FLAG_INPUT_METHOD)) continue;
        if (output == NULL) { ++written; continue; }
        if (written>=capacity) break;
        managed = &output[written++];
        memset(managed, 0, sizeof(*managed));
        copy_pxsys_string(managed->identity, sizeof(managed->identity),
                          app->identity.app_id);
        copy_pxsys_string(managed->name, sizeof(managed->name),
                          app->display_name);
        if (managed->name[0] == '\0')
            copy_pxsys_string(managed->name, sizeof(managed->name),
                              app->identity.app_id);
        copy_pxsys_string(managed->version, sizeof(managed->version),
                          app->version);
        managed->built_in =
            (app->flags & PXSYS_APP_FLAG_SYSTEM) != 0 ? 1 : 0;
        managed->enabled =
            (app->flags & PXSYS_APP_FLAG_ENABLED) != 0 ? 1 : 0;
        /* Installed-catalog publication already checked package presence. */
        managed->installed = (app->flags & PXSYS_APP_FLAG_REMOVABLE) != 0;
        managed->package_bytes = app->package_bytes;
    }
    return written;
}

static pxsys_status_t stop_managed_app(simulator_catalog_t* catalog,
                                       const pxsys_app_identity_t* identity) {
    pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(catalog->system);
    bool pending = false;
    for (size_t i = pxsys_task_manager_count(tasks); i > 0; --i) {
        pxsys_instance_ref_t ref;
        pxsys_instance_snapshot_t snapshot = {.struct_size = sizeof(snapshot)};
        if (pxsys_task_manager_task(tasks, i - 1, &ref, &snapshot) != PXSYS_STATUS_OK ||
            snapshot.app == NULL || !pxsys_app_identity_equal(&snapshot.app->identity, identity)) continue;
        if (snapshot.lifecycle.state == PXSYS_APP_STOPPING) { pending = true; continue; }
        pxsys_status_t status = pxsys_task_manager_finish_instance(tasks, ref, PXSYS_STOP_POLICY);
        if (status == PXSYS_STATUS_PENDING) pending = true;
        else if (status != PXSYS_STATUS_OK) return status;
    }
    return pending ? PXSYS_STATUS_PENDING : PXSYS_STATUS_OK;
}

static const pxsys_app_descriptor_t* find_managed_app(simulator_catalog_t* catalog,
                                                     const char* id) {
    pxsys_app_registry_t* apps = pxsys_standard_system_apps(catalog->system);
    if (strchr(id, ':') != NULL) {
        pxsys_app_identity_t identity;
        if (!pxsys_app_identity_parse(pxsys_string_from_cstr(id), &identity)) return NULL;
        return pxsys_app_registry_find(apps, &identity);
    }
    const size_t length = strlen(id);
    size_t cursor = 0;
    const pxsys_app_descriptor_t* app;
    while ((app = pxsys_app_registry_next(apps, &cursor)) != NULL) {
        if (app->identity.app_id.size == length &&
            memcmp(app->identity.app_id.data, id, length) == 0)
            return app;
    }
    return NULL;
}

static bool simulator_app_data_size(void* context, const char* id, uint64_t* size, bool* done) {
    simulator_catalog_t* catalog = context;
    if (!size || !done) {
        pxsys_desktop_data_scan_close(&catalog->data_scan);
        return true;
    }
    if (id) {
        uint8_t publisher[32];
        pxsys_desktop_data_scan_close(&catalog->data_scan);
        if (!managed_data_publisher(catalog, id, publisher) ||
            !pxsys_desktop_data_scan_begin(catalog->state_root, id, publisher, &catalog->data_scan))
            return false;
    }
    return pxsys_desktop_data_scan_step(catalog->data_scan, size, done);
}

static void simulator_app_detail(void* context, pxsys_reference_managed_app_t* managed) {
    simulator_catalog_t* catalog = context;
    const pxsys_app_descriptor_t* app = find_managed_app(catalog, managed->identity);
    if (app == NULL) return;
    managed->installed = !managed->built_in && pxsys_desktop_package_installed(
        catalog->installed_packages_root, managed->identity);
    uint8_t publisher[32];
    managed->has_private_data = managed->installed &&
        managed_data_publisher(catalog, managed->identity, publisher) &&
        pxsys_desktop_package_has_data(catalog->state_root, managed->identity, publisher);
    managed->active = 0;
    pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(catalog->system);
    const size_t count = pxsys_task_manager_count(tasks);
    for (size_t i = 0; i < count; ++i) {
        pxsys_instance_ref_t ref;
        pxsys_instance_snapshot_t snapshot = {.struct_size = sizeof(snapshot)};
        if (pxsys_task_manager_task(tasks, i, &ref, &snapshot) == PXSYS_STATUS_OK &&
            snapshot.app != NULL && pxsys_app_identity_equal(&snapshot.app->identity, &app->identity)) {
            managed->active = 1;
            break;
        }
    }
}

static bool complete_app_action(simulator_catalog_t* catalog, const char* id,
                                 pxsys_reference_app_action_t action) {
    const pxsys_app_descriptor_t* app = find_managed_app(catalog, id);
    if (app == NULL || (app->flags & PXSYS_APP_FLAG_SYSTEM)) return false;
    uint8_t data_publisher[32];
    if (!managed_data_publisher(catalog, id, data_publisher)) return false;
    pxa_status_t result = pxsys_desktop_package_manage(catalog->installed_packages_root,
        catalog->state_root, id, data_publisher,
        (pxsys_desktop_package_action_t)action);
    if (result != PXA_STATUS_OK) {
        fprintf(stderr, "PXA simulator: package action %u for %s failed: %d\n", action, id, result);
        return false;
    }
    pxsys_app_registry_t* apps = pxsys_standard_system_apps(catalog->system);
    if (action == PXSYS_REFERENCE_APP_ACTION_UNINSTALL)
        return pxsys_app_registry_unregister(apps, &app->identity) == PXSYS_STATUS_OK;
    if (action != PXSYS_REFERENCE_APP_ACTION_CLEAR_DATA) {
        pxsys_app_descriptor_t replacement = *app;
        if (action == PXSYS_REFERENCE_APP_ACTION_ENABLE) replacement.flags |= PXSYS_APP_FLAG_ENABLED;
        else replacement.flags &= ~PXSYS_APP_FLAG_ENABLED;
        return pxsys_app_registry_update(apps, &replacement) == PXSYS_STATUS_OK;
    }
    return true;
}
static bool simulator_app_action(void* context, const char* identity,
                                 pxsys_reference_app_action_t action) {
    simulator_catalog_t* catalog = context;
    if (catalog == NULL || catalog->system == NULL || identity == NULL ||
        strlen(identity) >= sizeof(catalog->pending_id) ||
        action > PXSYS_REFERENCE_APP_ACTION_UNINSTALL || catalog->pending_id[0]) return false;
    const pxsys_app_descriptor_t* app = find_managed_app(catalog, identity);
    if (app == NULL || (app->flags & PXSYS_APP_FLAG_SYSTEM) || app->identity.app_id.size > 64) return false;
    char app_id[65];
    memcpy(app_id, app->identity.app_id.data, app->identity.app_id.size);
    app_id[app->identity.app_id.size] = 0;
    if (!pxsys_desktop_package_installed(catalog->installed_packages_root, app_id)) return false;
    if (action != PXSYS_REFERENCE_APP_ACTION_ENABLE) {
        pxsys_status_t stopped = stop_managed_app(catalog, &app->identity);
        if (stopped == PXSYS_STATUS_PENDING) {
            strcpy(catalog->pending_id, app_id); catalog->pending_action = action;
            return true; // Accepted; disk mutation waits for Guest shutdown.
        }
        if (stopped != PXSYS_STATUS_OK) return false;
    }
    return complete_app_action(catalog, app_id, action);
}
static pxsys_status_t launch_registered_app(pxsys_standard_system_t* system,
                                           const pxsys_app_descriptor_t* app) {
    pxsys_intent_t intent = {.struct_size = sizeof(intent),
                            .target = &app->identity,
                            .action = pxsys_string_from_cstr("system.intent.main"),
                            .flags = PXSYS_INTENT_FLAG_CLEAR_TOP};
    pxsys_instance_ref_t instance;
    return pxsys_task_manager_start(pxsys_standard_system_tasks(system), &intent, &instance);
}
static int control_app_action(void* context, const char* identity, unsigned action) {
    simulator_catalog_t* catalog = context;
    if (action >= PXSYS_PXADB_PACKAGE_RUN && action <= PXSYS_PXADB_PACKAGE_ACTIVE) {
        const pxsys_app_descriptor_t* app = find_managed_app(catalog, identity);
        if (app == NULL) return false;
        if (action == PXSYS_PXADB_PACKAGE_RUN) return launch_registered_app(catalog->system, app) == PXSYS_STATUS_OK;
        if (action == PXSYS_PXADB_PACKAGE_STOP) {
            pxsys_status_t result = stop_managed_app(catalog, &app->identity);
            return result == PXSYS_STATUS_OK || result == PXSYS_STATUS_PENDING;
        }
        pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(catalog->system);
        for (size_t index = 0; index < pxsys_task_manager_count(tasks); ++index) {
            pxsys_instance_ref_t ref;
            pxsys_instance_snapshot_t snapshot = {.struct_size = sizeof(snapshot)};
            if (pxsys_task_manager_task(tasks, index, &ref, &snapshot) == PXSYS_STATUS_OK &&
                snapshot.app != NULL && pxsys_app_identity_equal(&snapshot.app->identity, &app->identity))
                return true;
        }
        return false;
    }
    bool success = action <= PXSYS_REFERENCE_APP_ACTION_UNINSTALL &&
                   simulator_app_action(context, identity, (pxsys_reference_app_action_t)action);
    if (success && !catalog->pending_id[0] && catalog->ui != NULL)
        pxsys_reference_lvgl_refresh_apps(catalog->ui);
    return success;
}
static void poll_app_action(simulator_catalog_t* catalog) {
    if (!catalog->pending_id[0]) return;
    const pxsys_app_descriptor_t* app = find_managed_app(catalog, catalog->pending_id);
    if (app != NULL && stop_managed_app(catalog, &app->identity) != PXSYS_STATUS_OK) return;
    bool success = complete_app_action(catalog, catalog->pending_id, catalog->pending_action);
    catalog->pending_id[0] = 0;
    if (catalog->ui != NULL) pxsys_reference_lvgl_refresh_apps(catalog->ui);
    pxsys_toast_message_t toast;
    pxsys_locale_snapshot_t locale = {.struct_size = sizeof(locale)};
    bool chinese = pxsys_locale_service_get(pxsys_standard_system_locale(catalog->system), &locale) == PXSYS_STATUS_OK &&
                   locale.tag_size >= 2 && !memcmp(locale.tag, "zh", 2);
    pxsys_toast_message_init(&toast, pxsys_string_from_cstr(success
        ? (chinese ? "操作完成" : "Completed") : (chinese ? "应用操作失败，请重试" : "App operation failed")));
    toast.tone = success ? PXSYS_TOAST_SUCCESS : PXSYS_TOAST_ERROR;
    (void)pxsys_toast_service_post(pxsys_standard_system_toasts(catalog->system), &toast);
}

static bool simulator_launcher_load(void* context, char* order,
                                    size_t capacity) {
    char path[512];
    const char* root = context != NULL ? (const char*)context : getenv("HOME");
    FILE* file;
    size_t count;
    if (root == NULL || order == NULL || capacity < 2u ||
        snprintf(path, sizeof(path), "%s/%s", root,
                 context != NULL ? "launcher-order" :
                                   ".pxa-simulator-launcher-order") >=
            (int)sizeof(path)) return false;
    file = fopen(path, "rb");
    if (file == NULL) return false;
    count = fread(order, 1, capacity - 1u, file);
    fclose(file);
    order[count] = '\0';
    return true;
}

static void simulator_launcher_save(void* context, const char* order) {
    char path[512];
    char temporary[sizeof(path) + 4u];
    const char* root = context != NULL ? (const char*)context : getenv("HOME");
    FILE* file;
    if (root == NULL || order == NULL ||
        snprintf(path, sizeof(path), "%s/%s", root,
                 context != NULL ? "launcher-order" :
                                   ".pxa-simulator-launcher-order") >=
            (int)sizeof(path)) return;
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    file = fopen(temporary, "wb");
    if (file == NULL) return;
    const size_t size = strlen(order);
    const bool written = fwrite(order, 1, size, file) == size;
    if (fclose(file) != 0 || !written || rename(temporary, path) != 0)
        (void)unlink(temporary);
}

/* Permissions. The desktop adapter reads declared permissions from the
 * installed package manifest and keeps toggle decisions in memory: the UI
 * simulator does not own a persistent permission store. */
#if PXA_ENABLE_PERMISSIONS
#define SIMULATOR_PERMISSION_OVERRIDE_MAX 48

typedef struct {
    char app_id[PXSYS_REFERENCE_MANAGED_APP_IDENTITY_MAX];
    uint8_t permission_index;
    uint8_t granted;
    uint8_t used;
} simulator_permission_override_t;

static simulator_permission_override_t
    simulator_permission_overrides[SIMULATOR_PERMISSION_OVERRIDE_MAX];

static void copy_permission_text(char* destination, size_t capacity,
                                 pxa_bytes_t source) {
    size_t size = source.data == NULL ? 0 : source.size;
    if (capacity == 0) return;
    if (size >= capacity) size = capacity - 1;
    if (size != 0) memcpy(destination, source.data, size);
    destination[size] = '\0';
}

static int simulator_permission_decision(const char* app_id,
                                         size_t permission_index,
                                         bool* granted) {
    size_t index;
    for (index = 0; index < SIMULATOR_PERMISSION_OVERRIDE_MAX; ++index) {
        const simulator_permission_override_t* override =
            &simulator_permission_overrides[index];
        if (!override->used || override->permission_index != permission_index ||
            strcmp(override->app_id, app_id) != 0)
            continue;
        *granted = override->granted != 0;
        return 1;
    }
    return 0;
}

#endif

/* Parses the installed manifest. Callers release *encoded and *workspace. */
static int simulator_load_manifest(const simulator_catalog_t* catalog,
                                   const char* app_id, uint8_t** encoded,
                                   void** workspace,
                                   pxa_package_manifest_t** manifest) {
    char package_root[1400];
    char current_root[1400];
    char manifest_path[1400];
    struct stat metadata;
    const char* selected_root = package_root;
    pxa_package_limits_t limits;
    size_t encoded_size = 0;
    size_t workspace_size;
    *encoded = NULL;
    *workspace = NULL;
    *manifest = NULL;
    if (catalog == NULL || catalog->installed_packages_root == NULL ||
        app_id == NULL ||
        !app_id_is_safe(pxsys_string_from_cstr(app_id)) ||
        snprintf(package_root, sizeof(package_root), "%s/%s",
                 catalog->installed_packages_root, app_id) >=
            (int)sizeof(package_root) ||
        stat(package_root, &metadata) != 0 || !S_ISDIR(metadata.st_mode))
        return 0;
    if (snprintf(current_root, sizeof(current_root), "%s/current",
                 package_root) < (int)sizeof(current_root) &&
        stat(current_root, &metadata) == 0 && S_ISDIR(metadata.st_mode))
        selected_root = current_root;
    if (snprintf(manifest_path, sizeof(manifest_path), "%s/manifest.pxm",
                 selected_root) >= (int)sizeof(manifest_path) ||
        !read_regular_file(manifest_path, PXSYS_DESKTOP_MANIFEST_MAX_BYTES,
                           encoded, &encoded_size))
        return 0;
    pxa_package_limits_init(&limits);
    workspace_size = pxa_package_manifest_workspace_size(&limits);
    *workspace = malloc(workspace_size);
    if (*workspace == NULL ||
        pxa_package_manifest_parse(
            *workspace, workspace_size, (pxa_bytes_t){*encoded, encoded_size},
            &limits, manifest) != PXA_STATUS_OK ||
        !manifest_app_id_matches(*manifest, app_id)) {
        free(*workspace);
        free(*encoded);
        *workspace = NULL;
        *encoded = NULL;
        *manifest = NULL;
        return 0;
    }
    return 1;
}

#if PXA_ENABLE_PERMISSIONS
static size_t simulator_list_app_permissions(
    void* context, const char* identity,
    pxsys_reference_app_permission_t* output, size_t capacity) {
    const simulator_catalog_t* catalog = (const simulator_catalog_t*)context;
    uint8_t* encoded = NULL;
    void* workspace = NULL;
    pxa_package_manifest_t* manifest = NULL;
    size_t count;
    size_t index;
    if (!simulator_load_manifest(catalog, identity, &encoded, &workspace,
                                 &manifest))
        return 0;
    count = manifest->permission_count;
    if (output == NULL) {
        free(workspace);
        free(encoded);
        return count;
    }
    if (count > capacity) count = capacity;
    for (index = 0; index < count; ++index) {
        const pxa_package_permission_t* permission =
            &manifest->permissions[index];
        bool granted = false;
        memset(&output[index], 0, sizeof(output[index]));
        copy_permission_text(output[index].name, sizeof(output[index].name),
                             permission->name);
        copy_permission_text(output[index].scope, sizeof(output[index].scope),
                             permission->scope);
        output[index].required = permission->required != 0 ? 1 : 0;
        (void)simulator_permission_decision(identity, index, &granted);
        output[index].granted = granted ? 1 : 0;
    }
    free(workspace);
    free(encoded);
    return count;
}

static bool simulator_set_app_permission(void* context, const char* identity,
                                         size_t permission_index,
                                         bool granted) {
    const simulator_catalog_t* catalog = (const simulator_catalog_t*)context;
    uint8_t* encoded = NULL;
    void* workspace = NULL;
    pxa_package_manifest_t* manifest = NULL;
    size_t index;
    simulator_permission_override_t* target = NULL;
    if (identity == NULL ||
        !simulator_load_manifest(catalog, identity, &encoded, &workspace,
                                 &manifest) ||
        permission_index >= manifest->permission_count) {
        free(workspace);
        free(encoded);
        return false;
    }
    free(workspace);
    free(encoded);
    for (index = 0; index < SIMULATOR_PERMISSION_OVERRIDE_MAX; ++index) {
        if (simulator_permission_overrides[index].used &&
            strcmp(simulator_permission_overrides[index].app_id, identity) == 0 &&
            simulator_permission_overrides[index].permission_index ==
                permission_index) {
            target = &simulator_permission_overrides[index];
            break;
        }
    }
    if (target == NULL) {
        for (index = 0; index < SIMULATOR_PERMISSION_OVERRIDE_MAX; ++index) {
            if (!simulator_permission_overrides[index].used) {
                target = &simulator_permission_overrides[index];
                break;
            }
        }
    }
    if (target == NULL) return false;
    memset(target, 0, sizeof(*target));
    snprintf(target->app_id, sizeof(target->app_id), "%s", identity);
    target->permission_index = (uint8_t)permission_index;
    target->granted = granted ? 1 : 0;
    target->used = 1;
    return true;
}

#endif

typedef struct {
    pxsys_pxadb_control_t* control;
    pxsys_desktop_runtime_t* runtime;
    simulator_power_state_t* power;
    lv_display_t* display;
    const char* screenshot;
    uint32_t started, duration_ms;
    int captured;
} simulator_pump_t;

static int save_png(lv_display_t* display, const char* path);

static void pump_pxadb_control(void* context) {
    simulator_pump_t* pump = context;
    pxsys_pxadb_control_poll(pump->control);
    simulator_volume_poll(pump->power, pump->runtime);
    if (pump->duration_ms && lv_tick_elaps(pump->started) >= pump->duration_ms) {
        if (pump->screenshot && !pump->captured)
            pump->captured = save_png(pump->display, pump->screenshot) ? 1 : -1;
        pxsys_desktop_runtime_request_exit(pump->runtime);
    }
}

static void* simulator_allocate(void* context, size_t size) {
    simulator_memory_t* memory = (simulator_memory_t*)context;
    void* allocation = malloc(size);
    if (allocation != NULL) memory->allocations++;
    return allocation;
}

static void simulator_release(void* context, void* allocation) {
    simulator_memory_t* memory = (simulator_memory_t*)context;
    if (allocation != NULL) memory->allocations--;
    free(allocation);
}

static pxsys_allocator_t simulator_allocator(simulator_memory_t* memory) {
    pxsys_allocator_t allocator = {0};
    allocator.struct_size = sizeof(allocator);
    allocator.context = memory;
    allocator.allocate = simulator_allocate;
    allocator.release = simulator_release;
    return allocator;
}

static void sleep_ms(uint32_t milliseconds) {
    struct timespec delay = {
        (time_t)(milliseconds / 1000u),
        (long)(milliseconds % 1000u) * 1000000L,
    };
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {
    }
}

static int parse_u32(const char* value, uint32_t minimum, uint32_t maximum,
                     uint32_t* output) {
    char* end = NULL;
    unsigned long parsed = strtoul(value, &end, 10);
    if (value[0] == '\0' || end == NULL || *end != '\0' || parsed < minimum ||
        parsed > maximum) {
        return 0;
    }
    *output = (uint32_t)parsed;
    return 1;
}

static int parse_shape_background(const char* value,
                                  simulator_shape_background_t* output) {
    if (strcmp(value, "black") == 0)
        *output = SIMULATOR_SHAPE_BACKGROUND_BLACK;
    else if (strcmp(value, "matte") == 0)
        *output = SIMULATOR_SHAPE_BACKGROUND_MATTE;
    else
        return 0;
    return 1;
}

static void draw_mask_rect(lv_layer_t* layer,
                           const lv_draw_rect_dsc_t* descriptor, int32_t x1,
                           int32_t y1, int32_t x2, int32_t y2) {
    lv_area_t area;
    if (layer == NULL || descriptor == NULL || x1 > x2 || y1 > y2) return;
    area.x1 = x1;
    area.y1 = y1;
    area.x2 = x2;
    area.y2 = y2;
    lv_draw_rect(layer, descriptor, &area);
}

static int32_t circle_extent(int32_t radius, int32_t delta) {
    int64_t square = (int64_t)radius * radius - (int64_t)delta * delta;
    return square > 0 ? (int32_t)sqrt((double)square) : 0;
}

static void display_shape_mask_draw(lv_event_t* event) {
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_draw_rect_dsc_t descriptor;
    int32_t width = (int32_t)s_display_profile.width;
    int32_t height = (int32_t)s_display_profile.height;
    int32_t y;
    if (layer == NULL || width <= 0 || height <= 0) return;
    if (s_display_profile.shape != PXSYS_DISPLAY_SHAPE_ROUNDED_RECTANGLE &&
        s_display_profile.shape != PXSYS_DISPLAY_SHAPE_CIRCLE)
        return;

    lv_draw_rect_dsc_init(&descriptor);
    descriptor.bg_color = s_shape_background == SIMULATOR_SHAPE_BACKGROUND_BLACK
                              ? lv_color_black()
                              : lv_color_hex(UINT32_C(0x7a8494));
    descriptor.bg_opa = LV_OPA_COVER;

    if (s_display_profile.shape == PXSYS_DISPLAY_SHAPE_CIRCLE) {
        int32_t radius = width < height ? width / 2 : height / 2;
        int32_t center_x = width / 2;
        int32_t center_y = height / 2;
        for (y = 0; y < height; ++y) {
            int32_t delta = y - center_y;
            int32_t extent;
            int32_t left;
            int32_t right;
            if (delta < -radius || delta > radius) {
                draw_mask_rect(layer, &descriptor, 0, y, width - 1, y);
                continue;
            }
            extent = circle_extent(radius, delta);
            left = center_x - extent;
            right = center_x + extent;
            draw_mask_rect(layer, &descriptor, 0, y, left - 1, y);
            draw_mask_rect(layer, &descriptor, right + 1, y, width - 1, y);
        }
        return;
    }

#define DRAW_CORNER_MASK(radius_value, top_side, left_side)                 \
    do {                                                                      \
        int32_t radius = (int32_t)(radius_value);                             \
        int32_t row;                                                          \
        for (row = 0; row < radius; ++row) {                                  \
            int32_t draw_y = (top_side) ? row : height - row - 1;             \
            int32_t extent = circle_extent(radius, row - radius);             \
            int32_t masked = radius - extent;                                 \
            if (left_side)                                                     \
                draw_mask_rect(layer, &descriptor, 0, draw_y, masked - 1,     \
                               draw_y);                                        \
            else                                                               \
                draw_mask_rect(layer, &descriptor, width - masked, draw_y,    \
                               width - 1, draw_y);                             \
        }                                                                      \
    } while (0)
    DRAW_CORNER_MASK(s_display_profile.corner_radii.top_left, 1, 1);
    DRAW_CORNER_MASK(s_display_profile.corner_radii.top_right, 1, 0);
    DRAW_CORNER_MASK(s_display_profile.corner_radii.bottom_left, 0, 1);
    DRAW_CORNER_MASK(s_display_profile.corner_radii.bottom_right, 0, 0);
#undef DRAW_CORNER_MASK
}

static void display_shape_input_filter(lv_event_t* event) {
    lv_hit_test_info_t* hit_test = lv_event_get_hit_test_info(event);
    if (hit_test == NULL || hit_test->point == NULL) return;
    /* Consume only clicks outside the physical display shape. */
    hit_test->res = !pxsys_display_contains_point(&s_display_profile,
                                                  hit_test->point->x,
                                                  hit_test->point->y);
}

static void apply_display_shape_mask(
    lv_display_t* display, const pxsys_display_profile_t* profile,
    simulator_shape_background_t shape_background) {
    lv_obj_t* overlay;
    if (display == NULL || profile == NULL) return;
    s_display_profile = *profile;
    s_shape_background = shape_background;
    if (profile->shape != PXSYS_DISPLAY_SHAPE_ROUNDED_RECTANGLE &&
        profile->shape != PXSYS_DISPLAY_SHAPE_CIRCLE)
        return;
    overlay = lv_obj_create(lv_display_get_layer_sys(display));
    if (overlay == NULL) return;
    lv_obj_set_size(overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(overlay, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_pad_all(overlay, 0, 0);
    pxsys_lvgl_remove_flags(overlay, LV_OBJ_FLAG_SCROLLABLE);
    pxsys_lvgl_add_flags(overlay,
                    LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_add_event_cb(overlay, display_shape_input_filter,
                        LV_EVENT_HIT_TEST, NULL);
    lv_obj_add_event_cb(overlay, display_shape_mask_draw, LV_EVENT_DRAW_MAIN,
                        NULL);
    lv_obj_move_foreground(overlay);
}

static int parse_options(int argc, char** argv, simulator_options_t* options) {
    int index;
    *options = (simulator_options_t){
        480, 320, 0, PXSYS_COLOR_SCHEME_LIGHT,
        PXSYS_NAVIGATION_BUTTONS, "en-US", NULL, NULL,
        PXSYS_DISPLAY_SHAPE_RECTANGLE, 0, 160, SIMULATOR_SHAPE_BACKGROUND_MATTE,
        {0, 0, 0, 0}, 0, 0,
        9, 41, 82, 4, PXSYS_NETWORK_WIFI, 1, 0, 24u * 1024u,
        NULL, NULL, NULL, NULL, NULL, !PXSYS_SIMULATOR_NAVIGATION_BAR,
    };
    for (index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--dark") == 0) {
            options->scheme = PXSYS_COLOR_SCHEME_DARK;
        } else if (strcmp(argv[index], "--light") == 0) {
            options->scheme = PXSYS_COLOR_SCHEME_LIGHT;
        } else if (strcmp(argv[index], "--gestures") == 0) {
            options->navigation = PXSYS_NAVIGATION_GESTURES;
        } else if (strcmp(argv[index], "--navigation-bar") == 0) {
            options->no_navigation_bar = 0;
        } else if (strcmp(argv[index], "--no-navigation-bar") == 0) {
            options->no_navigation_bar = 1;
        } else if (strcmp(argv[index], "--smoke-test") == 0) {
            options->duration_ms = 300;
        } else if (strcmp(argv[index], "--self-test") == 0) {
            options->self_test = 1;
            options->duration_ms = 350;
        } else if (strcmp(argv[index], "--custom-theme") == 0) {
            options->custom_theme = 1;
        } else if (strcmp(argv[index], "--round") == 0) {
            options->shape = PXSYS_DISPLAY_SHAPE_CIRCLE;
            options->corner_radius = 0;
        } else if (strcmp(argv[index], "--corner-radius") == 0 &&
                   index + 1 < argc) {
            uint32_t radius;
            if (!parse_u32(argv[++index], 0, UINT16_MAX, &radius)) return 0;
            options->corner_radius = (uint16_t)radius;
            options->shape = radius == 0 ? PXSYS_DISPLAY_SHAPE_RECTANGLE
                                         : PXSYS_DISPLAY_SHAPE_ROUNDED_RECTANGLE;
        } else if (strcmp(argv[index], "--shape-background") == 0 &&
                   index + 1 < argc) {
            if (!parse_shape_background(argv[++index],
                                        &options->shape_background))
                return 0;
        } else if (strcmp(argv[index], "--profile") == 0 && index + 1 < argc) {
            const char* profile = argv[++index];
            if (strcmp(profile, "compact") == 0) {
                options->width = 296;
                options->height = 240;
            } else if (strcmp(profile, "phone") == 0) {
                options->width = 390;
                options->height = 844;
                options->navigation = PXSYS_NAVIGATION_GESTURES;
            } else if (strcmp(profile, "round") == 0) {
                options->width = 454;
                options->height = 454;
                options->shape = PXSYS_DISPLAY_SHAPE_CIRCLE;
                options->safe_insets = (pxsys_insets_t){67, 67, 67, 67};
                options->navigation = PXSYS_NAVIGATION_GESTURES;
            } else {
                return 0;
            }
        } else if (strcmp(argv[index], "--density-dpi") == 0 &&
                   index + 1 < argc) {
            uint32_t density;
            if (!parse_u32(argv[++index], 1, UINT16_MAX, &density)) return 0;
            options->density_dpi = (uint16_t)density;
        } else if (strcmp(argv[index], "--safe-insets") == 0 &&
                   index + 1 < argc) {
            unsigned top, right, bottom, left;
            char tail;
            if (sscanf(argv[++index], "%u,%u,%u,%u%c", &top, &right,
                       &bottom, &left, &tail) != 4 || top > UINT16_MAX ||
                right > UINT16_MAX || bottom > UINT16_MAX ||
                left > UINT16_MAX)
                return 0;
            options->safe_insets = (pxsys_insets_t){
                (uint16_t)top, (uint16_t)right, (uint16_t)bottom,
                (uint16_t)left};
        } else if (strcmp(argv[index], "--launch") == 0 &&
                   index + 1 < argc) {
            options->launch_app = argv[++index];
        } else if (strcmp(argv[index], "--screenshot") == 0 &&
                   index + 1 < argc) {
            options->screenshot = argv[++index];
        } else if (strcmp(argv[index], "--time") == 0 &&
                   index + 1 < argc) {
            unsigned hour, minute;
            char tail;
            if (sscanf(argv[++index], "%u:%u%c", &hour, &minute, &tail) != 2 ||
                hour > 23u || minute > 59u)
                return 0;
            options->hour = (uint8_t)hour;
            options->minute = (uint8_t)minute;
        } else if (strcmp(argv[index], "--battery") == 0 &&
                   index + 1 < argc) {
            uint32_t battery;
            if (!parse_u32(argv[++index], 0, 100, &battery)) return 0;
            options->battery = (uint8_t)battery;
        } else if (strcmp(argv[index], "--network") == 0 &&
                   index + 1 < argc) {
            const char* network = argv[++index];
            if (strcmp(network, "none") == 0)
                options->network = PXSYS_NETWORK_NONE;
            else if (strcmp(network, "wifi") == 0)
                options->network = PXSYS_NETWORK_WIFI;
            else if (strcmp(network, "cellular") == 0)
                options->network = PXSYS_NETWORK_CELLULAR;
            else if (strcmp(network, "ethernet") == 0)
                options->network = PXSYS_NETWORK_ETHERNET;
            else
                return 0;
        } else if (strcmp(argv[index], "--network-signal") == 0 &&
                   index + 1 < argc) {
            uint32_t signal;
            if (!parse_u32(argv[++index], 0, 4, &signal)) return 0;
            options->network_signal = (uint8_t)signal;
        } else if (strcmp(argv[index], "--permission") == 0 &&
                   index + 1 < argc) {
            const char* permission = argv[++index];
            if (strcmp(permission, "allow") == 0)
                options->permission_allowed = 1;
            else if (strcmp(permission, "deny") == 0)
                options->permission_allowed = 0;
            else
                return 0;
        } else if (strcmp(argv[index], "--storage-bytes") == 0 &&
                   index + 1 < argc) {
            if (!parse_u32(argv[++index], 0, UINT32_MAX,
                           &options->storage_bytes))
                return 0;
        } else if (strcmp(argv[index], "--installed-packages-root") == 0 &&
                   index + 1 < argc) {
            options->installed_packages_root = argv[++index];
        } else if (strcmp(argv[index], "--product-runner") == 0 &&
                   index + 1 < argc) {
            options->product_runner = argv[++index];
        } else if (strcmp(argv[index], "--publisher-key") == 0 &&
                   index + 1 < argc) {
            options->publisher_key = argv[++index];
        } else if (strcmp(argv[index], "--state-root") == 0 &&
                   index + 1 < argc) {
            options->state_root = argv[++index];
        } else if (strcmp(argv[index], "--pxadb-control-socket") == 0 &&
                   index + 1 < argc) {
            options->pxadb_control_socket = argv[++index];
        } else if (strcmp(argv[index], "--locale") == 0 && index + 1 < argc) {
            options->locale = argv[++index];
        } else if (strcmp(argv[index], "--width") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], 240, 4096, &options->width)) return 0;
        } else if (strcmp(argv[index], "--height") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], 240, 4096, &options->height)) return 0;
        } else if (strcmp(argv[index], "--duration-ms") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], 1, 3600000, &options->duration_ms))
                return 0;
        } else if (strcmp(argv[index], "--locked") == 0) {
            options->locked = 1;
        } else {
            return 0;
        }
    }
    /* The embedded runner reads this override too. Apply it to system chrome
     * and its reported metrics so button mode cannot inherit a Back strip
     * from a gesture profile. */
    const char* navigation_override = getenv("PXA_SIM_NAV_MODE");
    if (navigation_override &&
        (!strcmp(navigation_override, "buttons") ||
         !strcmp(navigation_override, "gesture") ||
         !strcmp(navigation_override, "gestures") ||
         !strcmp(navigation_override, "gesture-no-bar"))) {
        const unsigned mode = pxsys_simulator_navigation_mode(navigation_override);
        options->navigation = mode == 2u ? PXSYS_NAVIGATION_BUTTONS
                                         : PXSYS_NAVIGATION_GESTURES;
        options->no_navigation_bar = mode == 1u;
    }
    return 1;
}

static void print_usage(const char* program) {
    fprintf(stderr,
            "Usage: %s [--light|--dark] [--gestures] [--navigation-bar|--no-navigation-bar] [--locale TAG] "
            "[--profile compact|phone|round] [--width PX] [--height PX] "
            "[--round|--corner-radius PX] [--shape-background matte|black] "
            "[--safe-insets T,R,B,L] [--custom-theme] "
            "[--time HH:MM] [--battery 0..100] "
            "[--network none|wifi|cellular|ethernet] [--network-signal 0..4] "
            "[--permission allow|deny] [--storage-bytes N] "
            "[--installed-packages-root DIR --product-runner PATH "
            "--publisher-key DER --state-root DIR] "
            "[--density-dpi DPI] [--launch APP_ID] [--locked] [--screenshot PNG] [--duration-ms MS] "
            "[--smoke-test|--self-test]\n",
            program);
}

static uint8_t* copy_screenshot_pixels(lv_display_t* display, int width, int height) {
    lv_draw_buf_t* draw_buffer = lv_display_get_buf_active(display);
    const uint32_t source_stride = lv_draw_buf_width_to_stride(
        (uint32_t)width, lv_display_get_color_format(display));
    if (draw_buffer == NULL || draw_buffer->data == NULL || width <= 0 ||
        height <= 0 || (size_t)width > SIZE_MAX / 4u / (size_t)height ||
        draw_buffer->data_size < (size_t)source_stride * (size_t)height)
        return NULL;
    uint8_t* pixels = malloc((size_t)width * (size_t)height * 4u);
    if (pixels == NULL) return NULL;
    if (SDL_ConvertPixels(width, height, SDL_PIXELFORMAT_RGB888,
                          draw_buffer->data, (int)source_stride,
                          SDL_PIXELFORMAT_RGBA32, pixels, width * 4) != 0) {
        free(pixels);
        return NULL;
    }
    return pixels;
}

static int write_screenshot_png(const char* path, uint8_t* pixels, int width, int height,
                                const pxsys_display_profile_t* profile) {
    png_structp png = NULL;
    png_infop info = NULL;
    FILE* file = NULL;
    png_bytep* rows = malloc((size_t)height * sizeof(*rows));
    int ok = 0;
    if (rows == NULL) return 0;
    if (profile->shape != PXSYS_DISPLAY_SHAPE_RECTANGLE) {
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            if (!pxsys_display_contains_point(profile, x, y))
                memset(pixels + ((size_t)y * (size_t)width + (size_t)x) * 4u, 0, 4);
        }
    }
    file = fopen(path, "wb");
    if (file == NULL) goto done;
    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) goto done;
    info = png_create_info_struct(png);
    if (info == NULL) goto done;
    for (int y = 0; y < height; ++y)
        rows[y] = pixels + (size_t)y * (size_t)width * 4u;
    ok = pxsys_png_write(png,info,file,(png_uint_32)width,(png_uint_32)height,rows);
done:
    if (png != NULL)
        png_destroy_write_struct(&png, info == NULL ? NULL : &info);
    if (file != NULL && fclose(file) != 0) ok = 0;
    free(rows);
    return ok;
}

static int save_png(lv_display_t* display, const char* path) {
    if (display == NULL || path == NULL) return 0;
    lv_refr_now(display);
    const int width = lv_display_get_horizontal_resolution(display);
    const int height = lv_display_get_vertical_resolution(display);
    uint8_t* pixels = copy_screenshot_pixels(display, width, height);
    const int ok = pixels != NULL && write_screenshot_png(path, pixels, width, height,
                                                            &s_display_profile);
    free(pixels);
    return ok;
}

typedef struct {
    lv_display_t* display;
    const char* state_root;
    SDL_Thread* thread;
    SDL_atomic_t result;
    uint8_t* pixels;
    pxsys_display_profile_t profile;
} simulator_screenshot_t;

static bool screenshot_mkdir(const char* path) {
    struct stat info;
#if defined(_WIN32)
    const int created = _mkdir(path);
#else
    const int created = mkdir(path, 0755);
#endif
    return created == 0 ||
        (errno == EEXIST && stat(path, &info) == 0 && S_ISDIR(info.st_mode));
}

static int save_user_screenshot(void* context) {
    simulator_screenshot_t* shot = context;
    char* pref_path = shot->state_root == NULL ? SDL_GetPrefPath("PXA", "Simulator") : NULL;
    const char* root = shot->state_root != NULL ? shot->state_root : pref_path;
    char pictures[512], directory[sizeof(pictures) + sizeof("/Screenshots")];
    char path[sizeof(directory) + 64], temporary[sizeof(path) + 5];
    bool saved = false;
    if (root != NULL && screenshot_mkdir(root)) {
        const int length = snprintf(pictures, sizeof(pictures), "%s/Pictures", root);
        if (length > 0 && length < (int)sizeof(pictures)) {
            snprintf(directory, sizeof(directory), "%s/Screenshots", pictures);
            if (screenshot_mkdir(pictures) && screenshot_mkdir(directory)) {
                snprintf(path, sizeof(path), "%s/Screenshot-%lld-%lx-%lx.png", directory,
                         (long long)time(NULL), (unsigned long)getpid(), (unsigned long)SDL_GetTicks());
                snprintf(temporary, sizeof(temporary), "%s.tmp", path);
                saved = write_screenshot_png(temporary, shot->pixels, shot->profile.width,
                                             shot->profile.height, &shot->profile) &&
                        rename(temporary, path) == 0;
                if (!saved) unlink(temporary);
            }
        }
    }
    free(shot->pixels);
    shot->pixels = NULL;
    SDL_free(pref_path);
    SDL_AtomicSet(&shot->result, saved ? PXSYS_STATUS_OK : PXSYS_STATUS_INTERNAL);
    return 0;
}

static pxsys_status_t simulator_screenshot_start(void* context, uint16_t width, uint16_t height) {
    simulator_screenshot_t* shot = context;
    if (shot->thread != NULL) return PXSYS_STATUS_BUSY;
    if (width != lv_display_get_horizontal_resolution(shot->display) ||
        height != lv_display_get_vertical_resolution(shot->display))
        return PXSYS_STATUS_UNAVAILABLE;
    shot->pixels = copy_screenshot_pixels(shot->display, width, height);
    if (shot->pixels == NULL) return PXSYS_STATUS_NO_MEMORY;
    shot->profile = s_display_profile;
    SDL_AtomicSet(&shot->result, PXSYS_STATUS_PENDING);
    shot->thread = SDL_CreateThread(save_user_screenshot, "pxa-screenshot", shot);
    if (shot->thread == NULL) {
        free(shot->pixels);
        shot->pixels = NULL;
        return PXSYS_STATUS_NO_MEMORY;
    }
    return PXSYS_STATUS_PENDING;
}

static pxsys_status_t simulator_screenshot_result(void* context) {
    simulator_screenshot_t* shot = context;
    const pxsys_status_t result = SDL_AtomicGet(&shot->result);
    if (result != PXSYS_STATUS_PENDING && shot->thread != NULL) {
        SDL_WaitThread(shot->thread, NULL);
        shot->thread = NULL;
    }
    return result;
}

static pxsys_status_t launch_app(pxsys_standard_system_t* system,
                                 const char* app_id) {
    if (system == NULL || app_id == NULL) return PXSYS_STATUS_INVALID_ARGUMENT;
    pxsys_app_registry_t* apps = pxsys_standard_system_apps(system);
    for (size_t index = 0; index < pxsys_app_registry_count(apps); ++index) {
        const pxsys_app_descriptor_t* app = pxsys_app_registry_at(apps, index);
        if (app != NULL && (app->flags & PXSYS_APP_FLAG_LAUNCHER) != 0 &&
            app->identity.app_id.size == strlen(app_id) &&
            memcmp(app->identity.app_id.data, app_id,
                   app->identity.app_id.size) == 0) {
            return launch_registered_app(system, app);
        }
    }
    fprintf(stderr, "PXA simulator: launcher app is not registered: %s\n", app_id);
    return PXSYS_STATUS_NOT_FOUND;
}

static int run_simulator(const simulator_options_t* options) {
    simulator_memory_t memory = {0};
    pxsys_allocator_t allocator = simulator_allocator(&memory);
    pxsys_lvgl_renderer_config_t renderer_config;
    pxsys_lvgl_renderer_t* renderer = NULL;
    pxsys_renderer_provider_t renderer_provider;
    pxsys_standard_system_config_t system_config;
    pxsys_standard_system_t* system = NULL;
    pxsys_desktop_runtime_t* simulator_runtime = NULL;
    pxsys_runtime_provider_t runtime_provider;
    pxsys_desktop_runtime_fixture_t runtime_fixture;
    simulator_icon_resolver_t icon_resolver = {0};
    simulator_catalog_t catalog = {0};
    simulator_device_info_t device_info;
    simulator_wifi_t simulated_wifi = {0};
    simulator_preferences_t preferences = {0};
    preferences.bluetooth.generation = 1;
    preferences.bluetooth.capabilities = PXSYS_BT_LE | PXSYS_BT_CLASSIC;
    preferences.bt_identity = (pxsys_bt_identity_t){.name = "PXA Simulator", .link_capabilities = PXSYS_BT_LE,
        .discoverable_capabilities = PXSYS_BT_LE | PXSYS_BT_CLASSIC};
    simulator_bluetooth_identity_changed(&preferences);
    const pxsys_bt_provider_t bluetooth = {
        &preferences, simulator_bluetooth_read, simulator_bluetooth_start, simulator_bluetooth_stop, simulator_bluetooth_read_session,
        simulator_bluetooth_identity, simulator_bluetooth_name, simulator_bluetooth_visibility,
        simulator_bluetooth_connect, simulator_bluetooth_disconnect,
    };
    pxsys_reference_lvgl_config_t ui_config;
    pxsys_reference_lvgl_t* ui = NULL;
    lv_display_t* display = NULL;
    lv_indev_t* mouse = NULL;
    lv_indev_t* keyboard = NULL;
    simulator_power_state_t power_state = {0};
    pxsys_pxadb_control_t pxadb_control = {.listener = -1};
    simulator_pump_t pump = {0};
    simulator_screenshot_t screenshot = {.state_root = options->state_root};
    uint32_t started;
    uint8_t publisher_root[PXSYS_PUBLISHER_ROOT_BYTES];
    int result = 1;
    uint8_t catalog_locale_subscribed = 0;
    uint8_t preferences_theme_subscribed = 0;
    uint8_t preferences_status_subscribed = 0;
    uint8_t power_event_watch_added = 0;

    memset(publisher_root, 0x52, sizeof(publisher_root));
    preferences.volume = 64;
    preferences.brightness = 72;
    simulator_preferences_init(&preferences, options->state_root);

    lv_init();
    if (!create_ui_fonts(options->density_dpi ? options->density_dpi : 160)) goto done;
    display = lv_sdl_window_create((int32_t)options->width,
                                   (int32_t)options->height);
    if (display == NULL) goto done;
    if (options->shape == PXSYS_DISPLAY_SHAPE_CIRCLE ||
        options->shape == PXSYS_DISPLAY_SHAPE_ROUNDED_RECTANGLE) {
        uint16_t radius = options->shape == PXSYS_DISPLAY_SHAPE_CIRCLE
                              ? LV_RADIUS_CIRCLE
                              : options->corner_radius;
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
        lv_obj_set_style_radius(lv_screen_active(), radius, 0);
        lv_obj_set_style_clip_corner(lv_screen_active(), true, 0);
    }
    lv_sdl_window_set_title(display, "PXA System Standard UI");
    lv_sdl_window_set_resizeable(display, true);
    mouse = lv_sdl_mouse_create();
    keyboard = lv_sdl_keyboard_create();
    if (mouse == NULL || keyboard == NULL) goto done;
    lv_indev_set_display(mouse, display);
    lv_indev_set_display(keyboard, display);

    pxsys_lvgl_renderer_config_init(&renderer_config);
    renderer_config.parent = lv_screen_active();
    renderer_config.allocator = allocator;
    if (pxsys_lvgl_renderer_create(&renderer_config, &renderer) !=
        PXSYS_STATUS_OK) goto done;
    if (pxsys_lvgl_renderer_provider(renderer, &renderer_provider) !=
        PXSYS_STATUS_OK) goto done;

    pxsys_standard_system_config_init(&system_config);
    system_config.max_apps = 128;
    system_config.allocator = allocator;
    system_config.initial_renderer = &renderer_provider;
    pxsys_display_profile_init(&system_config.initial_display,
                               options->width, options->height);
    system_config.initial_display.shape = options->shape;
    if (options->density_dpi != 0)
        system_config.initial_display.density_dpi = options->density_dpi;
    lv_display_set_dpi(display, system_config.initial_display.density_dpi);
    system_config.initial_display.safe_insets = options->safe_insets;
    if (options->shape == PXSYS_DISPLAY_SHAPE_CIRCLE ||
        options->shape == PXSYS_DISPLAY_SHAPE_ROUNDED_RECTANGLE) {
        uint16_t radius = options->shape == PXSYS_DISPLAY_SHAPE_CIRCLE
                              ? (uint16_t)((options->width < options->height
                                                ? options->width : options->height) / 2u)
                              : options->corner_radius;
        system_config.initial_display.corner_radii =
            (pxsys_corner_radii_t){radius, radius, radius, radius};
    }
    if (pxsys_display_profile_validate(&system_config.initial_display) !=
        PXSYS_STATUS_OK)
        goto done;
    apply_display_shape_mask(display, &system_config.initial_display,
                             options->shape_background);
    if (options->custom_theme) {
        if (pxsys_theme_snapshot_init_custom(
                &system_config.initial_theme,
                pxsys_string_from_cstr("simulator-mint"), options->scheme) !=
            PXSYS_STATUS_OK)
            goto done;
        system_config.initial_theme.colors[PXSYS_COLOR_BACKGROUND] =
            UINT32_C(0xfff3f7f5);
        system_config.initial_theme.colors[PXSYS_COLOR_SURFACE] =
            UINT32_C(0xffffffff);
        system_config.initial_theme.colors[PXSYS_COLOR_TEXT_PRIMARY] =
            UINT32_C(0xff15251f);
        system_config.initial_theme.colors[PXSYS_COLOR_ACCENT] =
            UINT32_C(0xff087f5b);
        system_config.initial_theme.colors[PXSYS_COLOR_ON_ACCENT] =
            UINT32_C(0xffffffff);
    } else {
        pxsys_theme_snapshot_init(&system_config.initial_theme,
                                  preferences.loaded
                                      ? (pxsys_color_scheme_t)preferences.scheme
                                      : options->scheme);
        if (preferences.loaded) {
            system_config.initial_theme.contrast = (pxsys_contrast_t)preferences.contrast;
            (void)pxsys_theme_snapshot_apply_palette(
                &system_config.initial_theme,
                (pxsys_theme_palette_t)preferences.palette);
        }
    }
    if (!preferences.loaded) {
        preferences.scheme =
            (uint8_t)system_config.initial_theme.effective_scheme;
        preferences.palette = PXSYS_THEME_PALETTE_BLUE;
    }
    pxsys_reference_theme_adapt_display(&system_config.initial_display,
                                        &system_config.initial_theme);
    if (pxsys_locale_snapshot_init(
            &system_config.initial_locale,
            pxsys_string_from_cstr(options->locale)) != PXSYS_STATUS_OK) goto done;
    pxsys_system_status_snapshot_init(&system_config.initial_system_status);
    system_config.initial_system_status.time_valid = 1;
    system_config.initial_system_status.hour = options->hour;
    system_config.initial_system_status.minute = options->minute;
    system_config.initial_system_status.battery_valid = 1;
    system_config.initial_system_status.battery_percent = options->battery;
    system_config.initial_system_status.network_connected =
        options->network != PXSYS_NETWORK_NONE;
    system_config.initial_system_status.network_signal_level =
        options->network_signal;
    system_config.initial_system_status.network_type = options->network;
    system_config.initial_system_status.wifi_supported = 1;
    system_config.initial_system_status.wifi_enabled =
        options->network == PXSYS_NETWORK_WIFI;
    system_config.initial_system_status.wifi_connected =
        options->network == PXSYS_NETWORK_WIFI;
    system_config.initial_system_status.wifi_signal_level =
        options->network == PXSYS_NETWORK_WIFI ? options->network_signal : 0;
    system_config.initial_system_status.cellular_supported = 1;
    system_config.initial_system_status.cellular_enabled =
        options->network == PXSYS_NETWORK_CELLULAR;
    system_config.initial_system_status.cellular_connected =
        options->network == PXSYS_NETWORK_CELLULAR;
    system_config.initial_system_status.cellular_signal_level =
        options->network == PXSYS_NETWORK_CELLULAR ? options->network_signal : 0;
    system_config.initial_system_status.volume_supported = 1;
    system_config.initial_system_status.volume_percent = preferences.volume;
    system_config.initial_system_status.brightness_supported = 1;
    system_config.initial_system_status.brightness_percent = preferences.brightness;
    system_config.initial_system_status.bluetooth_supported = 1;
    system_config.control_context = &preferences;
    system_config.set_level = simulator_set_level;
    system_config.set_toggle = simulator_bluetooth_power;
    if (pxsys_standard_system_create(&system_config, &system) !=
        PXSYS_STATUS_OK) goto done;
    preferences.system = system;

    runtime_fixture.bluetooth = NULL;
#if PXA_ENABLE_PERMISSIONS
    pxa_bluetooth_backend_t guest_bluetooth;
    if (pxsys_bt_guest_backend_init(&bluetooth, &guest_bluetooth) == PXSYS_STATUS_OK)
        runtime_fixture.bluetooth = &guest_bluetooth;
#endif
    runtime_fixture.permission_allowed = options->permission_allowed;
    runtime_fixture.storage_bytes = options->storage_bytes;
    runtime_fixture.installed_packages_root = options->installed_packages_root;
    runtime_fixture.publisher_key = options->publisher_key;
    runtime_fixture.state_root = options->state_root;
    runtime_fixture.navigation_gestures =
        options->navigation == PXSYS_NAVIGATION_GESTURES;
    runtime_fixture.navigation_bar_enabled = !options->no_navigation_bar;
    pump.control = &pxadb_control;
    pump.power = &power_state;
    pump.display = display;
    pump.duration_ms = options->duration_ms;
    pump.screenshot = options->screenshot;
    runtime_fixture.pump_context = &pump;
    runtime_fixture.pump = pump_pxadb_control;
    runtime_fixture.dialog_fonts = (pxa_lvgl_dialog_fonts_t){
        .body = simulator_ui_fonts.body, .label = simulator_ui_fonts.label,
        .caption = simulator_ui_fonts.caption, .title = simulator_ui_fonts.title};
    icon_resolver.installed_packages_root = options->installed_packages_root;
    catalog.system = system;
    catalog.installed_packages_root = options->installed_packages_root;
    catalog.state_root = options->state_root;
    device_info.width = options->width;
    device_info.height = options->height;
    device_info.storage_bytes = options->storage_bytes;
    device_info.density_dpi = options->density_dpi;
    if (pxsys_desktop_runtime_create(system, renderer, &runtime_fixture, allocator,
                                     &simulator_runtime) != PXSYS_STATUS_OK)
        goto done;
    if (pxsys_desktop_runtime_provider(simulator_runtime,
                                        &runtime_provider) != PXSYS_STATUS_OK ||
        pxsys_runtime_register_provider(pxsys_standard_system_runtime(system),
                                        &runtime_provider) != PXSYS_STATUS_OK)
        goto done;
    if (pxsys_locale_service_subscribe(pxsys_standard_system_locale(system),
                                       &catalog, catalog_locale_changed) !=
        PXSYS_STATUS_OK)
        goto done;
    catalog_locale_subscribed = 1;
    if (sync_installed_catalog(&catalog) != PXSYS_STATUS_OK)
        goto done;

    catalog.runtime=simulator_runtime;
    pxsys_reference_lvgl_config_init(&ui_config);
    ui_config.max_launcher_apps = system_config.max_apps;
    if (options->no_navigation_bar)
        ui_config.features &= ~PXSYS_REFERENCE_UI_NAVIGATION_BAR;
    ui_config.input_method_context=&catalog; ui_config.input_method_list=simulator_ime_list;
    ui_config.input_method_preferences=simulator_ime_preferences;
    ui_config.input_method_select=simulator_ime_select; ui_config.input_method_managed=simulator_ime_managed;
    ui_config.system = system;
    screenshot.display = display;
    ui_config.screenshot_context = &screenshot;
    ui_config.screenshot_start = simulator_screenshot_start;
    ui_config.screenshot_result = simulator_screenshot_result;
    simulated_wifi.connected = options->network == PXSYS_NETWORK_WIFI;
    snprintf(simulated_wifi.ssid, sizeof(simulated_wifi.ssid), "PXA Simulator");
    snprintf(simulated_wifi.saved[0].ssid,
             sizeof(simulated_wifi.saved[0].ssid), "PXA Simulator");
    simulated_wifi.saved_count = 1;
    ui_config.bluetooth = &bluetooth;
    ui_config.wifi_context = &simulated_wifi;
    ui_config.wifi_scan = simulator_wifi_scan;
    ui_config.wifi_connect = simulator_wifi_connect;
    ui_config.wifi_connect_saved = simulator_wifi_connect_saved;
    ui_config.wifi_current = simulator_wifi_current;
    ui_config.wifi_details = simulator_wifi_details;
    ui_config.wifi_saved_list = simulator_wifi_saved_list;
    ui_config.wifi_forget = simulator_wifi_forget;
    /* The standard system UI lives on the top layer, matching the product
     * integration viewport: application surfaces stay below the system chrome
     * so the status bar, navigation gestures and recents keep working while a
     * Guest application is foreground. */
    ui_config.parent = lv_display_get_layer_top(display);
    ui_config.text_font = simulator_ui_fonts.body;
    ui_config.title_font = simulator_ui_fonts.headline;
    ui_config.fonts[PXSYS_TYPOGRAPHY_DISPLAY] = simulator_ui_fonts.display;
    ui_config.fonts[PXSYS_TYPOGRAPHY_HEADLINE] = ui_config.title_font;
    ui_config.fonts[PXSYS_TYPOGRAPHY_TITLE] = simulator_ui_fonts.title;
    ui_config.fonts[PXSYS_TYPOGRAPHY_BODY] = ui_config.text_font;
    ui_config.fonts[PXSYS_TYPOGRAPHY_LABEL] = simulator_ui_fonts.label;
    ui_config.fonts[PXSYS_TYPOGRAPHY_CAPTION] = simulator_ui_fonts.caption;
    ui_config.allocator = allocator;
    ui_config.navigation_mode = options->navigation;
    ui_config.app_icon_context = &icon_resolver;
    ui_config.resolve_app_icon = resolve_launcher_icon;
    ui_config.device_info_context = &device_info;
    ui_config.device_info = simulator_device_info;
    ui_config.memory_info = simulator_memory_info;
    ui_config.app_manager_context = &catalog;
    ui_config.app_list = simulator_list_apps;
    ui_config.app_action = simulator_app_action;
    ui_config.app_detail = simulator_app_detail;
    ui_config.app_data_size = simulator_app_data_size;
    ui_config.launcher_order_context = (void*)options->state_root;
    ui_config.launcher_order_load = simulator_launcher_load;
    ui_config.launcher_order_save = simulator_launcher_save;
#if PXA_ENABLE_PERMISSIONS
    ui_config.app_permission_context = &catalog;
    ui_config.app_permission_list = simulator_list_app_permissions;
    ui_config.app_permission_set = simulator_set_app_permission;
#endif
    memcpy(ui_config.publisher_root, publisher_root,
           sizeof(ui_config.publisher_root));
    if (pxsys_reference_lvgl_create(&ui_config, &ui) != PXSYS_STATUS_OK)
        goto done;
    if (pxsys_reference_lvgl_start(ui) != PXSYS_STATUS_OK) goto done;
    if (pxsys_theme_service_subscribe(
            pxsys_standard_system_theme(system), &preferences,
            simulator_preferences_theme_changed) != PXSYS_STATUS_OK)
        goto done;
    preferences_theme_subscribed = 1;
    if (pxsys_system_status_service_subscribe(
            pxsys_standard_system_status(system), &preferences,
            simulator_preferences_status_changed) != PXSYS_STATUS_OK)
        goto done;
    preferences_status_subscribed = 1;
    catalog.ui = ui;
    if (options->locked &&
        pxsys_reference_lvgl_set_locked(ui, true) != PXSYS_STATUS_OK)
        goto done;
    power_state.ui = ui;
    power_state.prefs = &preferences;
    power_state.window_id = SDL_GetWindowID(lv_sdl_window_get_window(display));
    (void)pxsys_reference_lvgl_set_power_action_callback(
        ui, &power_state, simulator_power_action);
    SDL_AddEventWatch(simulator_power_event_watch, &power_state);
    power_event_watch_added = 1;

    if (options->pxadb_control_socket != NULL &&
        !pxsys_pxadb_control_start(&pxadb_control,
                                   options->pxadb_control_socket, display,
                                   &catalog, refresh_installed_catalog))
        goto done;

    pxadb_control.package_action = control_app_action;
    pxadb_control.inspect_context = simulator_runtime;
    pxadb_control.inspect_ui = pxsys_desktop_runtime_inspect_ui;
    pxadb_control.runtime_info = pxsys_desktop_runtime_runtime_info;

    if (options->launch_app != NULL &&
        launch_app(system, options->launch_app) !=
            PXSYS_STATUS_OK) {
        fprintf(stderr, "PXA simulator: cannot launch %s\n",
                options->launch_app);
        goto done;
    }
    if (options->self_test) {
        pxsys_theme_snapshot_t changed;
        pxsys_locale_snapshot_t locale;
        pxsys_theme_snapshot_init(
            &changed, options->scheme == PXSYS_COLOR_SCHEME_DARK
                          ? PXSYS_COLOR_SCHEME_LIGHT
                          : PXSYS_COLOR_SCHEME_DARK);
        if (pxsys_theme_service_update(pxsys_standard_system_theme(system),
                                       &changed) != PXSYS_STATUS_OK ||
            pxsys_locale_snapshot_init(&locale,
                                       pxsys_string_from_cstr("zh-CN")) !=
                PXSYS_STATUS_OK ||
            pxsys_locale_service_update(pxsys_standard_system_locale(system),
                                        &locale) != PXSYS_STATUS_OK)
            goto done;
    }
    started = lv_tick_get();
    pump.started = started;
    pump.runtime = simulator_runtime;
    while (lv_display_get_default() != NULL &&
           !power_state.quit_requested &&
           (options->duration_ms == 0 ||
            lv_tick_elaps(started) < options->duration_ms)) {
        poll_app_action(&catalog);
        pxsys_pxadb_control_poll(&pxadb_control);
        uint32_t delay = lv_timer_handler();
        if (lv_display_get_default() == NULL) break;
        simulator_volume_poll(&power_state, simulator_runtime);
        simulator_power_poll(&power_state);
        /* Input can queue a Guest launch during this iteration. Start it
         * before sleeping, and paint the restored shell immediately on exit. */
        if (!power_state.quit_requested && pxsys_desktop_runtime_poll(simulator_runtime))
            continue;
        if (delay < 1) delay = 1;
        if (delay > 16) delay = 16;
        sleep_ms(delay);
    }
    if (options->screenshot != NULL &&
        (pump.captured < 0 || (!pump.captured && !save_png(display, options->screenshot)))) {
        fprintf(stderr, "PXA simulator: cannot write screenshot %s\n",
                options->screenshot);
        goto done;
    }
    const int launch_failed = options->launch_app != NULL &&
        pxsys_desktop_runtime_product_failed(simulator_runtime);
    if (lv_display_get_default() == NULL) {
        /* SDL has already destroyed the display and every LVGL object below
         * it. Do not run App-stop or UI-destroy callbacks against those stale
         * objects; this desktop process is terminating immediately. */
        if (screenshot.thread != NULL) SDL_WaitThread(screenshot.thread, NULL);
        return launch_failed ? 1 : 0;
    }
    result = launch_failed ? 1 : 0;

done:
    if (screenshot.thread != NULL) SDL_WaitThread(screenshot.thread, NULL);
    if (power_event_watch_added)
        SDL_DelEventWatch(simulator_power_event_watch, &power_state);
    if (preferences_status_subscribed)
        (void)pxsys_system_status_service_unsubscribe(
            pxsys_standard_system_status(system), &preferences,
            simulator_preferences_status_changed);
    if (preferences_theme_subscribed)
        (void)pxsys_theme_service_unsubscribe(
            pxsys_standard_system_theme(system), &preferences,
            simulator_preferences_theme_changed);
    pxsys_pxadb_control_stop(&pxadb_control);
    if (power_state.screen_off_overlay != NULL &&
        lv_display_get_default() != NULL)
        lv_obj_delete(power_state.screen_off_overlay);
    if (catalog_locale_subscribed)
        (void)pxsys_locale_service_unsubscribe(
            pxsys_standard_system_locale(system), &catalog,
            catalog_locale_changed);
    if (system != NULL)
        (void)pxsys_task_manager_finish_all(
            pxsys_standard_system_tasks(system), PXSYS_STOP_SHUTDOWN);
    if (ui != NULL && pxsys_reference_lvgl_destroy(ui) != PXSYS_STATUS_OK)
        result = 1;
    if (system != NULL && simulator_runtime != NULL) {
        (void)pxsys_runtime_unregister_provider(
            pxsys_standard_system_runtime(system),
            pxsys_string_from_cstr("pxa-sim"));
        if (pxsys_desktop_runtime_destroy(simulator_runtime) !=
            PXSYS_STATUS_OK)
            result = 1;
    }
    if (system != NULL && pxsys_standard_system_destroy(system) != PXSYS_STATUS_OK)
        result = 1;
    if (renderer != NULL && pxsys_lvgl_renderer_destroy(renderer) != PXSYS_STATUS_OK)
        result = 1;
    if (display != NULL && lv_display_get_default() != NULL)
        lv_display_delete(display);
    destroy_ui_fonts();
    lv_deinit();
    if (memory.allocations != 0) {
        fprintf(stderr, "PXA simulator leaked %zu owned allocations\n",
                memory.allocations);
        result = 1;
    }
    return result;
}

int main(int argc, char** argv) {
    SDL_SetMainReady();
    simulator_options_t options;
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("PXA desktop simulator %s\n", PXA_VERSION_STRING);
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
    return run_simulator(&options);
}

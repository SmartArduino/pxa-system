#include "simulator_runtime.h"
#include "product_runner.h"
#include "pxa/posix/pxa_posix_ime.h"
#include "pxsys/reference_layout.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define PXSYS_DESKTOP_RUNTIME_MAGIC UINT32_C(0x50584452)
#define PXSYS_DESKTOP_RUNTIME_ID "pxa-sim"

typedef struct simulator_instance {
    struct pxsys_desktop_runtime* runtime;
    struct simulator_instance* next;
    const pxsys_app_descriptor_t* app;
    pxsys_surface_ref_t surface;
    lv_obj_t* root;
    lv_obj_t* title;
    lv_obj_t* description;
    lv_obj_t* status;
    pxsys_rect_t content_rect;
    uint32_t display_width;
    uint32_t display_height;
    char product_package_path[1200];
    pxa_window_configuration_t window_configuration;
    void (*set_product_focus)(void* runner, bool focused);
    void (*request_product_exit)(void* runner);
    void* product_runner;
    pxsys_instance_ref_t reference;
    pxsys_stop_reason_t stop_reason;
    uint8_t window_configuration_set;
    uint8_t foreground;
    uint8_t product_launch_pending;
    uint8_t product_completed;
} simulator_instance_t;

struct pxsys_desktop_runtime {
    uint32_t magic;
    pxsys_standard_system_t* system;
    pxsys_lvgl_renderer_t* renderer;
    pxsys_allocator_t allocator;
    pxsys_pxa_runtime_t* pxa;
    simulator_instance_t* instances;
    pxsys_theme_snapshot_t theme;
    pxsys_locale_snapshot_t locale;
    pxsys_display_profile_t native_display;
    uint8_t native_display_valid, display_rotation;
    uint8_t product_failed;
    pxsys_desktop_runtime_fixture_t fixture;
};

bool pxsys_desktop_runtime_product_failed(const pxsys_desktop_runtime_t* runtime) {
    return runtime != NULL && runtime->magic == PXSYS_DESKTOP_RUNTIME_MAGIC &&
        runtime->product_failed != 0;
}

int pxsys_desktop_runtime_inspect_ui(void *context, char *output,
    size_t capacity, size_t *size) {
    pxsys_desktop_runtime_t *runtime = context;
    if (!runtime || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC) return PXA_STATUS_NOT_FOUND;
    for (simulator_instance_t *instance = runtime->instances; instance; instance = instance->next)
        if (instance->foreground && instance->product_runner)
            return pxsys_product_simulator_inspect_ui(instance->product_runner, output, capacity, size);
    return PXA_STATUS_NOT_FOUND;
}

int pxsys_desktop_runtime_runtime_info(void *context, char *output,
    size_t capacity, size_t *size) {
    pxsys_desktop_runtime_t *runtime = context;
    if (!runtime || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC) return PXA_STATUS_NOT_FOUND;
    for (simulator_instance_t *instance = runtime->instances; instance; instance = instance->next)
        if (instance->foreground && instance->product_runner)
            return pxsys_product_simulator_runtime_info(instance->product_runner, output, capacity, size);
    return PXA_STATUS_NOT_FOUND;
}

bool pxsys_desktop_runtime_volume_key(pxsys_desktop_runtime_t* runtime, uint32_t key) {
    if (runtime == NULL) return false;
    for (simulator_instance_t* instance = runtime->instances; instance; instance = instance->next)
        if (instance->foreground &&
            pxsys_product_simulator_volume_key(instance->product_runner, key)) return true;
    return false;
}

static lv_color_t color(uint32_t argb) {
    return lv_color_hex(argb & UINT32_C(0x00ffffff));
}

static void publish_window(simulator_instance_t* instance) {
    pxsys_window_snapshot_t snapshot;
    const pxa_window_configuration_t* config = &instance->window_configuration;
    pxsys_window_snapshot_init(&snapshot);
    if (instance->foreground && instance->window_configuration_set) {
        snapshot.edge_to_edge = config->edge_to_edge;
        snapshot.keep_screen_on = config->keep_screen_on;
        snapshot.status_bar_mode =
            (pxsys_window_bar_mode_t)config->status_bar_mode;
        snapshot.navigation_bar_mode =
            (pxsys_window_bar_mode_t)config->navigation_bar_mode;
        snapshot.status_bar_icons =
            (pxsys_window_icon_style_t)config->status_bar_icons;
        snapshot.navigation_bar_icons =
            (pxsys_window_icon_style_t)config->navigation_bar_icons;
        snapshot.status_bar_color = config->status_bar_color;
        snapshot.navigation_bar_color = config->navigation_bar_color;
    }
    (void)pxsys_window_service_update(
        pxsys_standard_system_window(instance->runtime->system), &snapshot);
}

static void product_window_changed(
    void* context, const pxa_window_configuration_t* configuration) {
    simulator_instance_t* instance = context;
    if (instance == NULL || configuration == NULL) return;
    instance->window_configuration = *configuration;
    instance->window_configuration_set = 1;
    pxsys_desktop_runtime_t* runtime = instance->runtime;
    if (!runtime->native_display_valid &&
        pxsys_display_service_get(pxsys_standard_system_display(runtime->system),
            &runtime->native_display) == PXSYS_STATUS_OK)
        runtime->native_display_valid = 1;
    uint8_t rotation;
    if (runtime->native_display_valid && pxa_display_resolve_rotation(
        runtime->native_display.width, runtime->native_display.height, 0,
        runtime->display_rotation, configuration->orientation_preference, 15, &rotation) &&
        rotation != runtime->display_rotation) {
        pxsys_display_profile_t profile;
        if (pxsys_display_profile_rotated(&runtime->native_display, rotation, &profile) == PXSYS_STATUS_OK) {
            runtime->display_rotation = rotation;
            (void)pxsys_display_service_update(pxsys_standard_system_display(runtime->system), &profile);
        }
    }
    if (instance->foreground) publish_window(instance);
}

static void product_control_bind(
    void* context, void (*set_focus)(void* runner, bool focused),
    void (*request_exit)(void* runner), void* runner) {
    simulator_instance_t* instance = context;
    if (instance == NULL) return;
    instance->set_product_focus = set_focus;
    instance->request_product_exit = request_exit;
    instance->product_runner = runner;
    if (set_focus != NULL) set_focus(runner, instance->foreground != 0);
}

static void style_instance(simulator_instance_t* instance) {
    const pxsys_theme_snapshot_t* theme = &instance->runtime->theme;
    if (instance->root == NULL) return;
    lv_obj_set_style_bg_color(
        instance->root, color(theme->colors[PXSYS_COLOR_BACKGROUND]), 0);
    lv_obj_set_style_bg_opa(instance->root, LV_OPA_COVER, 0);
    if (instance->title != NULL)
        lv_obj_set_style_text_color(
            instance->title, color(theme->colors[PXSYS_COLOR_TEXT_PRIMARY]), 0);
    if (instance->description != NULL)
        lv_obj_set_style_text_color(
            instance->description,
            color(theme->colors[PXSYS_COLOR_TEXT_SECONDARY]), 0);
    if (instance->status != NULL) {
        lv_obj_set_style_text_color(
            instance->status, color(theme->colors[PXSYS_COLOR_ON_ACCENT]), 0);
        lv_obj_set_style_bg_color(
            instance->status, color(theme->colors[PXSYS_COLOR_ACCENT]), 0);
        lv_obj_set_style_bg_opa(instance->status, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(instance->status, theme->base_radius_px, 0);
    }
}

static void update_locale(simulator_instance_t* instance) {
    char status[128];
    const pxsys_locale_snapshot_t* locale = &instance->runtime->locale;
    if (instance->status == NULL) return;
    (void)snprintf(status, sizeof(status),
                   "%s  |  %.*s  |  %lu KiB storage",
                   instance->runtime->fixture.permission_allowed
                       ? "permission: allow"
                       : "permission: deny",
                   (int)locale->tag_size, locale->tag,
                   (unsigned long)(instance->runtime->fixture.storage_bytes /
                                   1024u));
    lv_label_set_text(instance->status, status);
}

static int queue_installed_application(simulator_instance_t* instance) {
    const pxsys_desktop_runtime_fixture_t* fixture;
    struct stat metadata;
    if (instance == NULL || instance->app == NULL) return 0;
    fixture = &instance->runtime->fixture;
    if (fixture->installed_packages_root == NULL || fixture->publisher_key == NULL ||
        fixture->state_root == NULL ||
        instance->app->identity.app_id.size == 0 ||
        instance->app->identity.app_id.size > 120)
        return 0;
    if (snprintf(instance->product_package_path,
                 sizeof(instance->product_package_path), "%s/%.*s",
                 fixture->installed_packages_root,
                 (int)instance->app->identity.app_id.size,
                 instance->app->identity.app_id.data) >=
            (int)sizeof(instance->product_package_path) ||
        stat(instance->product_package_path, &metadata) != 0 ||
        !S_ISDIR(metadata.st_mode))
        return 0;
    instance->product_launch_pending = 1;
    return 1;
}

static void theme_changed(void* context,
                          const pxsys_theme_snapshot_t* theme) {
    pxsys_desktop_runtime_t* runtime = (pxsys_desktop_runtime_t*)context;
    simulator_instance_t* instance;
    if (runtime == NULL || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC)
        return;
    runtime->theme = *theme;
    for (instance = runtime->instances; instance != NULL;
         instance = instance->next)
        style_instance(instance);
}

static void locale_changed(void* context,
                           const pxsys_locale_snapshot_t* locale) {
    pxsys_desktop_runtime_t* runtime = (pxsys_desktop_runtime_t*)context;
    simulator_instance_t* instance;
    if (runtime == NULL || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC)
        return;
    runtime->locale = *locale;
    for (instance = runtime->instances; instance != NULL;
         instance = instance->next) {
        update_locale(instance);
        if (instance->product_runner != NULL &&
            !pxsys_product_simulator_update_locale(instance->product_runner, locale))
            fprintf(stderr, "PXA simulator: cannot deliver locale update\n");
    }
}

static pxsys_status_t backend_instantiate(
    void* context, const pxsys_app_descriptor_t* app, uint64_t instance_id,
    void** output) {
    pxsys_desktop_runtime_t* runtime = (pxsys_desktop_runtime_t*)context;
    simulator_instance_t* instance;
    pxsys_display_profile_t display;
    pxsys_surface_config_t config = {0};
    pxsys_status_t status;
    (void)instance_id;
    if (runtime == NULL || app == NULL || output == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    *output = NULL;
    instance = runtime->allocator.allocate(runtime->allocator.context,
                                            sizeof(*instance));
    if (instance == NULL) return PXSYS_STATUS_NO_MEMORY;
    memset(instance, 0, sizeof(*instance));
    instance->surface.slot = UINT32_MAX;
    instance->reference = pxsys_instance_ref_invalid();
    instance->runtime = runtime;
    instance->app = app;
    display.struct_size = sizeof(display);
    status = pxsys_display_service_get(
        pxsys_standard_system_display(runtime->system), &display);
    if (status != PXSYS_STATUS_OK) {
        fprintf(stderr, "PXA simulator: cannot read display status=%d\n",
                (int)status);
        runtime->allocator.release(runtime->allocator.context, instance);
        return status;
    }
    status = pxsys_display_content_rect(&display, &instance->content_rect);
    if (status != PXSYS_STATUS_OK) {
        fprintf(stderr, "PXA simulator: cannot resolve content rect status=%d\n",
                (int)status);
        runtime->allocator.release(runtime->allocator.context, instance);
        return status;
    }
    instance->display_width = display.width;
    instance->display_height = display.height;
    config.struct_size = sizeof(config);
    config.width = display.width;
    config.height = display.height;
    config.role = PXSYS_SURFACE_APPLICATION;
    status = pxsys_renderer_surface_create(
        pxsys_standard_system_renderer(runtime->system), &config,
        &instance->surface);
    if (status == PXSYS_STATUS_OK)
        status = pxsys_lvgl_renderer_surface_root(runtime->renderer,
                                                  instance->surface,
                                                  &instance->root);
    if (status != PXSYS_STATUS_OK) {
        fprintf(stderr, "PXA simulator: cannot create app surface status=%d\n",
                (int)status);
        if (instance->surface.slot != UINT32_MAX)
            (void)pxsys_renderer_surface_destroy(
                pxsys_standard_system_renderer(runtime->system),
                instance->surface);
        runtime->allocator.release(runtime->allocator.context, instance);
        return status;
    }
    instance->next = runtime->instances;
    runtime->instances = instance;
    *output = instance;
    return PXSYS_STATUS_OK;
}

static void backend_bound(void* context, void* opaque,
                          pxsys_instance_ref_t reference) {
    simulator_instance_t* instance = opaque;
    (void)context;
    if (instance != NULL) instance->reference = reference;
}

static pxsys_status_t backend_start(void* context, void* opaque,
                                    const pxsys_message_t* launch) {
    simulator_instance_t* instance = (simulator_instance_t*)opaque;
    lv_obj_t* content;
    (void)context;
    (void)launch;
    if (instance == NULL || instance->root == NULL) {
        fprintf(stderr, "PXA simulator: app instance has no LVGL root\n");
        return PXSYS_STATUS_BAD_STATE;
    }
    if (queue_installed_application(instance)) return PXSYS_STATUS_OK;
    content = lv_obj_create(instance->root);
    lv_obj_set_size(content,
                    (int32_t)(instance->content_rect.width * 9u / 10u),
                    LV_SIZE_CONTENT);
    lv_obj_set_pos(
        content,
        instance->content_rect.x +
            (int32_t)(instance->content_rect.width / 20u),
        instance->content_rect.y);
    lv_obj_set_layout(content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_row(content, 12, 0);
    instance->title = lv_label_create(content);
    lv_label_set_text_fmt(instance->title, "%.*s",
                          (int)instance->app->display_name.size,
                          instance->app->display_name.data);
    lv_label_set_long_mode(instance->title, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(instance->title, LV_PCT(100));
    lv_obj_set_style_text_align(instance->title, LV_TEXT_ALIGN_CENTER, 0);
    instance->description = lv_label_create(content);
    lv_label_set_text_fmt(instance->description, "%.*s",
                          (int)instance->app->description.size,
                          instance->app->description.data);
    lv_label_set_long_mode(instance->description, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(instance->description, LV_PCT(100));
    lv_obj_set_style_text_align(instance->description, LV_TEXT_ALIGN_CENTER, 0);
    instance->status = lv_label_create(content);
    lv_obj_set_width(instance->status, LV_PCT(100));
    lv_label_set_long_mode(instance->status, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(instance->status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_hor(instance->status, 12, 0);
    lv_obj_set_style_pad_ver(instance->status, 7, 0);
    update_locale(instance);
    style_instance(instance);
    lv_obj_update_layout(content);
    lv_obj_set_y(content,
                 instance->content_rect.y +
                     ((int32_t)instance->content_rect.height -
                      lv_obj_get_height(content)) /
                         2);
    return PXSYS_STATUS_OK;
}

static pxsys_status_t backend_foreground(void* context, void* opaque) {
    simulator_instance_t* instance = (simulator_instance_t*)opaque;
    pxsys_status_t status;
    (void)context;
    if (instance == NULL) return PXSYS_STATUS_BAD_STATE;
    status = pxsys_renderer_surface_set_visible(
        pxsys_standard_system_renderer(instance->runtime->system),
        instance->surface, 1);
    if (status == PXSYS_STATUS_OK) {
        instance->foreground = 1;
        if (instance->set_product_focus != NULL)
            instance->set_product_focus(instance->product_runner, true);
        publish_window(instance);
    }
    return status;
}

static pxsys_status_t backend_background(void* context, void* opaque) {
    simulator_instance_t* instance = (simulator_instance_t*)opaque;
    pxsys_status_t status;
    (void)context;
    if (instance == NULL) return PXSYS_STATUS_BAD_STATE;
    status = pxsys_renderer_surface_set_visible(
        pxsys_standard_system_renderer(instance->runtime->system),
        instance->surface, 0);
    if (instance->foreground) {
        instance->foreground = 0;
        if (instance->set_product_focus != NULL)
            instance->set_product_focus(instance->product_runner, false);
        publish_window(instance);
    }
    return status;
}

static pxsys_status_t backend_deliver(void* context, void* opaque,
                                      const pxsys_message_t* message) {
    (void)context;
    (void)message;
    return opaque == NULL ? PXSYS_STATUS_BAD_STATE : PXSYS_STATUS_OK;
}

static pxsys_back_result_t backend_back(void* context, void* opaque) {
    simulator_instance_t* instance = opaque;
    (void)context;
    if (instance != NULL &&
        pxsys_product_simulator_request_back(instance->product_runner))
        return PXSYS_BACK_HANDLED;
    return PXSYS_BACK_UNHANDLED;
}

void pxsys_desktop_runtime_request_exit(pxsys_desktop_runtime_t* runtime) {
    simulator_instance_t* instance;
    if (runtime == NULL || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC) return;
    for (instance = runtime->instances; instance != NULL; instance = instance->next) {
        if (instance->request_product_exit != NULL)
            instance->request_product_exit(instance->product_runner);
    }
}

static void backend_stop(void* context, void* opaque,
                         pxsys_stop_reason_t reason) {
    (void)reason;
    (void)backend_background(context, opaque);
}

static pxsys_status_t backend_request_stop(
    void* context, void* opaque, pxsys_stop_reason_t reason) {
    simulator_instance_t* instance = opaque;
    (void)context;
    if (instance == NULL) return PXSYS_STATUS_BAD_STATE;
    if (instance->request_product_exit == NULL) {
        backend_stop(context, opaque, reason);
        return PXSYS_STATUS_OK;
    }
    instance->stop_reason = reason;
    instance->request_product_exit(instance->product_runner);
    return PXSYS_STATUS_PENDING;
}

bool pxsys_desktop_runtime_poll(pxsys_desktop_runtime_t* runtime) {
    simulator_instance_t* instance;
    if (runtime == NULL || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC)
        return false;
    for (instance = runtime->instances; instance != NULL;
         instance = instance->next) {
        if (instance->product_launch_pending) {
            const pxsys_desktop_runtime_fixture_t* fixture =
                &instance->runtime->fixture;
            pxsys_display_profile_t display = {0};
            pxsys_reference_layout_t layout;
            pxsys_insets_t bars = {0};
            int status;
            instance->product_launch_pending = 0;
            display.struct_size = sizeof(display);
            if (pxsys_display_service_get(
                    pxsys_standard_system_display(runtime->system),
                    &display) != PXSYS_STATUS_OK) {
                instance->product_completed = 1;
                runtime->product_failed = 1;
                continue;
            }
            if (pxsys_reference_layout_compute(&display, &layout) ==
                PXSYS_STATUS_OK) {
                bars.top = (uint16_t)(layout.status_bar.y + layout.status_bar.height);
                if (fixture->navigation_gestures) {
                    bars.left = (uint16_t)pxsys_reference_layout_back_gesture_inset(
                        &layout, pxsys_reference_layout_back_gesture_width());
                    if (fixture->navigation_bar_enabled)
                        bars.bottom = (uint16_t)
                            pxsys_reference_layout_gesture_strip_height(
                                layout.size_class);
                } else if (fixture->navigation_bar_enabled) {
                    bars.bottom = (uint16_t)
                        (display.height - layout.navigation_bar.y);
                }
            }
            char ime_path[1024] = "", selected[131], setting[1536];
            if (fixture->state_root && fixture->installed_packages_root &&
                snprintf(setting,sizeof(setting),"%s/input-method",fixture->state_root)>0 &&
                pxa_posix_ime_selection_read(setting,selected,sizeof(selected)) == PXA_STATUS_OK && *selected)
                (void)pxa_posix_ime_registry_resolve(fixture->installed_packages_root,selected,ime_path,sizeof(ime_path));
            status = pxsys_product_simulator_run_embedded(
                instance->product_package_path, fixture->publisher_key,
                fixture->state_root, runtime->locale.tag,
                instance->display_width,
                instance->display_height, lv_display_get_default(), instance->root,
                fixture->pump, fixture->pump_context,
                product_window_changed, instance, product_control_bind,
                &display, &bars, &runtime->theme, &fixture->dialog_fonts, ime_path, fixture->bluetooth);
            if (status != 0) runtime->product_failed = 1;
            /* SDL window close destroys the display while the embedded
             * Guest loop is running. The outer loop owns process shutdown;
             * avoid stop notifications touching its deleted UI objects. */
            if (lv_display_get_default() == NULL) return true;
            if (status != 0)
                fprintf(stderr, "PXA simulator: product exited status=%d\n",
                        status);
            instance->product_completed = 1;
        }
        if (!instance->product_completed) continue;
        instance->product_completed = 0;
        (void)pxsys_task_manager_report_stopped(
            pxsys_standard_system_tasks(runtime->system), instance->reference,
            instance->stop_reason);
        return true;
    }
    return false;
}

static void backend_destroy(void* context, void* opaque) {
    pxsys_desktop_runtime_t* runtime = (pxsys_desktop_runtime_t*)context;
    simulator_instance_t* instance = (simulator_instance_t*)opaque;
    simulator_instance_t** cursor;
    if (runtime == NULL || instance == NULL) return;
    if (instance->foreground) {
        instance->foreground = 0;
        publish_window(instance);
    }
    cursor = &runtime->instances;
    while (*cursor != NULL && *cursor != instance) cursor = &(*cursor)->next;
    if (*cursor == instance) *cursor = instance->next;
    (void)pxsys_renderer_surface_destroy(
        pxsys_standard_system_renderer(runtime->system), instance->surface);
    runtime->allocator.release(runtime->allocator.context, instance);
}

pxsys_status_t pxsys_desktop_runtime_create(
    pxsys_standard_system_t* system, pxsys_lvgl_renderer_t* renderer,
    const pxsys_desktop_runtime_fixture_t* fixture,
    pxsys_allocator_t allocator, pxsys_desktop_runtime_t** output) {
    pxsys_desktop_runtime_t* runtime;
    pxsys_pxa_runtime_config_t config = {0};
    if (system == NULL || renderer == NULL || fixture == NULL || output == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    *output = NULL;
    runtime = allocator.allocate(allocator.context, sizeof(*runtime));
    if (runtime == NULL) return PXSYS_STATUS_NO_MEMORY;
    memset(runtime, 0, sizeof(*runtime));
    runtime->magic = PXSYS_DESKTOP_RUNTIME_MAGIC;
    runtime->system = system;
    runtime->renderer = renderer;
    runtime->allocator = allocator;
    runtime->fixture = *fixture;
    (void)pxsys_theme_service_get(pxsys_standard_system_theme(system),
                                  &runtime->theme);
    (void)pxsys_locale_service_get(pxsys_standard_system_locale(system),
                                   &runtime->locale);
    config.struct_size = sizeof(config);
    config.runtime_id = pxsys_string_from_cstr(PXSYS_DESKTOP_RUNTIME_ID);
    config.version = (pxsys_version_t){0, 1};
    config.allocator = allocator;
    config.backend.struct_size = sizeof(config.backend);
    config.backend.context = runtime;
    config.backend.instantiate = backend_instantiate;
    config.backend.bound = backend_bound;
    config.backend.start = backend_start;
    config.backend.foreground = backend_foreground;
    config.backend.background = backend_background;
    config.backend.deliver = backend_deliver;
    config.backend.back = backend_back;
    config.backend.stop = backend_stop;
    config.backend.request_stop = backend_request_stop;
    config.backend.destroy = backend_destroy;
    if (pxsys_pxa_runtime_create(&config, &runtime->pxa) != PXSYS_STATUS_OK) {
        allocator.release(allocator.context, runtime);
        return PXSYS_STATUS_INTERNAL;
    }
    if (pxsys_theme_service_subscribe(pxsys_standard_system_theme(system),
                                      runtime, theme_changed) != PXSYS_STATUS_OK) {
        (void)pxsys_pxa_runtime_destroy(runtime->pxa);
        allocator.release(allocator.context, runtime);
        return PXSYS_STATUS_INTERNAL;
    }
    if (pxsys_locale_service_subscribe(pxsys_standard_system_locale(system),
                                       runtime, locale_changed) != PXSYS_STATUS_OK) {
        (void)pxsys_theme_service_unsubscribe(
            pxsys_standard_system_theme(system), runtime, theme_changed);
        (void)pxsys_pxa_runtime_destroy(runtime->pxa);
        allocator.release(allocator.context, runtime);
        return PXSYS_STATUS_INTERNAL;
    }
    *output = runtime;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_desktop_runtime_provider(
    pxsys_desktop_runtime_t* runtime, pxsys_runtime_provider_t* output) {
    return runtime == NULL || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC
               ? PXSYS_STATUS_INVALID_ARGUMENT
               : pxsys_pxa_runtime_provider(runtime->pxa, output);
}

pxsys_status_t pxsys_desktop_runtime_destroy(pxsys_desktop_runtime_t* runtime) {
    pxsys_allocator_t allocator;
    if (runtime == NULL || runtime->magic != PXSYS_DESKTOP_RUNTIME_MAGIC)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (runtime->instances != NULL) return PXSYS_STATUS_BUSY;
    (void)pxsys_theme_service_unsubscribe(
        pxsys_standard_system_theme(runtime->system), runtime, theme_changed);
    (void)pxsys_locale_service_unsubscribe(
        pxsys_standard_system_locale(runtime->system), runtime, locale_changed);
    if (pxsys_pxa_runtime_destroy(runtime->pxa) != PXSYS_STATUS_OK)
        return PXSYS_STATUS_BUSY;
    allocator = runtime->allocator;
    runtime->magic = 0;
    allocator.release(allocator.context, runtime);
    return PXSYS_STATUS_OK;
}

void pxsys_desktop_runtime_update_input_method(pxsys_desktop_runtime_t *runtime,const char *directory) {
    if (!runtime) return;
    for (simulator_instance_t *i=runtime->instances;i;i=i->next)
        if (i->product_runner) (void)pxsys_product_simulator_update_input_method(i->product_runner,directory);
}

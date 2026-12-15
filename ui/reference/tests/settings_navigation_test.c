/* Real LVGL trees and task callbacks: bookmarks must outlive only the tree. */
#undef NDEBUG
#include "../lvgl/src/reference_lvgl.c"
#include "pxsys/intent_wire.h"
#include <assert.h>

#define TEST_ITEMS 18u
#define TEST_APP_ITEMS 80u

typedef struct {
    pxsys_standard_system_t* system;
    pxsys_reference_lvgl_t* ui;
    lv_indev_t* device;
    lv_group_t* group;
    unsigned order[TEST_APP_ITEMS];
    size_t app_count;
    unsigned app_list_calls;
    unsigned data_scan_starts;
    unsigned data_scan_closes;
    unsigned settings_bt_toggles;
    unsigned retired_trees;
    unsigned loaded_icons;
    unsigned released_icons;
    const char* wifi_joining;
    pxsys_reference_wifi_failure_t wifi_failure;
    unsigned wifi_opens;
    unsigned wifi_scans;
    unsigned wifi_saved_joins;
    unsigned wifi_password_joins;
    unsigned network_changes;
    unsigned toggle_changes;
    unsigned screenshot_starts;
    pxsys_status_t screenshot_status;
    bool wifi_test_switch;
    bool wifi_reject_join;
    const char* wifi_ssid;
} fixture_t;

static pxsys_status_t record_network_change(void* context, pxsys_network_type_t network,
                                            uint8_t enabled) {
    (void)network;
    (void)enabled;
    ++((fixture_t*)context)->network_changes;
    return PXSYS_STATUS_OK;
}

static pxsys_status_t record_toggle_change(void* context, pxsys_toggle_control_t control,
                                           uint8_t enabled) {
    (void)enabled;
    fixture_t* f = context;
    ++f->toggle_changes;
    if (control == PXSYS_TOGGLE_BLUETOOTH) ++f->settings_bt_toggles;
    return PXSYS_STATUS_OK;
}

static pxsys_status_t screenshot_start_test(void* context, uint16_t width, uint16_t height) {
    fixture_t* f = context;
    assert(width == f->ui->display.width && height == f->ui->display.height);
    assert(!f->ui->notification_shade_open && f->ui->notification_progress == 0);
    ++f->screenshot_starts;
    f->screenshot_status = PXSYS_STATUS_PENDING;
    return PXSYS_STATUS_PENDING;
}

static pxsys_status_t screenshot_result_test(void* context) {
    return ((fixture_t*)context)->screenshot_status;
}

static void child_deleted(lv_event_t* event) {
    fixture_t* f = lv_event_get_user_data(event);
    if (lv_event_get_target(event) == f->ui->root) ++f->retired_trees;
}

static void* allocate(void* context, size_t bytes) {
    (void)context;
    return malloc(bytes);
}
static void release(void* context, void* memory) {
    (void)context;
    free(memory);
}
static void flush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels) {
    (void)area; (void)pixels;
    lv_display_flush_ready(display);
}
static void read_device(lv_indev_t* device, lv_indev_data_t* data) {
    (void)device;
    data->state = LV_INDEV_STATE_RELEASED;
}
static void settle(pxsys_reference_lvgl_t* ui) {
    lv_tick_inc(400);
    (void)lv_timer_handler();
    if (ui->content != NULL) lv_obj_update_layout(ui->content);
}
static size_t apps(void* context, pxsys_reference_managed_app_t* output,
                   size_t capacity, pxsys_reference_app_filter_t filter) {
    fixture_t* f = context;
    (void)filter;
    if (output == NULL) return f->app_count;
    ++f->app_list_calls;
    size_t count = f->app_count < capacity ? f->app_count : capacity;
    for (size_t i = 0; i < count; ++i) {
        memset(&output[i], 0, sizeof(output[i]));
        snprintf(output[i].identity, sizeof(output[i].identity), "test.app-%02u", f->order[i]);
        /* Deliberately duplicate labels: focus must follow identity. */
        snprintf(output[i].name, sizeof(output[i].name), "Shared app title");
        snprintf(output[i].version, sizeof(output[i].version), "1.0");
        output[i].installed = output[i].enabled = 1;
    }
    return count;
}
static bool app_action(void* context, const char* identity,
                       pxsys_reference_app_action_t action) {
    (void)context; (void)identity; (void)action;
    return true;
}
static size_t files(void* context, const char* path,
                    pxsys_reference_file_entry_t* output, size_t capacity) {
    (void)context;
    size_t count = capacity < TEST_ITEMS ? capacity : TEST_ITEMS;
    for (size_t i = 0; i < count; ++i) {
        memset(&output[i], 0, sizeof(output[i]));
        snprintf(output[i].name, sizeof(output[i].name), "item-%02u", (unsigned)i);
        snprintf(output[i].path, sizeof(output[i].path), "%s/item-%02u", path, (unsigned)i);
        output[i].is_directory = 1;
    }
    return count;
}

static size_t mixed_files(void* context, const char* path,
                          pxsys_reference_file_entry_t* output, size_t capacity) {
    (void)context;
    (void)path;
    for (size_t i = 0; i < capacity; ++i) {
        memset(&output[i], 0, sizeof(output[i]));
        snprintf(output[i].name, sizeof(output[i].name), "item-%02u", (unsigned)i);
        snprintf(output[i].path, sizeof(output[i].path), "/item-%02u", (unsigned)i);
        output[i].is_directory = i % 2u == 0u;
        output[i].size = i * 1024u;
    }
    return capacity;
}
static bool file_action(void* context, const char* path, const char* destination,
                        pxsys_reference_file_action_t action) {
    (void)context; (void)path; (void)destination; (void)action;
    return true;
}
static size_t mounted_files(void* context, const char* path,
                            pxsys_reference_file_entry_t* output, size_t capacity) {
    (void)context;
    if (capacity == 0) return 0;
    memset(output, 0, sizeof(*output));
    if (strcmp(path, "/sdcard") == 0) {
        strcpy(output[0].name, "photo.jpg");
        strcpy(output[0].path, "/sdcard/photo.jpg");
        return 1;
    }
    if (*path != '\0') return PXSYS_REFERENCE_FILE_LIST_ERROR;
    assert(capacity >= 2);
    strcpy(output[0].name, "Documents");
    strcpy(output[0].path, "/Documents");
    output[0].is_directory = 1;
    memset(&output[1], 0, sizeof(output[1]));
    strcpy(output[1].name, "SD card");
    strcpy(output[1].path, "/sdcard");
    output[1].is_directory = output[1].is_mount = 1;
    return 2;
}
static void device_info(void* context,
    char values[PXSYS_REFERENCE_DEVICE_FIELD_COUNT][PXSYS_REFERENCE_DEVICE_VALUE_MAX]) {
    (void)context;
    strcpy(values[PXSYS_REFERENCE_DEVICE_SYSTEM_VERSION], "0.12.0");
    strcpy(values[PXSYS_REFERENCE_DEVICE_MODEL], "Test board");
    strcpy(values[PXSYS_REFERENCE_DEVICE_PROCESSOR], "Test processor");
    strcpy(values[PXSYS_REFERENCE_DEVICE_DISPLAY], "320 × 240 · 160 dpi");
    strcpy(values[PXSYS_REFERENCE_DEVICE_MEMORY], "320 KiB SRAM");
    strcpy(values[PXSYS_REFERENCE_DEVICE_STORAGE], "1.5 / 4.0 MiB");
    strcpy(values[PXSYS_REFERENCE_DEVICE_FIRMWARE_VERSION], "test-2026");
}
static bool wifi_pxadb_enabled;
static bool performance_get(void* context, pxsys_reference_performance_option_t option) {
    (void)context;
    return option == PXSYS_REFERENCE_PXADB ||
           (option == PXSYS_REFERENCE_PXADB_LAN && wifi_pxadb_enabled);
}
static bool performance_set(void* context, pxsys_reference_performance_option_t option,
                            bool enabled) {
    (void)context;
    if (option == PXSYS_REFERENCE_PXADB_LAN) wifi_pxadb_enabled = enabled;
    return true;
}
static bool wifi_pxadb_endpoint(char* address, size_t address_size, char* pairing, size_t pairing_size) {
    if (!wifi_pxadb_enabled) return false;
    snprintf(address, address_size, "192.0.2.10:47012");
    snprintf(pairing, pairing_size, "012345");
    return true;
}
static void methods(void* context, pxsys_reference_input_method_emit_fn emit, void* output) {
    (void)context;
    emit(output, "", pxsys_string_from_cstr("System keyboard"), true);
}
static size_t wifi_scan(void* context, pxsys_reference_wifi_network_t* output, size_t capacity) {
    fixture_t* f = context;
    if (!f->wifi_test_switch) return 0;
    assert(capacity >= 2);
    output[0] = (pxsys_reference_wifi_network_t){.ssid = "Saved secure", .rssi = -51, .secured = 1};
    output[1] = (pxsys_reference_wifi_network_t){.ssid = "New secure", .rssi = -65, .secured = 1};
    return 2;
}
static bool wifi_join_target(void* context, char* target, size_t capacity) {
    const fixture_t* f = context;
    snprintf(target, capacity, "%s", f->wifi_joining ? f->wifi_joining : "");
    return true;
}
static bool wifi_join_status(void* context, char* target, size_t capacity, pxsys_reference_wifi_failure_t* failure) {
    *failure = ((fixture_t*)context)->wifi_failure;
    return wifi_join_target(context, target, capacity);
}
static void wifi_scan_open(void* context) {
    ++((fixture_t*)context)->wifi_opens;
}
static bool wifi_details(void* context, const char* ssid, pxsys_reference_wifi_details_t* out) {
    (void)context;
    *out = (pxsys_reference_wifi_details_t){
        .channel = ssid ? 6 : 36, .rssi = -51, .security = "WPA2-Personal",
        .bssid = {2, 0, 0, 0, 0, 1}
    };
    if (!ssid) snprintf(out->ipv4, sizeof(out->ipv4), "192.0.2.2");
    snprintf(out->ssid, sizeof(out->ssid), "%s", ssid ? ssid : "Studio LAN");
    return true;
}
static void wifi_scan_start(void* context) {
    fixture_t* f = context;
    ++f->wifi_scans;
}
static bool wifi_connect(void* context, const char* ssid, const char* password) {
    fixture_t* f = context;
    if (f->wifi_test_switch) {
        assert(!strcmp(ssid, "New secure") && !strcmp(password, "new-password"));
        ++f->wifi_password_joins;
    }
    return true;
}
static bool wifi_current(void* context, char* ssid, size_t capacity) {
    const fixture_t* f = context;
    snprintf(ssid, capacity, "%s", f->wifi_ssid == NULL ? "Studio LAN" : f->wifi_ssid);
    return true;
}
static size_t wifi_saved_list(void* context, pxsys_reference_wifi_saved_t* output, size_t capacity) {
    const fixture_t* f = context;
    if (!f->wifi_test_switch || capacity == 0) return 0;
    output[0] = (pxsys_reference_wifi_saved_t){.ssid = "Saved secure"};
    return 1;
}
static bool wifi_connect_saved(void* context, const char* ssid) {
    fixture_t* f = context;
    assert(f->wifi_test_switch && !strcmp(ssid, "Saved secure"));
    ++f->wifi_saved_joins;
    return !f->wifi_reject_join;
}
/* Locate controls by their real action, independently of display language. */
static lv_obj_t* control(lv_obj_t* root, lv_event_cb_t callback, const char* identity) {
    if (root == NULL) return NULL;
    for (uint32_t i = 0; i < lv_obj_get_event_count(root); ++i) {
        lv_event_dsc_t* event = lv_obj_get_event_dsc(root, i);
        if (lv_event_dsc_get_cb(event) != callback) continue;
        if (callback == settings_action_clicked && identity != NULL) {
            settings_action_t* action = lv_event_dsc_get_user_data(event);
            if (strcmp(action->role, identity) != 0) continue;
        }
        return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        lv_obj_t* found = control(lv_obj_get_child(root, i), callback, identity);
        if (found != NULL) return found;
    }
    return NULL;
}
static lv_obj_t* app_row(pxsys_reference_lvgl_t* ui, lv_obj_t* root, const char* identity) {
    if (root == NULL) return NULL;
    if (control(root, app_row_clicked, NULL) == root) {
        size_t index = (size_t)(uintptr_t)lv_obj_get_user_data(root);
        if (index < ui->managed_app_count && !strcmp(ui->managed_apps[index].identity, identity))
            return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        lv_obj_t* found = app_row(ui, lv_obj_get_child(root, i), identity);
        if (found != NULL) return found;
    }
    return NULL;
}
static void click(lv_obj_t* object) {
    assert(object != NULL);
    lv_obj_send_event(object, LV_EVENT_CLICKED, NULL);
}
static lv_obj_t* performance_toggle(lv_obj_t* root, const performance_control_t* control) {
    for (uint32_t i = 0; i < lv_obj_get_event_count(root); ++i) {
        lv_event_dsc_t* event = lv_obj_get_event_dsc(root, i);
        if (lv_event_dsc_get_cb(event) == performance_switch_changed &&
            lv_event_dsc_get_user_data(event) == control) return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        lv_obj_t* found = performance_toggle(lv_obj_get_child(root, i), control);
        if (found != NULL) return found;
    }
    return NULL;
}
static lv_obj_t* header_back(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* button = control(navigation_page_root(ui), back_clicked, NULL);
    assert(button != NULL && lv_obj_is_clickable(button));
    assert(lv_obj_get_parent(button) == lv_obj_get_parent(ui->title));
    assert(lv_obj_get_child_count(button) == 0);
    assert(control(button, pxa_lvgl_page_header_draw_back, NULL) == button);
    return button;
}
static int32_t scroll_to(fixture_t* f, lv_obj_t* focused, int32_t y) {
    if (f->group != NULL && focused != NULL) {
        lv_group_add_obj(f->group, focused);
        lv_group_focus_obj(focused);
    }
    settle(f->ui);
    lv_obj_scroll_to_y(f->ui->content, y, LV_ANIM_OFF);
    return lv_obj_get_scroll_y(f->ui->content);
}
static void create(fixture_t* f, lv_display_t* display, bool animations, lv_indev_type_t type) {
    memset(f, 0, sizeof(*f));
    f->app_count = TEST_ITEMS;
    for (unsigned i = 0; i < TEST_ITEMS; ++i) f->order[i] = i;
    lv_group_set_default(NULL);
    f->device = lv_indev_create();
    lv_indev_set_display(f->device, display);
    lv_indev_set_type(f->device, type);
    lv_indev_set_read_cb(f->device, read_device);
    if (type != LV_INDEV_TYPE_POINTER) {
        f->group = lv_group_create();
        lv_indev_set_group(f->device, f->group);
    }
    pxsys_standard_system_config_t system_config;
    pxsys_standard_system_config_init(&system_config);
    system_config.allocator.allocate = allocate;
    system_config.allocator.release = release;
    pxsys_display_profile_init(&system_config.initial_display,
        lv_display_get_horizontal_resolution(display), lv_display_get_vertical_resolution(display));
    system_config.initial_system_status.wifi_supported = 1;
    system_config.initial_system_status.wifi_enabled = 1;
    system_config.initial_system_status.volume_supported = 1;
    system_config.initial_system_status.brightness_supported = 1;
    system_config.network_control_context = f;
    system_config.set_network_enabled = record_network_change;
    system_config.control_context = f;
    system_config.set_toggle = record_toggle_change;
    assert(pxsys_standard_system_create(&system_config, &f->system) == PXSYS_STATUS_OK);
    pxsys_reference_lvgl_config_t config;
    pxsys_reference_lvgl_config_init(&config);
    config.system = f->system;
    config.allocator = system_config.allocator;
    config.parent = lv_display_get_layer_top(display);
    config.app_manager_context = f;
    config.app_list = apps; config.app_action = app_action;
    config.file_list = files; config.file_action = file_action;
    config.device_info = device_info; config.input_method_list = methods;
    config.performance_get = performance_get;
    config.performance_set = performance_set;
    config.pxadb_lan_endpoint = wifi_pxadb_endpoint;
    config.wifi_context = f;
    config.wifi_scan = wifi_scan; config.wifi_connect = wifi_connect;
    config.wifi_current = wifi_current;
    config.wifi_saved_list = wifi_saved_list;
    config.wifi_connect_saved = wifi_connect_saved;
    config.screenshot_context = f;
    config.screenshot_start = screenshot_start_test;
    config.screenshot_result = screenshot_result_test;
    assert(pxsys_reference_lvgl_create(&config, &f->ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_set_animations_enabled(f->ui, animations) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_start(f->ui) == PXSYS_STATUS_OK);
    assert(f->ui->active_page == REFERENCE_PAGE_HOME && f->ui->title == NULL);
    assert(control(f->ui->content, back_clicked, NULL) == NULL);
    assert(open_role(f->ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    assert(control(f->ui->content, back_clicked, NULL) == NULL);
    lv_obj_add_event_cb(f->ui->root, child_deleted, LV_EVENT_CHILD_DELETED, f);
}
static void destroy(fixture_t* f) {
    lv_indev_delete(f->device);
    if (f->group != NULL) lv_group_delete(f->group);
    assert(pxsys_task_manager_finish_all(pxsys_standard_system_tasks(f->system),
        PXSYS_STOP_SHUTDOWN) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_destroy(f->ui) == PXSYS_STATUS_OK);
    assert(pxsys_standard_system_destroy(f->system) == PXSYS_STATUS_OK);
}
static void check_screenshot(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    const unsigned before = f->screenshot_starts;
    build_notification_shade(ui, 256);
    lv_obj_t* button = control(ui->notification_content, shade_screenshot_clicked, NULL);
    assert(button != NULL);
    assert(lv_obj_get_parent(button) == ui->notification_content);
    assert(control(button, shade_screenshot_draw, NULL) != NULL);
    click(button);
    assert(!ui->notification_shade_open && ui->screenshot_waiting_for_frame);
    assert(f->screenshot_starts == before);
    assert(pxsys_reference_lvgl_take_screenshot(ui) == PXSYS_STATUS_BUSY);
    lv_refr_now(lv_obj_get_display(ui->root));
    assert(f->screenshot_starts == before + 1 && !ui->screenshot_waiting_for_frame);
    assert(ui->screenshot_timer != NULL);
    f->screenshot_status = PXSYS_STATUS_OK;
    screenshot_poll(ui->screenshot_timer);
    assert(ui->screenshot_timer == NULL && ui->toast_tone == PXSYS_TOAST_SUCCESS);
    toast_hide(ui->toast_timer);

    assert(pxsys_reference_lvgl_take_screenshot(ui) == PXSYS_STATUS_PENDING);
    assert(f->screenshot_starts == before + 2);
    f->screenshot_status = PXSYS_STATUS_NO_MEMORY;
    screenshot_poll(ui->screenshot_timer);
    assert(ui->screenshot_timer == NULL && ui->toast_tone == PXSYS_TOAST_ERROR);
    toast_hide(ui->toast_timer);
    assert(pxsys_reference_lvgl_set_locked(ui, true) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_take_screenshot(ui) == PXSYS_STATUS_DENIED);
    assert(f->screenshot_starts == before + 2);
    assert(pxsys_reference_lvgl_set_locked(ui, false) == PXSYS_STATUS_OK);
}

static void check_toast(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    pxsys_toast_service_t* service = pxsys_standard_system_toasts(f->system);
    pxsys_toast_message_t message;
    pxsys_toast_message_init(&message, pxsys_string_from_cstr("Saved"));
    message.tone = PXSYS_TOAST_SUCCESS;
    assert(pxsys_toast_service_post(service, &message) == PXSYS_STATUS_OK);
    lv_obj_t* label = ui->toast;
    lv_timer_t* timer = ui->toast_timer;
    assert(label != NULL && timer != NULL && ui->toast_visible);
    assert(!strcmp(lv_label_get_text(label), LV_SYMBOL_OK "  Saved"));
    if (pxsys_reference_lvgl_animations_enabled(ui)) {
        assert(lv_obj_get_style_opa(label, 0) < LV_OPA_COVER);
        assert(lv_obj_get_style_translate_y(label, 0) > 0);
        lv_tick_inc(180);
        lv_anim_refr_now();
        assert(lv_obj_get_style_opa(label, 0) == LV_OPA_COVER);
        assert(lv_obj_get_style_translate_y(label, 0) == 0);
        toast_hide(timer);
        lv_tick_inc(80);
        lv_anim_refr_now();
        const lv_opa_t fading = lv_obj_get_style_opa(label, 0);
        const int32_t offset = lv_obj_get_style_translate_y(label, 0);
        assert(fading > LV_OPA_TRANSP && fading < LV_OPA_COVER && offset > 0);
        message.message = pxsys_string_from_cstr("Saved again");
        assert(pxsys_toast_service_post(service, &message) == PXSYS_STATUS_OK);
        assert(!strcmp(lv_label_get_text(label), LV_SYMBOL_OK "  Saved again"));
        assert(lv_obj_get_style_opa(label, 0) == fading);
        assert(lv_obj_get_style_translate_y(label, 0) == offset);
        assert(ui->toast == label && ui->toast_timer == timer && !lv_timer_get_paused(timer));
        lv_anim_t* reversal = lv_anim_get(&ui->toast_motion.timeline, NULL);
        assert(reversal != NULL && reversal->duration > 0 && reversal->duration < 150);
        assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
        assert(lv_obj_get_style_opa(label, 0) == LV_OPA_COVER);
        assert(lv_obj_get_style_translate_y(label, 0) == 0);
        toast_hide(timer);
        assert(lv_obj_is_hidden(label) && lv_timer_get_paused(timer));
        assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);
        return;
    }
    toast_hide(timer);
    assert(lv_obj_is_hidden(label) && lv_timer_get_paused(timer));
    assert(pxsys_toast_service_post(service, &message) == PXSYS_STATUS_OK);
    assert(ui->toast == label && ui->toast_timer == timer);
    assert(!lv_obj_is_hidden(label) && !lv_timer_get_paused(timer));
    toast_hide(timer);
}

static void count_shade_deleted(lv_event_t* event) {
    ++*(unsigned*)lv_event_get_user_data(event);
}

static void check_shade_updates(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    const pxsys_system_status_snapshot_t saved = ui->system_status;
    pxsys_system_status_snapshot_t status = saved;
    status.wifi_supported = status.wifi_enabled = 1;
    status.bluetooth_supported = 1;
    status.bluetooth_enabled = 0;
    system_status_changed(ui, &status);
    build_notification_shade(ui, 256);
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    assert(ui->notification_native_page);
    lv_area_t mid, open, back;
    notification_shade_progress_set(ui, 180);
    lv_obj_get_coords(ui->notification_panel, &mid);
    notification_shade_progress_set(ui, 256);
    lv_obj_get_coords(ui->notification_panel, &open);
    notification_shade_progress_set(ui, 180);
    lv_obj_get_coords(ui->notification_panel, &back);
    assert(mid.y1 == open.y1 && lv_area_is_equal(&mid, &back));
    notification_shade_progress_set(ui, 256);
    lv_obj_t* shade = ui->notification_shade;
    lv_obj_t* volume = ui->notification_volume;
    lv_obj_t* bluetooth = ui->shade_toggles[0].button;
    assert(bluetooth != NULL && !lv_obj_has_state(bluetooth, LV_STATE_CHECKED));
    assert(ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_LIGHT);
    lv_obj_t* icon = ui->shade_toggles[0].icon;
    assert(lv_color_eq(lv_obj_get_style_text_color(icon, 0), color_token(ui, PXSYS_COLOR_TEXT_SECONDARY)));
    assert(lv_obj_get_style_bg_opa(icon, 0) == LV_OPA_TRANSP);
    unsigned deleted = 0;
    lv_obj_add_event_cb(shade, count_shade_deleted, LV_EVENT_DELETE, &deleted);
    status.wifi_enabled = 0;
    status.bluetooth_enabled = 1;
    system_status_changed(ui, &status);
    assert(deleted == 0 && ui->notification_shade == shade && ui->notification_volume == volume);
    assert(ui->shade_toggles[0].button == bluetooth && lv_obj_has_state(bluetooth, LV_STATE_CHECKED));
    assert(lv_color_eq(lv_obj_get_style_text_color(icon, 0), color_token(ui, PXSYS_COLOR_ON_PRIMARY_CONTAINER)));
#if PXSYS_REFERENCE_UI_WIFI
    assert(!lv_obj_has_state(ui->shade_radios[0].button, LV_STATE_CHECKED));
    assert(lv_color_eq(lv_obj_get_style_text_color(ui->shade_radios[0].icon, 0),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY)));
    assert(strcmp(lv_label_get_text(ui->shade_radios[0].detail), "Off") == 0);
    assert(!lv_obj_has_state(ui->settings_network_rows[0].toggle, LV_STATE_CHECKED));
#endif
    assert(ui->status_settings_pending == 0);
    close_notification_shade(ui);
    status_refresh_poll(ui->status_refresh_timer);
    assert(ui->status_settings_pending == 0);
    if (deleted == 0) lv_obj_remove_event_cb_with_user_data(shade, count_shade_deleted, &deleted);
    system_status_changed(ui, &saved);
}

static void check_volume_osd_motion(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    volume_osd_show(ui, 30);
    lv_obj_t* osd = ui->volume_osd;
    lv_timer_t* timer = ui->volume_osd_timer;
    assert(osd != NULL && timer != NULL && ui->volume_osd_visible);
    assert(lv_obj_get_style_translate_y(osd, 0) < 0);
    lv_tick_inc(45);
    lv_anim_refr_now();
    const lv_opa_t entering = lv_obj_get_style_opa(osd, 0);
    assert(entering > LV_OPA_30 && entering < LV_OPA_COVER);
    volume_osd_show(ui, 70);
    assert(lv_bar_get_value(ui->volume_osd_bar) == 70);
    assert(ui->volume_osd == osd && ui->volume_osd_timer == timer);
    assert(lv_obj_get_style_opa(osd, 0) == entering);
    lv_tick_inc(115);
    lv_anim_refr_now();
    assert(lv_obj_get_style_opa(osd, 0) == LV_OPA_COVER);
    volume_osd_hide(timer);
    lv_tick_inc(80);
    lv_anim_refr_now();
    const lv_opa_t fading = lv_obj_get_style_opa(osd, 0);
    assert(fading > LV_OPA_TRANSP && fading < LV_OPA_COVER);
    volume_osd_show(ui, 0);
    assert(ui->volume_osd_visible && lv_bar_get_value(ui->volume_osd_bar) == 0);
    assert(lv_obj_get_style_opa(osd, 0) == fading);
    volume_osd_hide(timer);
    lv_tick_inc(130);
    lv_anim_refr_now();
    assert(!ui->volume_osd_visible && lv_obj_is_hidden(osd) && lv_timer_get_paused(timer));
}
static bool has_label(lv_obj_t* root, const char* text);

#if PXA_ENABLE_PERMISSIONS
static size_t sample_permissions(void* context, const char* id,
                                 pxsys_reference_app_permission_t* output, size_t capacity) {
    assert(!strcmp(id, "test.app-00") && output && capacity >= 1);
    ++*(unsigned*)context;
    output[0] = (pxsys_reference_app_permission_t){.name = "photos.read", .scope = "library", .granted = 1};
    return 1;
}

static void check_permission_disclosure(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    unsigned reads = 0;
    ui->app_permission_list = sample_permissions;
    ui->app_permission_context = &reads;
    assert(open_role(ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    click(list_row_at(ui->managed_app_rows, 0));
    lv_obj_t* header = control(ui->content, app_permissions_clicked, NULL);
    assert(header && reads == 0 && !has_label(ui->content, "photos.read"));
    click(header);
    lv_obj_t* toggle = control(ui->content, app_permission_changed, NULL);
    assert(toggle && reads == 1 && lv_obj_has_state(toggle, LV_STATE_CHECKED));
    lv_obj_remove_state(toggle, LV_STATE_CHECKED);
    lv_obj_send_event(toggle, LV_EVENT_VALUE_CHANGED, NULL);
    assert(lv_obj_has_state(toggle, LV_STATE_CHECKED)); /* Failed save restores the decision. */
    click(header);
    assert(!has_label(ui->content, "photos.read") && reads == 1);
    click(header_back(ui));
    click(header_back(ui));
    ui->app_permission_list = NULL;
    ui->app_permission_context = NULL;
}
#endif

static void check_settings_header(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    assert(ui->page_frame != NULL && lv_obj_get_parent(ui->title) == ui->page_frame);
    lv_obj_update_layout(ui->content);
    lv_obj_t* sound = control(ui->content, settings_action_clicked, PXSYS_ROLE_SOUND_SETTINGS);
    lv_obj_t* appearance = control(ui->content, theme_clicked, NULL);
    lv_obj_t* wifi = control(ui->content, wifi_settings_clicked, NULL);
    lv_area_t sound_area, appearance_area, wifi_area;
    assert(sound != NULL && appearance != NULL && wifi != NULL);
    lv_obj_get_coords(sound, &sound_area);
    lv_obj_get_coords(appearance, &appearance_area);
    lv_obj_get_coords(wifi, &wifi_area);
    assert(wifi_area.y2 < appearance_area.y1 && appearance_area.y2 < sound_area.y1);
    assert(has_label(lv_obj_get_parent(lv_obj_get_parent(sound)),
                     translated(ui, "settings.section.device", "Device")));
    assert(has_label(lv_obj_get_parent(lv_obj_get_parent(appearance)),
                     translated(ui, "settings.section.personalization", "Personalization")));
    lv_area_t title_before, title_after;
    lv_obj_get_coords(ui->title, &title_before);
    lv_obj_scroll_to_y(ui->content, 70, LV_ANIM_OFF);
    assert(lv_obj_get_scroll_y(ui->content) > 0);
    lv_obj_get_coords(ui->title, &title_after);
    assert(lv_area_is_equal(&title_before, &title_after));
    lv_obj_scroll_to_y(ui->content, 0, LV_ANIM_OFF);
}

static void check_roles(fixture_t* f) {
    static const char* const roles[] = {PXSYS_ROLE_SOUND_SETTINGS, PXSYS_ROLE_DEVICE_INFO,
        PXSYS_ROLE_APP_MANAGER, PXSYS_ROLE_FILE_MANAGER};
    static const reference_page_t pages[] = {REFERENCE_PAGE_SOUND_SETTINGS,
        REFERENCE_PAGE_DEVICE_INFO, REFERENCE_PAGE_APP_MANAGER, REFERENCE_PAGE_FILE_MANAGER};
    pxsys_reference_lvgl_t* ui = f->ui;
    for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); ++i) {
        lv_obj_t* row = control(ui->content, settings_action_clicked, roles[i]);
        assert(row != NULL);
        uint32_t key = navigation_object_key(ui->content, row);
        int32_t saved_y = scroll_to(f, row, 100 + (int32_t)i * 11);
        assert(saved_y > 0);
        size_t tasks = pxsys_task_manager_count(pxsys_standard_system_tasks(f->system));
        unsigned deleted = f->retired_trees;
        const unsigned app_list_calls = f->app_list_calls;
        click(row);
        /* Delete only the outgoing tree, with no intermediate chrome trees. */
        assert(f->retired_trees == deleted + 1);
        assert(ui->active_page == pages[i] && ui->content_active);
        assert(pxsys_task_manager_count(pxsys_standard_system_tasks(f->system)) == tasks + 1);
        if (pages[i] == REFERENCE_PAGE_SOUND_SETTINGS) {
            lv_obj_t* volume = ui->settings_volume;
            lv_obj_t* brightness = ui->settings_brightness;
            pxsys_system_status_snapshot_t status = ui->system_status;
            assert(volume != NULL && brightness != NULL);
            status.volume_percent = 46;
            status.brightness_percent = 52;
            system_status_changed(ui, &status);
            settle(ui);
            assert(f->retired_trees == deleted + 1);
            assert(ui->settings_volume == volume && lv_slider_get_value(volume) == 46);
            assert(ui->settings_brightness == brightness && lv_slider_get_value(brightness) == 52);
            if (ui->display.width == 320 && ui->display.height == 240) {
                lv_area_t viewport, volume_area, brightness_area;
                lv_obj_get_coords(ui->content, &viewport);
                lv_obj_get_coords(volume, &volume_area);
                lv_obj_get_coords(brightness, &brightness_area);
                assert(viewport.y1 <= volume_area.y1 && volume_area.y2 < brightness_area.y1);
                assert(brightness_area.y2 <= viewport.y2);
            }
        }
        if (pages[i] == REFERENCE_PAGE_APP_MANAGER) {
            assert(f->app_list_calls == app_list_calls + 1);
            click(control(ui->content, app_row_clicked, NULL));
            lv_obj_t* detail = ui->content;
            assert(ui->active_page == REFERENCE_PAGE_APP_DETAIL && !ui->app_dialog && !ui->managed_icon_timer);
            if (ui->display.width == 480) {
                lv_obj_t* first = control(detail, app_action_clicked, NULL);
                lv_obj_t* next = lv_obj_get_child(lv_obj_get_parent(first), 1);
                lv_obj_update_layout(detail);
                lv_area_t first_area, next_area;
                lv_obj_get_coords(first, &first_area);
                lv_obj_get_coords(next, &next_area);
                assert(first_area.y1 == next_area.y1 && first_area.x2 < next_area.x1);
            }
            pxsys_system_status_snapshot_t status = ui->system_status;
            status.wifi_connected = !status.wifi_connected;
            system_status_changed(ui, &status);
            settle(ui);
            assert(ui->active_page == REFERENCE_PAGE_APP_DETAIL && ui->content == detail);
            show_page_confirm(ui, "Confirm?");
            assert(ui->confirm_dialog != NULL && lv_obj_is_visible(detail));
            click(control(ui->confirm_dialog, page_confirm_clicked, NULL));
            settle(ui);
            assert(ui->confirm_dialog == NULL && ui->content == detail);
            click(header_back(ui));
            settle(ui);
            assert(ui->active_page == REFERENCE_PAGE_APP_MANAGER && f->app_list_calls == app_list_calls + 1);
        }
        if (pages[i] == REFERENCE_PAGE_FILE_MANAGER) {
            lv_obj_t* plus = control(navigation_page_root(ui), file_new_folder_clicked, NULL);
            assert(plus != NULL && lv_obj_get_parent(plus) == lv_obj_get_parent(ui->title));
        }
        deleted = f->retired_trees;
        click(header_back(ui));
        assert(f->retired_trees == deleted + 1);
        settle(ui);
        assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
        assert(pxsys_task_manager_count(pxsys_standard_system_tasks(f->system)) == tasks);
        assert(lv_obj_get_scroll_y(ui->content) == saved_y);
        row = control(ui->content, settings_action_clicked, roles[i]);
        assert(navigation_object_key(ui->content, row) == key);
        if (f->group != NULL) assert(lv_group_get_focused(f->group) == row);
        else assert(navigation_keypad_group(ui) == NULL && lv_obj_get_group(row) == NULL);
        /* Chrome-only passes and subsequent ordinary rebuilds cannot overwrite the bookmark. */
        assert(app_background(NULL, &ui->contexts[REFERENCE_PAGE_SETTINGS]) == PXSYS_STATUS_OK);
        assert(ui->content == NULL && ui->rendered_view_key == 0);
        rebuild(ui); rebuild(ui);
        assert(app_foreground(NULL, &ui->contexts[REFERENCE_PAGE_SETTINGS]) == PXSYS_STATUS_OK);
        rebuild(ui);
        assert(lv_obj_get_scroll_y(ui->content) == saved_y);
        if (f->group != NULL)
            assert(lv_group_get_focused(f->group) == control(ui->content, settings_action_clicked, roles[i]));
    }
}
#if REFERENCE_BT_SETTINGS
typedef struct {
    pxsys_bt_snapshot_t state;
    unsigned reads;
    unsigned copies;
    unsigned stops;
    uint32_t cached_session;
    uint8_t transport;
    pxsys_bt_identity_t identity;
    unsigned identity_reads;
} bluetooth_fixture_t;

static void test_bt_read(void* context, uint32_t previous, pxsys_bt_snapshot_t* out,
                         pxsys_bt_device_t* devices, size_t capacity) {
    bluetooth_fixture_t* f = context;
    ++f->reads;
    *out = f->state;
    if (out->generation != previous && out->count && capacity && devices) {
        devices[0] = (pxsys_bt_device_t){.address = {0,1,2,3,4,5}, .name = "Test device",
            .transport = f->transport, .rssi = -48, .connectable = f->transport == PXSYS_BT_LE};
        ++f->copies;
    }
}
static pxsys_status_t test_bt_start(void* context, uint8_t transport, uint32_t* session) {
    bluetooth_fixture_t* f = context;
    f->state.scanning = 1;
    *session = f->cached_session = f->state.session = ++f->state.generation;
    f->state.count = 0;
    f->transport = transport;
    return PXSYS_STATUS_OK;
}
static void test_bt_stop(void* context, uint32_t session) {
    bluetooth_fixture_t* f = context;
    assert(session && (!f->state.session || f->state.session == session));
    ++f->stops;
    ++f->state.generation;
    f->state.scanning = 0;
    f->cached_session = f->state.session = 0;
    f->state.count = 0;
}
static pxsys_status_t test_bt_read_session(void* context, uint32_t token, uint32_t previous,
        pxsys_bt_snapshot_t* out, size_t first, pxsys_bt_device_t* devices, size_t capacity) {
    bluetooth_fixture_t* f = context;
    assert(!first);
    if (token != f->cached_session) return PXSYS_STATUS_NOT_FOUND;
    test_bt_read(context, previous, out, devices, capacity);
    return PXSYS_STATUS_OK;
}
static pxsys_status_t test_bt_identity(void* context, pxsys_bt_identity_t* out) {
    bluetooth_fixture_t* f = context;
    ++f->identity_reads;
    *out = f->identity;
    return PXSYS_STATUS_OK;
}
static pxsys_status_t test_bt_name(void* context, const char* name) {
    bluetooth_fixture_t* f = context;
    assert(strlen(name) < sizeof(f->identity.name));
    strcpy(f->identity.name, name);
    f->identity.generation = ++f->state.identity_generation;
    return PXSYS_STATUS_OK;
}
static pxsys_status_t test_bt_visible(void* context, uint8_t transports, uint16_t seconds) {
    bluetooth_fixture_t* f = context;
    assert(seconds == (transports ? PXSYS_BT_DISCOVERABLE_SECONDS : 0));
    f->identity.discoverable_transports = transports;
    f->identity.remaining_seconds = seconds;
    f->identity.generation = ++f->state.identity_generation;
    return PXSYS_STATUS_OK;
}
static pxsys_status_t test_bt_connect(void* context, const uint8_t peer[6], uint8_t type) {
    bluetooth_fixture_t* f = context;
    assert(!type && !memcmp(peer, (const uint8_t[]){0,1,2,3,4,5}, 6));
    memcpy(f->identity.peer, peer, 6);
    f->identity.link_state = PXSYS_BT_LINK_CONNECTING;
    f->identity.generation = ++f->state.identity_generation;
    return PXSYS_STATUS_PENDING;
}
static pxsys_status_t test_bt_disconnect(void* context) {
    bluetooth_fixture_t* f = context;
    f->identity.link_state = PXSYS_BT_LINK_DISCONNECTING;
    f->identity.generation = ++f->state.identity_generation;
    return PXSYS_STATUS_PENDING;
}
static void check_bluetooth(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    bluetooth_fixture_t fixture = {.state = {.generation = 1, .identity_generation = 1, .capabilities = PXSYS_BT_LE},
        .identity = {.generation = 1, .name = "Test adapter", .discoverable_capabilities = PXSYS_BT_LE,
                     .link_capabilities = PXSYS_BT_LE}};
    const pxsys_bt_provider_t provider = {&fixture, test_bt_read, test_bt_start, test_bt_stop, test_bt_read_session,
        test_bt_identity, test_bt_name, test_bt_visible, test_bt_connect, test_bt_disconnect};
    assert(!control(ui->content, open_bluetooth_settings, NULL));
    ui->bluetooth = &provider;
    const pxsys_system_status_snapshot_t original = ui->system_status;
    pxsys_system_status_snapshot_t supported = original;
    supported.bluetooth_supported = 1;
    system_status_changed(ui, &supported);
    assert(!ui->bt_page);
    assert(ui->settings_bluetooth_switch != NULL);
    assert(!lv_obj_has_state(ui->settings_bluetooth_switch, LV_STATE_CHECKED));
    const unsigned toggle_changes = f->settings_bt_toggles;
    fixture.state.power = PXSYS_BT_STARTING;
    lv_obj_add_state(ui->settings_bluetooth_switch, LV_STATE_CHECKED);
    lv_obj_send_event(ui->settings_bluetooth_switch, LV_EVENT_VALUE_CHANGED, NULL);
    assert(f->settings_bt_toggles == toggle_changes + 1);
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS && !ui->bt_page);
    assert(lv_obj_has_state(ui->settings_bluetooth_switch, LV_STATE_DISABLED));
    fixture.state.power = PXSYS_BT_OFF;
    settle(ui);
    assert(!lv_obj_has_state(ui->settings_bluetooth_switch, LV_STATE_DISABLED));
    assert(!lv_obj_has_state(ui->settings_bluetooth_switch, LV_STATE_CHECKED));
    click(control(ui->content, open_bluetooth_settings, NULL));
    bluetooth_page_t* page = ui->bt_page;
    assert(page && lv_obj_is_hidden(page->le));
    assert(!lv_obj_is_hidden(page->power));
    assert(!strcmp(lv_label_get_text(bluetooth_row_label(page->name, 1)), "Test adapter"));
    assert(lv_obj_is_hidden(page->visibility));
    click(page->name);
    assert(page->editor && page->editing);
    lv_textarea_set_text(page->editor, "蓝牙设备名称超过了字节限制");
    lv_obj_send_event(page->editor, LV_EVENT_READY, NULL);
    assert(page->editing && !strcmp(fixture.identity.name, "Test adapter"));
    lv_textarea_set_text(page->editor, "客厅 PXA");
    lv_obj_send_event(page->editor, LV_EVENT_READY, NULL);
    settle(ui);
    assert(!page->editor && !strcmp(lv_label_get_text(bluetooth_row_label(page->name, 1)), "客厅 PXA"));
    fixture.state.power = PXSYS_BT_STARTING;
    ++fixture.state.generation;
    bluetooth_refresh(ui);
    assert(lv_obj_has_state(page->power, LV_STATE_DISABLED));
    fixture.state.power = PXSYS_BT_ON;
    ++fixture.state.generation;
    bluetooth_refresh(ui);
    assert(!lv_obj_is_hidden(page->le) && lv_obj_is_hidden(page->classic));
    click(page->visibility);
    assert(fixture.identity.discoverable_transports == PXSYS_BT_LE);
    assert(strstr(lv_label_get_text(bluetooth_row_label(page->visibility, 1)), "2:00"));
    click(page->visibility);
    assert(!fixture.identity.discoverable_transports);
    click(page->le);
    assert(fixture.transport == PXSYS_BT_LE && !lv_obj_has_state(page->le, LV_STATE_DISABLED));
    assert(!strcmp(lv_label_get_text(lv_obj_get_child(page->le, 0)), "Scanning… Tap to stop"));
    click(page->le);
    assert(fixture.stops == 1 && !page->owned_session);
    assert(!strcmp(lv_label_get_text(lv_obj_get_child(page->le, 0)), "Scan for BLE devices"));
    click(page->le);
    fixture.state.count = 1;
    ++fixture.state.generation;
    bluetooth_refresh(ui);
    lv_obj_t* row = lv_obj_get_child(page->results, 0);
    assert(!strcmp(lv_label_get_text(bluetooth_row_label(row, 0)), "Test device"));
    assert(!strcmp(lv_label_get_text(bluetooth_row_label(row, 1)), "00:01:02:03:04:05 · -48 dBm"));
    const unsigned copies = fixture.copies;
    const unsigned identity_reads = fixture.identity_reads;
    bluetooth_refresh(ui);
    assert(copies == fixture.copies && row == lv_obj_get_child(page->results, 0) && identity_reads == fixture.identity_reads);
    // Settings can connect during its own BLE scan, but cannot interrupt another session.
    assert(!lv_obj_is_hidden(lv_obj_get_child(row, 2)));
    assert(page->owned_session && page->owned_session == fixture.state.session);
    fixture.state.scanning = 0;
    fixture.state.session = 0;
    ++fixture.state.generation;
    bluetooth_refresh(ui);
    assert(!lv_obj_is_hidden(lv_obj_get_child(row, 2)));
    click(row);
    assert(fixture.identity.link_state == PXSYS_BT_LINK_CONNECTING && !lv_obj_has_state(page->link, LV_STATE_DISABLED));
    assert(strstr(lv_label_get_text(lv_obj_get_child(page->link, 0)), "Connecting"));
    assert(strstr(lv_label_get_text(lv_obj_get_child(page->link, 0)), "Cancel"));
    click(page->link);
    assert(fixture.identity.link_state == PXSYS_BT_LINK_DISCONNECTING);
    fixture.identity.link_state = PXSYS_BT_LINK_IDLE;
    fixture.identity.last_error = PXSYS_STATUS_TIMEOUT;
    fixture.identity.generation = ++fixture.state.identity_generation;
    bluetooth_refresh(ui);
    assert(!strcmp(lv_label_get_text(page->message), "Bluetooth operation timed out"));
    fixture.identity.last_error = PXSYS_STATUS_OK;
    click(row);
    fixture.identity.link_state = PXSYS_BT_LINK_CONNECTED;
    fixture.identity.generation = ++fixture.state.identity_generation;
    bluetooth_refresh(ui);
    assert(strstr(lv_label_get_text(lv_obj_get_child(page->link, 0)), "Disconnect"));
    click(page->link);
    assert(fixture.identity.link_state == PXSYS_BT_LINK_DISCONNECTING);
    fixture.identity.link_state = PXSYS_BT_LINK_IDLE;
    fixture.identity.generation = ++fixture.state.identity_generation;
    bluetooth_refresh(ui);
    rebuild(ui);
    assert(ui->bt_page == page && page->owned_session && fixture.stops == 1);
    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    assert(!ui->bt_page && fixture.stops == 2);
    const unsigned reads = fixture.reads;
    settle(ui);
    assert(reads == fixture.reads);
    fixture.state.capabilities |= PXSYS_BT_CLASSIC;
    ++fixture.state.generation;
    assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    page = ui->bt_page;
    assert(page && !lv_obj_is_hidden(page->classic));
    click(page->classic);
    assert(lv_obj_has_state(page->le, LV_STATE_DISABLED));
    assert(!lv_obj_has_state(page->classic, LV_STATE_DISABLED));
    fixture.state.scanning = 0;
    fixture.state.session = 0;
    ++fixture.state.generation;
    bluetooth_refresh(ui);
    assert(!strcmp(lv_label_get_text(lv_obj_get_child(page->classic, 0)), "Scan for Classic devices · Found 0"));
    click(page->classic);
    fixture.state.scanning = 0;
    fixture.state.session = 0;
    fixture.state.count = 1;
    ++fixture.state.generation;
    bluetooth_refresh(ui);
    assert(!strcmp(lv_label_get_text(lv_obj_get_child(page->classic, 0)), "Scan for Classic devices · Found 1"));
    assert(lv_obj_is_hidden(lv_obj_get_child(lv_obj_get_child(page->results, 0), 2)));
    click(header_back(ui));
    assert(fixture.stops == 3 && !ui->bt_page);
    click(control(ui->content, open_bluetooth_settings, NULL));
    page = ui->bt_page;
    click(page->classic);
    assert(fixture.transport == PXSYS_BT_CLASSIC);
    /* Another consumer took over after our scan completed. */
    fixture.cached_session = fixture.state.session = ++fixture.state.generation;
    fixture.transport = PXSYS_BT_LE;
    fixture.state.count = 1;
    fixture.state.last_error = PXSYS_STATUS_NO_MEMORY;
    bluetooth_refresh(ui);
    assert(lv_obj_has_state(page->le, LV_STATE_DISABLED) && lv_obj_has_state(page->classic, LV_STATE_DISABLED));
    assert(!page->owned_session && !lv_obj_is_hidden(page->message));
    row = lv_obj_get_child(page->results, 0);
    assert(row && lv_obj_is_hidden(lv_obj_get_child(row, 2)));
    click(row);
    assert(fixture.identity.link_state == PXSYS_BT_LINK_IDLE);
    assert(!strcmp(lv_label_get_text(page->message), "Could not allocate memory"));
    click(header_back(ui));
    assert(!ui->bt_page && fixture.stops == 3);
    ui->bluetooth = NULL;
    system_status_changed(ui, &original);
}
#endif

static void check_subpages(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    const lv_event_cb_t callbacks[] = {theme_clicked, input_method_clicked, wifi_settings_clicked, language_clicked};
    const reference_page_t pages[] = {REFERENCE_PAGE_APPEARANCE, REFERENCE_PAGE_INPUT_METHOD, REFERENCE_PAGE_WIFI, REFERENCE_PAGE_LANGUAGE};
    for (size_t i = 0; i < sizeof(pages) / sizeof(pages[0]); ++i) {
        int32_t saved_y = scroll_to(f, control(ui->content, callbacks[i], NULL), 91);
        click(control(ui->content, callbacks[i], NULL));
        assert(ui->active_page == pages[i]);
        pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(f->system);
        const size_t before = pxsys_task_manager_count(tasks);
        assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
        assert(ui->active_page == REFERENCE_PAGE_HOME);
        assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
        assert(ui->active_page == pages[i] && pxsys_task_manager_count(tasks) == before);
        (void)header_back(ui);
        if (pages[i] == REFERENCE_PAGE_INPUT_METHOD) {
            click(control(ui->content, input_method_manage_clicked, NULL));
            assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS);
            click(header_back(ui));
            assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD);
        } else if (pages[i] == REFERENCE_PAGE_WIFI) {
            uint32_t list_key = ui->rendered_view_key;
            click(control(navigation_page_root(ui), wifi_add_clicked, NULL));
            assert(ui->wifi_input_stage == 1 && ui->rendered_view_key != list_key);
            assert(ui->page_frame == NULL);
            assert(ui->wifi_password_input != NULL);
            lv_textarea_set_text(ui->wifi_password_input, "draft ssid");
            assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
            assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
            assert(ui->wifi_input_stage == 1 && ui->wifi_password_input != NULL);
            assert(strcmp(lv_textarea_get_text(ui->wifi_password_input), "draft ssid") == 0);
            click(header_back(ui));
            assert(ui->wifi_input_stage == 0 && ui->rendered_view_key == list_key);
        }
        click(header_back(ui));
        assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
        assert(lv_obj_get_scroll_y(ui->content) == saved_y);
        if (f->group != NULL) assert(lv_group_get_focused(f->group) == control(ui->content, callbacks[i], NULL));
    }
}
static void check_files_and_cache(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    settle(ui);
    lv_area_t header_area, viewport, scrolled_header;
    assert(ui->page_frame != NULL);
    lv_obj_get_coords(lv_obj_get_parent(ui->title), &header_area);
    lv_obj_get_coords(ui->content, &viewport);
    assert(header_area.y2 < viewport.y1);
    lv_obj_t* directory = control(ui->content, file_entry_clicked, NULL);
    int32_t parent_y = scroll_to(f, directory, 143);
    uint32_t parent_key = ui->rendered_view_key;
    assert(parent_y > 0);
#if LV_USE_SNAPSHOT
    lv_obj_t* section = ui->page_opaque_section;
    assert(section != NULL);
    lv_draw_buf_t* optimized = lv_snapshot_take(ui->root, LV_COLOR_FORMAT_RGB565);
    ui->page_opaque_section = NULL;
    lv_draw_buf_t* full_background = lv_snapshot_take(ui->root, LV_COLOR_FORMAT_RGB565);
    ui->page_opaque_section = section;
    assert(optimized != NULL && full_background != NULL);
    assert(optimized->header.w == full_background->header.w &&
           optimized->header.h == full_background->header.h);
    for (uint32_t y = 0; y < optimized->header.h; ++y)
        assert(memcmp(lv_draw_buf_goto_xy(optimized, 0, y),
                      lv_draw_buf_goto_xy(full_background, 0, y),
                      optimized->header.w * sizeof(uint16_t)) == 0);
    lv_draw_buf_destroy(optimized);
    lv_draw_buf_destroy(full_background);
#endif
    lv_obj_get_coords(lv_obj_get_parent(ui->title), &scrolled_header);
    assert(header_area.x1 == scrolled_header.x1 && header_area.x2 == scrolled_header.x2 &&
           header_area.y1 == scrolled_header.y1 && header_area.y2 == scrolled_header.y2);
    lv_obj_send_event(directory, LV_EVENT_SHORT_CLICKED, NULL);
    assert(!strcmp(ui->file_path, "/item-00") && ui->rendered_view_key != parent_key);
    assert(lv_obj_get_scroll_y(ui->content) == 0);
    int32_t child_y = scroll_to(f, control(ui->content, file_entry_clicked, NULL), 67);
    click(header_back(ui));
    assert(!ui->file_path[0] && ui->rendered_view_key == parent_key);
    assert(lv_obj_get_scroll_y(ui->content) == parent_y);
    lv_obj_send_event(control(ui->content, file_entry_clicked, NULL), LV_EVENT_SHORT_CLICKED, NULL);
    assert(lv_obj_get_scroll_y(ui->content) == child_y);
    uint32_t child_key = ui->rendered_view_key;
    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    assert(ui->rendered_view_key == child_key && !strcmp(ui->file_path, "/item-00"));
    assert(lv_obj_get_scroll_y(ui->content) == child_y);
    /* Restore the original stack order before testing Back to Settings. */
    assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    click(control(navigation_page_root(ui), file_new_folder_clicked, NULL));
    assert(ui->file_edit_mode != 0 && ui->rendered_view_key != child_key);
    assert(ui->page_frame == NULL);
    click(header_back(ui));
    assert(ui->file_edit_mode == 0 && lv_obj_get_scroll_y(ui->content) == child_y);
    if (f->group != NULL) {
        lv_obj_t* back = header_back(ui);
        lv_group_add_obj(f->group, back);
        lv_group_focus_obj(back);
        rebuild(ui);
        assert(lv_group_get_focused(f->group) == header_back(ui));
        assert(lv_obj_get_scroll_y(ui->content) == child_y);
    }
    /* A bounded scalar cache is independent of the number of visited folders. */
    assert(REFERENCE_NAVIGATION_STATE_COUNT == 24);
    assert(sizeof(navigation_state_t) == 12 && sizeof(ui->navigation_states) == 288);
    for (unsigned i = 0; i < REFERENCE_NAVIGATION_STATE_COUNT + 8u; ++i) {
        snprintf(ui->file_path, sizeof(ui->file_path), "/cache-%02u", i);
        ui->file_entries_loaded = 0;
        rebuild(ui);
        (void)scroll_to(f, NULL, 20 + (int32_t)i);
    }
    navigation_state_capture(ui);
    assert(navigation_state_find(ui, parent_key) == NULL);
    for (size_t i = 0; i < REFERENCE_NAVIGATION_STATE_COUNT; ++i) {
        assert(ui->navigation_states[i].view_key != 0);
        for (size_t j = i + 1; j < REFERENCE_NAVIGATION_STATE_COUNT; ++j)
            assert(ui->navigation_states[i].view_key != ui->navigation_states[j].view_key);
    }
    ui->file_path[0] = '\0'; ui->file_entries_loaded = 0; rebuild(ui);
    assert(lv_obj_get_scroll_y(ui->content) == 0);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    assert(navigation_state_find(ui, child_key) == NULL);
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    assert(ui->file_path[0] == '\0' && ui->file_edit_mode == 0);
    assert(lv_obj_get_scroll_y(ui->content) == 0);
    click(header_back(ui));
}

static void count_deleted(lv_event_t* event) {
    unsigned* count = lv_event_get_user_data(event);
    ++*count;
}

static void check_page_chrome_reuse(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    const pxsys_navigation_mode_t modes[] = {PXSYS_NAVIGATION_BUTTONS, PXSYS_NAVIGATION_GESTURES};
    for (unsigned i = 0; i < sizeof(modes)/sizeof(modes[0]); ++i) {
        assert(pxsys_reference_lvgl_set_navigation_mode(ui, modes[i]) == PXSYS_STATUS_OK);
        lv_obj_t* host = ui->page_host;
        lv_obj_t* navigation = ui->navigation_bar;
        lv_obj_t* status = ui->status_bar;
        assert(host != NULL && navigation != NULL && status != NULL);
        unsigned chrome_deletes = 0, page_deletes = 0;
        lv_obj_add_event_cb(navigation, count_deleted, LV_EVENT_DELETE, &chrome_deletes);
        lv_obj_add_event_cb(status, count_deleted, LV_EVENT_DELETE, &chrome_deletes);
        lv_obj_add_event_cb(navigation_page_root(ui), count_deleted, LV_EVENT_DELETE, &page_deletes);
        lv_obj_t* edge = control(ui->root, navigation_back_gesture_event, NULL);
        click(control(ui->content, theme_clicked, NULL));
        assert(ui->active_page == REFERENCE_PAGE_APPEARANCE && page_deletes == 1);
        assert(chrome_deletes == 0 && ui->page_host == host);
        assert(ui->status_bar == status && ui->navigation_bar == navigation);
        assert(control(ui->root, navigation_back_gesture_event, NULL) == edge);
        assert(lv_obj_get_index(host) < lv_obj_get_index(status));
        assert(lv_obj_get_index(host) < lv_obj_get_index(navigation));
        click(header_back(ui));
        assert(ui->active_page == REFERENCE_PAGE_SETTINGS && chrome_deletes == 0);
        rebuild(ui);
        assert(chrome_deletes == 2);
    }
    assert(pxsys_reference_lvgl_set_navigation_mode(ui, PXSYS_NAVIGATION_BUTTONS) == PXSYS_STATUS_OK);
}

static void check_theme_preferences(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    lv_obj_t* appearance = control(ui->content, theme_clicked, NULL);
    lv_obj_t* badge = lv_obj_get_child(appearance, 0);
    assert(lv_color_eq(lv_obj_get_style_text_color(badge, 0), color_token(ui, PXSYS_COLOR_ON_TERTIARY)));
    assert(lv_color_eq(lv_obj_get_style_bg_color(badge, 0), lv_color_mix(
        color_token(ui, PXSYS_COLOR_TERTIARY), color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW), LV_OPA_90)));
    lv_obj_t* language_badge = lv_obj_get_child(control(ui->content, language_clicked, NULL), 0);
    assert(lv_color_eq(lv_obj_get_style_bg_color(language_badge, 0), lv_obj_get_style_bg_color(badge, 0)));
    click(appearance);
    assert(ui->active_page == REFERENCE_PAGE_APPEARANCE);
    lv_obj_t* contrast = control(ui->content, appearance_contrast_clicked, NULL);
    assert(contrast != NULL && ui->theme.contrast == PXSYS_CONTRAST_NORMAL);
    badge = lv_obj_get_child(contrast, 0);
    assert(lv_color_eq(lv_obj_get_style_bg_color(badge, 0), color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER)));
    assert(lv_color_eq(lv_obj_get_style_text_color(badge, 0), color_token(ui, PXSYS_COLOR_TEXT_SECONDARY)));
    lv_group_add_obj(f->group, contrast);
    lv_group_focus_obj(contrast);
    click(contrast);
    assert(ui->theme.contrast == PXSYS_CONTRAST_HIGH);
    badge = lv_obj_get_child(control(ui->content, appearance_contrast_clicked, NULL), 0);
    assert(lv_color_eq(lv_obj_get_style_text_color(badge, 0), color_token(ui, PXSYS_COLOR_ON_PRIMARY)));
    assert(lv_color_eq(lv_obj_get_style_bg_color(badge, 0), color_token(ui, PXSYS_COLOR_PRIMARY)));
    assert(lv_group_get_focused(f->group) ==
           control(ui->content, appearance_contrast_clicked, NULL));
    const uint64_t generation = ui->theme.generation;
    click(control(ui->content, appearance_accent_selected, NULL));
    assert(ui->theme.generation == generation);

    lv_obj_t* light = control(ui->content, appearance_scheme_selected, NULL);
    click(lv_obj_get_child(lv_obj_get_parent(light), 1));
    assert(ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_DARK &&
           ui->theme.contrast == PXSYS_CONTRAST_HIGH);
    light = control(ui->content, appearance_scheme_selected, NULL);
    assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(light, 0), 0),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY)));
    lv_obj_t* dark = lv_obj_get_child(lv_obj_get_parent(light), 1);
    assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(dark, 0), 0),
                       color_token(ui, PXSYS_COLOR_ACCENT)));
    badge = lv_obj_get_child(control(ui->content, appearance_contrast_clicked, NULL), 0);
    assert(lv_color_eq(lv_obj_get_style_text_color(badge, 0), color_token(ui, PXSYS_COLOR_PRIMARY)));
    lv_obj_t* blue = control(ui->content, appearance_accent_selected, NULL);
    click(lv_obj_get_child(lv_obj_get_parent(blue), PXSYS_THEME_PALETTE_TEAL));
    assert(strcmp(accent_name(&ui->theme), "teal") == 0 &&
           ui->theme.contrast == PXSYS_CONTRAST_HIGH);
    click(control(ui->content, appearance_contrast_clicked, NULL));
    assert(ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_DARK &&
           ui->theme.contrast == PXSYS_CONTRAST_NORMAL &&
           strcmp(accent_name(&ui->theme), "teal") == 0);
    appearance_apply(ui, PXSYS_COLOR_SCHEME_LIGHT, "blue");
    click(header_back(ui));
    settle(ui);
}

#if LV_USE_SNAPSHOT
static void check_file_row_pixels(pxsys_reference_lvgl_t* ui, lv_obj_t* row, size_t index) {
    lv_draw_buf_t* image = lv_snapshot_take(row, LV_COLOR_FORMAT_RGB565);
    assert(image != NULL);
    const int32_t inset = ((int32_t)image->header.w - lv_obj_get_width(row)) / 2;
    const int32_t pad = ui->list_row_pad;
    const int32_t size = ui->list_metrics.icon_size;
    const int32_t text_x = inset + 2 * pad + size;
    const int32_t bottom = inset + lv_obj_get_height(row) - 1;
    const uint16_t rule = lv_color_to_u16(settings_divider_color(ui));
    assert((*(uint16_t*)lv_draw_buf_goto_xy(image, text_x, inset) == rule) == (index > 0));
    assert(*(uint16_t*)lv_draw_buf_goto_xy(image, text_x - 1, inset) != rule);
    assert(*(uint16_t*)lv_draw_buf_goto_xy(image, text_x, bottom) != rule);

    const bool directory = ui->file_entries[index].is_directory;
    const uint16_t ink = lv_color_to_u16(color_token(ui, directory ? PXSYS_COLOR_WARNING : PXSYS_COLOR_ACCENT));
    const int32_t icon_y = inset + (ui->list_metrics.height - size) / 2;
    int32_t min_x = size, max_x = -1, min_y = size, max_y = -1;
    for (int32_t y = 0; y < size; ++y) {
        for (int32_t x = 0; x < size; ++x) {
            if (*(uint16_t*)lv_draw_buf_goto_xy(image, inset + pad + x, icon_y + y) != ink) continue;
            min_x = LV_MIN(min_x, x);
            max_x = LV_MAX(max_x, x);
            min_y = LV_MIN(min_y, y);
            max_y = LV_MAX(max_y, y);
        }
    }
    assert(max_x - min_x + 1 >= size / 2 && max_y - min_y + 1 >= size / 2);
    assert(LV_MAX(max_x - min_x + 1, max_y - min_y + 1) >= size * 3 / 4);
    lv_draw_buf_destroy(image);
}
#endif

static void check_file_rows(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(ui->file_entries == NULL);
    ui->file_list = mixed_files;
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    assert(ui->file_entry_count == PXSYS_REFERENCE_FILE_ENTRY_MAX);
    const size_t slots = lv_obj_get_child_count(ui->file_rows);
    assert(slots == (f->group ? ui->file_entry_count : list_visible_capacity(ui)));
    settle(ui);
    lv_obj_t* first = list_row_at(ui->file_rows, 0);
    lv_obj_t* last = list_row_at(ui->file_rows, ui->file_entry_count - 1);
    assert(first && !lv_obj_get_child_count(first));
    assert((last != NULL) == (f->group != NULL));
#if LV_USE_SNAPSHOT
    if (!f->group) check_file_row_pixels(ui, first, 0);
#endif
    const int32_t saved_y = scroll_to(f, last, ui->list_metrics.height * (int32_t)ui->file_entry_count);
    assert(saved_y > 0);
    lv_refr_now(lv_obj_get_display(ui->root));
    last = list_row_at(ui->file_rows, ui->file_entry_count - 1);
    assert(last && lv_obj_get_child_count(ui->file_rows) == slots);
#if LV_USE_SNAPSHOT
    if (!f->group) check_file_row_pixels(ui, last, ui->file_entry_count - 1);
#endif
    for (size_t i = 0; i < slots; ++i)
        assert(!lv_obj_get_child_count(lv_obj_get_child(ui->file_rows, (int32_t)i)));
    lv_obj_send_event(last, LV_EVENT_LONG_PRESSED, NULL);
    assert(ui->app_dialog != NULL && !strcmp(ui->file_selected.path, "/item-63"));
    page_close_dialogs(ui);

    rebuild(ui);
    assert(lv_obj_get_scroll_y(ui->content) == saved_y);
    last = list_row_at(ui->file_rows, ui->file_entry_count - 1);
    assert(last && lv_obj_get_child_count(last) == 0);
    assert(f->group == NULL || lv_group_get_focused(f->group) == last);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS && ui->file_entries == NULL);
    ui->file_list = files;
}
static void check_storage_mount(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    ui->file_list = mounted_files;
    assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    assert(ui->file_entries == NULL);
    click(control(ui->content, settings_action_clicked, PXSYS_ROLE_FILE_MANAGER));
    assert(ui->content_owner == REFERENCE_PAGE_FILE_MANAGER);
    assert(header_back(ui) != NULL);
    assert(!strcmp(lv_label_get_text(ui->title),
        translated(ui, "app.system-file-manager.name", "File Manager")));
    settle(ui);
    assert(pxsys_reference_lvgl_key_navigation_scope(ui) == navigation_page_root(ui));
    assert(ui->file_entry_count == 2 && ui->file_entries[0].is_mount);
    lv_obj_t* sd = control(ui->content, file_entry_clicked, NULL);
    assert(sd != NULL);
    lv_obj_send_event(sd, LV_EVENT_LONG_PRESSED, NULL);
    assert(ui->app_dialog != NULL && !strcmp(ui->file_selected.path, "/sdcard"));
    assert(control(ui->app_dialog, file_property_action, NULL) == NULL);
    page_close_dialogs(ui);
    lv_obj_send_event(sd, LV_EVENT_SHORT_CLICKED, NULL);
    assert(!strcmp(ui->file_path, "/sdcard") && ui->file_entry_count == 1);
    lv_obj_t* photo = control(ui->content, file_entry_clicked, NULL);
    assert(photo != NULL);
    uint32_t options_key = LV_KEY_DEL;
    lv_obj_send_event(photo, LV_EVENT_KEY, &options_key);
    assert(ui->app_dialog != NULL &&
           !strcmp(ui->file_selected.path, "/sdcard/photo.jpg"));
    assert(pxsys_reference_lvgl_key_navigation_scope(ui) == ui->app_dialog);
    assert(control(ui->app_dialog, file_property_action, NULL) != NULL);
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    settle(ui);
    assert(!ui->app_dialog && !strcmp(ui->file_path, "/sdcard"));
    assert(pxsys_reference_lvgl_key_navigation_scope(ui) == navigation_page_root(ui));

    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    assert(ui->active_page == REFERENCE_PAGE_HOME && ui->file_entries == NULL);
    lv_obj_t* tile = NULL;
    for (size_t i = 0; i < ui->launcher_count; ++i) {
        if (strcmp(ui->launcher_items[i].app_id, "system.file-manager") == 0) {
            tile = ui->launcher_items[i].tile;
            break;
        }
    }
    click(tile);
    assert(ui->content_owner == REFERENCE_PAGE_FILE_MANAGER);
    assert(control(navigation_page_root(ui), back_clicked, NULL) == NULL);
    assert(!strcmp(ui->file_path, "/sdcard") && ui->file_entry_count == 1);

    click(control(ui->content, file_manager_up_clicked, NULL));
    assert(ui->file_path[0] == '\0' && ui->file_entries[0].is_mount);
    assert(control(navigation_page_root(ui), back_clicked, NULL) == NULL);
    assert(control(navigation_page_root(ui), file_new_folder_clicked, NULL) != NULL);
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(ui->active_page == REFERENCE_PAGE_HOME && ui->file_entries == NULL);

    assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    click(control(ui->content, settings_action_clicked, PXSYS_ROLE_FILE_MANAGER));
    assert(ui->file_path[0] == '\0' && ui->file_entries[0].is_mount);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS && ui->file_entries == NULL);
    ui->file_list = files;
}


typedef struct {
    pxsys_reference_file_handler_key_t key;
    unsigned loads, saves;
} file_preferences_t;

typedef struct {
    unsigned calls, deliveries;
    char path[48], mime[24];
    uint64_t epoch;
} test_viewer_t;

static bool test_file_default_load(void* context, uint32_t type,
                                   pxsys_reference_file_handler_key_t* key) {
    file_preferences_t* preferences = context;
    ++preferences->loads;
    if (type != PXSYS_FILE_VIEW_MP4 || !preferences->key.app_id[0]) return false;
    *key = preferences->key;
    return true;
}

static bool test_file_default_save(void* context, uint32_t type,
                                   const pxsys_reference_file_handler_key_t* key) {
    file_preferences_t* preferences = context;
    assert(type == PXSYS_FILE_VIEW_MP4);
    ++preferences->saves;
    preferences->key = key ? *key : (pxsys_reference_file_handler_key_t){0};
    return true;
}

static pxsys_status_t test_view_event(void* context, void* instance, const pxsys_message_t* event) {
    (void)instance;
    test_viewer_t* viewer = context;
    pxsys_intent_t intent;
    pxsys_app_identity_t target;
    assert(pxsys_intent_wire_decode(event->payload.data, event->payload.size, &intent, &target)
           == PXSYS_STATUS_OK);
    assert(intent.flags == PXSYS_INTENT_FLAG_OPEN_FILE && event->caller == NULL);
    assert(intent.action.size == sizeof(PXSYS_INTENT_ACTION_VIEW) - 1 &&
           !memcmp(intent.action.data, PXSYS_INTENT_ACTION_VIEW, intent.action.size));
    pxsys_bytes_t file = intent.arguments;
    viewer->epoch = 0;
    if (file.size && file.data[0] == 0) {
        assert(file.size > 9);
        for (unsigned i = 0; i < 8; ++i)
            viewer->epoch |= (uint64_t)file.data[i + 1] << (i * 8);
        file.data += 9;
        file.size -= 9;
    }
    assert(file.size < sizeof(viewer->path) && intent.mime_type.size < sizeof(viewer->mime));
    snprintf(viewer->path, sizeof(viewer->path), "%.*s", (int)file.size, (const char*)file.data);
    snprintf(viewer->mime, sizeof(viewer->mime), "%.*s", (int)intent.mime_type.size, intent.mime_type.data);
    ++viewer->calls;
    if (event->operation == PXSYS_INTENT_OPERATION_DELIVER) ++viewer->deliveries;
    return PXSYS_STATUS_OK;
}

static pxsys_status_t test_view_visibility(void* context, void* instance) {
    (void)context; (void)instance;
    return PXSYS_STATUS_OK;
}

static pxsys_back_result_t test_view_back(void* context, void* instance) {
    (void)context; (void)instance;
    return PXSYS_BACK_UNHANDLED;
}

static void test_view_destroy(void* context, void* instance) {
    (void)context; (void)instance;
}

static pxsys_app_identity_t add_test_viewer(fixture_t* f, const char* name, uint32_t types,
                                            test_viewer_t* viewer) {
    pxsys_app_descriptor_t descriptor = {
        .struct_size = sizeof(descriptor),
        .identity = {.publisher_root = {0x42}, .app_id = pxsys_string_from_cstr(name)},
        .display_name = pxsys_string_from_cstr(name),
        .version = pxsys_string_from_cstr("1.0"),
        .runtime_id = pxsys_string_from_cstr(PXSYS_NATIVE_RUNTIME_ID),
        .flags = PXSYS_APP_FLAG_ENABLED | PXSYS_APP_FLAG_SINGLE_INSTANCE,
        .file_view_types = types,
    };
    const pxsys_native_app_t native = {
        .struct_size = sizeof(native), .identity = descriptor.identity,
        .context = viewer, .create = app_create, .start = test_view_event,
        .foreground = test_view_visibility, .background = test_view_visibility,
        .event = test_view_event, .back = test_view_back,
        .stop = app_stop, .destroy = test_view_destroy,
    };
    assert(pxsys_app_registry_register(pxsys_standard_system_apps(f->system), &descriptor) == PXSYS_STATUS_OK);
    assert(pxsys_native_runtime_register_app(pxsys_standard_system_native_runtime(f->system), &native)
           == PXSYS_STATUS_OK);
    return descriptor.identity;
}

static size_t test_view_files(void* context, const char* path,
                              pxsys_reference_file_entry_t* out, size_t capacity) {
    (void)context;
    if (*path || capacity < 2) return 0;
    out[0] = (pxsys_reference_file_entry_t){.name = "a.MP4", .path = "/a.MP4"};
    out[1] = (pxsys_reference_file_entry_t){.name = "b.avi", .path = "/b.avi"};
    return 2;
}

static void check_file_view(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    file_preferences_t preferences = {0};
    test_viewer_t player = {0}, alternate = {0};
    const pxsys_app_identity_t player_id = add_test_viewer(
        f, "test.player", PXSYS_FILE_VIEW_MP4 | PXSYS_FILE_VIEW_AVI, &player);
    const pxsys_app_identity_t alternate_id = add_test_viewer(
        f, "test.alternate", PXSYS_FILE_VIEW_MP4, &alternate);
    ui->file_manager_context = &preferences;
    ui->file_list = test_view_files;
    ui->file_default_load = test_file_default_load;
    ui->file_default_save = test_file_default_save;
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    assert(ui->file_entry_count == 2 && preferences.loads == 0);

    assert(open_file(ui, &ui->file_entries[0], false, 0) == PXSYS_STATUS_PENDING);
    lv_obj_t* candidate = control(ui->app_dialog, file_open_choice_clicked, NULL);
    assert(candidate && preferences.loads == 1);
    lv_obj_t* checkbox = lv_obj_get_child(lv_obj_get_parent(candidate), 1);
    assert(lv_obj_has_class(checkbox, &lv_checkbox_class));
    lv_obj_add_state(checkbox, LV_STATE_CHECKED);
    click(candidate);
    assert(player.calls + alternate.calls == 1 && preferences.saves == 1);
    test_viewer_t* selected = player.calls ? &player : &alternate;
    assert(!strcmp(selected->path, "/a.MP4") && !strcmp(selected->mime, "video/mp4"));

    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    assert(open_file(ui, &ui->file_entries[0], false, 0x123456789ULL) == PXSYS_STATUS_OK);
    assert(selected->epoch == 0x123456789ULL);
    assert(selected->calls == 2 && selected->deliveries == 1);
    assert(preferences.saves == 1 && ui->app_dialog == NULL);
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(open_file(ui, &ui->file_entries[0], true, 0) == PXSYS_STATUS_PENDING);
    click(control(ui->app_dialog, file_clear_default_clicked, NULL));
    assert(!preferences.key.app_id[0] && preferences.saves == 2);
    const unsigned player_calls = player.calls;
    assert(open_file(ui, &ui->file_entries[1], true, 7) == PXSYS_STATUS_PENDING);
    assert(ui->app_dialog && player.calls == player_calls);
    page_close_dialogs(ui);
    pxsys_reference_file_entry_t pdf = {.name = "book.pdf", .path = "/book.pdf"};
    assert(open_file(ui, &pdf, false, 7) == PXSYS_STATUS_NOT_FOUND && !ui->app_dialog);
    strcpy(preferences.key.app_id, "removed.player");
    assert(open_file(ui, &ui->file_entries[0], false, 7) == PXSYS_STATUS_PENDING);
    page_close_dialogs(ui);
    assert(open_file(ui, &ui->file_entries[1], false, 7) == PXSYS_STATUS_OK);
    assert(player.epoch == 7 && !ui->app_dialog && preferences.saves == 2);
    assert(player.calls == player_calls + 1 && !strcmp(player.path, "/b.avi"));
    assert(!strcmp(player.mime, "video/x-msvideo"));
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(pxsys_native_runtime_unregister_app(pxsys_standard_system_native_runtime(f->system), &player_id)
           == PXSYS_STATUS_OK);
    assert(pxsys_native_runtime_unregister_app(pxsys_standard_system_native_runtime(f->system), &alternate_id)
           == PXSYS_STATUS_OK);
    assert(pxsys_app_registry_unregister(pxsys_standard_system_apps(f->system), &player_id) == PXSYS_STATUS_OK);
    assert(pxsys_app_registry_unregister(pxsys_standard_system_apps(f->system), &alternate_id) == PXSYS_STATUS_OK);
    ui->file_manager_context = NULL;
    ui->file_list = files;
    ui->file_default_load = NULL;
    ui->file_default_save = NULL;
}

static void check_dynamic_apps(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(open_role(ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    if (ui->list_windowed) scroll_to(f, NULL, 4 * ui->list_metrics.height);
    lv_obj_t* row = app_row(ui, ui->content, "test.app-08");
    assert(row != NULL);
    int32_t saved_y = scroll_to(f, row, 137);
    uint32_t key = navigation_object_key(ui->content, row);
    unsigned moved = f->order[8];
    memmove(&f->order[1], &f->order[0], 8 * sizeof(f->order[0]));
    f->order[0] = moved;
    pxsys_reference_lvgl_refresh_apps(ui);
    assert(lv_obj_get_scroll_y(ui->content) == saved_y);
    /* The reordered app may now be outside a touch viewport's row pool. */
    if (ui->list_windowed) scroll_to(f, NULL, 0);
    row = app_row(ui, ui->content, "test.app-08");
    assert(row != NULL && navigation_object_key(ui->content, row) == key);
    if (f->group != NULL) assert(lv_group_get_focused(f->group) == row);
    /* Remove the focused identity and shrink the list below the saved viewport. */
    memmove(&f->order[0], &f->order[1], (TEST_ITEMS - 1) * sizeof(f->order[0]));
    f->app_count = 1;
    pxsys_reference_lvgl_refresh_apps(ui);
    settle(ui);
    assert(app_row(ui, ui->content, "test.app-08") == NULL);
    assert(navigation_find_focus(ui->content, ui->content, key) == NULL);
    const int32_t scroll_y = lv_obj_get_scroll_y(ui->content);
    /* LVGL reports a negative bottom distance when all content fits. */
    const int32_t max_scroll_y = LV_MAX(0, scroll_y + lv_obj_get_scroll_bottom(ui->content));
    assert(scroll_y >= 0 && scroll_y == LV_MIN(saved_y, max_scroll_y));
    if (f->group != NULL) {
        lv_obj_t* focused = lv_group_get_focused(f->group);
        assert(focused == NULL || (lv_obj_is_valid(focused) &&
               object_is_within(focused, navigation_page_root(ui))));
    }
    click(header_back(ui));
}

static void release_test_app_icon(void* context) {
    fixture_t* f = context;
    ++f->released_icons;
}

static bool resolve_test_app_icon(void* context, const pxsys_app_descriptor_t* app,
                                  pxsys_reference_lvgl_app_icon_t* icon) {
    fixture_t* f = context;
    assert(strncmp(app->identity.app_id.data, "test.app-", 9) == 0);
    *icon = (pxsys_reference_lvgl_app_icon_t){
        &launcher_gear_image, release_test_app_icon, f
    };
    ++f->loaded_icons;
    return true;
}

static void record_app_icon_damage(lv_event_t* event) {
    const lv_area_t* area = lv_event_get_param(event);
    int32_t* max_width = lv_event_get_user_data(event);
    const int32_t width = lv_area_get_width(area);
    if (width > *max_width) *max_width = width;
}

static bool app_storage_sample(void* context, const char* identity, uint64_t* size, bool* done) {
    fixture_t* f = context;
    if (!size && !done) {
        ++f->data_scan_closes;
        return true;
    }
    if (identity) {
        assert(strcmp(identity, "test.app-79") == 0);
        ++f->data_scan_starts;
    }
    *done = identity == NULL;
    *size = *done ? 321 : 20;
    return true;
}

static void check_large_app_list(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    pxsys_app_registry_t* registry = pxsys_standard_system_apps(f->system);
    for (unsigned i = 0; i < TEST_APP_ITEMS; ++i) f->order[i] = i;
    f->app_count = TEST_APP_ITEMS;
    for (unsigned i = 0; i < TEST_APP_ITEMS; i += TEST_APP_ITEMS - 1u) {
        char id[32];
        snprintf(id, sizeof(id), "test.app-%02u", i);
        pxsys_app_descriptor_t app = {
            .struct_size = sizeof(app),
            .identity.app_id = pxsys_string_from_cstr(id),
            .display_name = pxsys_string_from_cstr(id),
            .version = pxsys_string_from_cstr("1.0"),
            .runtime_id = pxsys_string_from_cstr(PXSYS_NATIVE_RUNTIME_ID),
            .flags = PXSYS_APP_FLAG_ENABLED,
        };
        assert(pxsys_app_registry_register(registry, &app) == PXSYS_STATUS_OK);
    }
    ui->resolve_app_icon = resolve_test_app_icon;
    ui->app_data_size = app_storage_sample;
    ui->app_icon_context = f;
    assert(open_role(ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    assert(ui->managed_app_count == TEST_APP_ITEMS);
    assert(lv_obj_get_child_count(ui->managed_app_rows) ==
           (f->group ? TEST_APP_ITEMS : list_visible_capacity(ui)));
    assert(f->loaded_icons == 0);
    assert(lv_timer_get_paused(ui->managed_icon_timer));
    lv_refr_now(lv_obj_get_display(ui->content));
    assert(!lv_timer_get_paused(ui->managed_icon_timer));
    assert(f->loaded_icons == 0);
    lv_obj_scroll_to_y(ui->content, 0, LV_ANIM_OFF);
    lv_obj_update_layout(ui->content);
    lv_obj_t* first = app_row(ui, ui->content, "test.app-00");
    assert(first != NULL);
    /* One icon should only dirty its own part of the row. */
    lv_display_t* display = lv_obj_get_display(first);
    int32_t max_icon_damage_width = 0;
    lv_display_add_event_cb(display, record_app_icon_damage, LV_EVENT_INVALIDATE_AREA,
                            &max_icon_damage_width);
    assert(load_managed_app_icon(ui, 0));
    assert(lv_display_remove_event_cb_with_user_data(display, record_app_icon_damage,
                                                      &max_icon_damage_width) == 1);
    assert(max_icon_damage_width > 0 && max_icon_damage_width < lv_obj_get_width(first));
    for (unsigned i = 0; i < 8; ++i) settle(ui);
    lv_obj_t* last = app_row(ui, ui->content, "test.app-79");
    assert((last != NULL) == (f->group != NULL));
    assert(lv_obj_get_child_count(first) == 1);
    if (last) assert(lv_obj_get_child_count(last) == 0);
    lv_obj_scroll_to_y(ui->content, lv_obj_get_scroll_bottom(ui->content), LV_ANIM_OFF);
    for (unsigned i = 0; i < 8; ++i) settle(ui);
    last = app_row(ui, ui->content, "test.app-79");
    assert(last && (first == last || lv_obj_get_child_count(first) == 0));
    assert(lv_obj_get_child_count(last) == 1);
    assert(f->loaded_icons == 2);
    const managed_app_icon_t* last_icon =
        &ui->managed_icons[(TEST_APP_ITEMS - 1u) % ui->managed_icon_capacity];
    assert(last_icon->row_index == TEST_APP_ITEMS && last_icon->icon.source != NULL);
    /* A downscaled icon can release its original source before the row is evicted. */
    const bool last_icon_rasterized = last_icon->icon.source != &launcher_gear_image;
    assert(f->released_icons == (last_icon_rasterized ? 2u : 1u));
    assert(!f->data_scan_starts);
    const int32_t saved_y = lv_obj_get_scroll_y(ui->content);
    click(last);
    assert(ui->active_page == REFERENCE_PAGE_APP_DETAIL && strcmp(ui->pending_identity, "test.app-79") == 0);
    assert(!ui->managed_app_rows && !ui->managed_icons && !ui->managed_icon_timer);
    settle(ui);
    assert(f->data_scan_starts == 1 && ui->app_data_timer);
    click(header_back(ui));
    assert(!ui->app_data_timer && f->data_scan_closes == 1);
    settle(ui);
    assert(lv_obj_get_scroll_y(ui->content) == saved_y);
    click(app_row(ui, ui->content, "test.app-79"));
    settle(ui);
    settle(ui);
    char expected[96];
    snprintf(expected, sizeof(expected), "%s  321 B", translated(ui, "settings.apps.data_size", "Private storage"));
    assert(has_label(ui->content, expected));
    assert(!ui->app_data_timer && f->data_scan_starts == 2 && f->data_scan_closes == 2);
    click(header_back(ui));
    ui->app_data_size = NULL;
    click(header_back(ui));
    assert(f->released_icons == f->loaded_icons);
    assert(ui->managed_apps == NULL && ui->managed_icon_timer == NULL);
}
static bool has_label(lv_obj_t* root, const char* text) {
    if (root == NULL) return false;
    if (lv_obj_has_class(root, &lv_label_class) && !strcmp(lv_label_get_text(root), text))
        return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
        if (has_label(lv_obj_get_child(root, (int32_t)i), text)) return true;
    return false;
}

static void check_shade_level_layout(fixture_t* f, bool landscape) {
    pxsys_reference_lvgl_t* ui = f->ui;
    const pxsys_locale_snapshot_t original = ui->locale;
    pxsys_locale_snapshot_t chinese;
    assert(pxsys_locale_snapshot_init(&chinese, pxsys_string_from_cstr("zh-CN")) ==
           PXSYS_STATUS_OK);
    pxsys_locale_service_t* locale = pxsys_standard_system_locale(f->system);
    assert(pxsys_locale_service_update(locale, &chinese) == PXSYS_STATUS_OK);
    build_notification_shade(ui, 256);
    assert(ui->notification_shade != NULL);
    lv_obj_update_layout(ui->notification_shade);
    lv_obj_t* volume = ui->notification_volume;
    lv_obj_t* brightness = ui->notification_brightness;
    assert(has_label(volume, "音量") && has_label(brightness, "亮度"));
    if (landscape) {
        assert(lv_obj_get_y(volume) == lv_obj_get_y(brightness));
        assert(lv_obj_get_x(volume) + lv_obj_get_width(volume) < lv_obj_get_x(brightness));
    } else {
        assert(lv_obj_get_x(volume) == lv_obj_get_x(brightness));
        assert(lv_obj_get_y(volume) + lv_obj_get_height(volume) < lv_obj_get_y(brightness));
    }
    close_notification_shade(ui);
    assert(pxsys_locale_service_update(locale, &original) == PXSYS_STATUS_OK);
}

static lv_indev_data_t shade_pointer_sample;

static void read_shade_pointer(lv_indev_t* device, lv_indev_data_t* data) {
    (void)device;
    data->point = shade_pointer_sample.point;
    data->state = shade_pointer_sample.state;
}

static void shade_test_touch(lv_indev_t* device, int32_t x, int32_t y,
                             lv_indev_state_t state) {
    shade_pointer_sample.point = (lv_point_t){x, y};
    shade_pointer_sample.state = state;
    lv_indev_read(device);
}

static void check_shade_switch_tap(lv_indev_t* device, lv_obj_t* button,
                                   unsigned* changes) {
    assert(button != NULL);
    lv_obj_scroll_to_view(button, LV_ANIM_OFF);
    lv_obj_update_layout(button);
    lv_area_t area;
    lv_obj_get_coords(button, &area);
    const int32_t x = (area.x1 + area.x2) / 2;
    const int32_t y = (area.y1 + area.y2) / 2;
    const unsigned before = *changes;
    shade_test_touch(device, x, y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(device, x + 16, y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(device, x + 16, y, LV_INDEV_STATE_RELEASED);
    assert(*changes == before);
    shade_test_touch(device, x, y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(device, x + 2, y + 1, LV_INDEV_STATE_RELEASED);
    assert(*changes == before + 1);
}

static void check_shade_button_taps(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    const pxsys_theme_snapshot_t original = ui->theme;
    const pxsys_system_status_snapshot_t original_status = ui->system_status;
    pxsys_system_status_snapshot_t status = original_status;
    status.bluetooth_supported = 1;
    pxsys_system_status_service_t* service = pxsys_standard_system_status(f->system);
    assert(pxsys_system_status_service_update(service, &status) == PXSYS_STATUS_OK);
    lv_indev_set_read_cb(f->device, read_shade_pointer);
    build_notification_shade(ui, 256);
    check_shade_switch_tap(f->device, ui->shade_toggles[0].button, &f->toggle_changes);
#if PXSYS_REFERENCE_UI_WIFI
    check_shade_switch_tap(f->device, ui->shade_radios[0].button, &f->network_changes);
#endif
    lv_obj_t* theme = control(ui->notification_content, quick_theme_clicked, NULL);
    assert(has_label(theme, "Light mode") && control(theme, appearance_light_draw, NULL));
    assert(control(ui->notification_brightness, shade_sun_draw, NULL));
    lv_obj_scroll_to_view(theme, LV_ANIM_OFF);
    lv_obj_update_layout(theme);
    lv_area_t area;
    lv_area_t viewport;
    lv_obj_t* body = ui->notification_content;
    lv_obj_get_coords(theme, &area);
    lv_obj_get_coords(body, &viewport);
    const int32_t partial_scroll = lv_obj_get_scroll_y(body) -
                                   (viewport.y2 - area.y2 + 8);
    assert(partial_scroll >= 0);
    lv_obj_scroll_to_y(body, partial_scroll, LV_ANIM_OFF);
    lv_obj_get_coords(theme, &area);
    const int32_t x = (area.x1 + area.x2) / 2;
    const int32_t y = (area.y1 + area.y2) / 2;
    assert(area.y2 > viewport.y2 && y < viewport.y2);
    shade_test_touch(f->device, x, y, LV_INDEV_STATE_PRESSED);
    lv_tick_inc(400);
    lv_anim_refr_now();
    assert(lv_obj_get_scroll_y(body) == partial_scroll);
    for (int32_t dx = 3; dx <= 24; dx += 3)
        shade_test_touch(f->device, x + dx, y, LV_INDEV_STATE_PRESSED);
    for (int32_t dx = 21; dx >= 0; dx -= 3)
        shade_test_touch(f->device, x + dx, y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(f->device, x, y, LV_INDEV_STATE_RELEASED);
    assert(ui->theme.generation == original.generation);
    lv_indev_t* keypad = lv_indev_create();
    assert(keypad != NULL);
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_obj_send_event(theme, LV_EVENT_FOCUSED, keypad);
    lv_tick_inc(400);
    lv_anim_refr_now();
    assert(lv_obj_get_scroll_y(body) > partial_scroll);
    lv_obj_get_coords(theme, &area);
    const int32_t visible_y = (area.y1 + area.y2) / 2;
    shade_test_touch(f->device, x, visible_y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(f->device, x + 24, visible_y, LV_INDEV_STATE_RELEASED);
    assert(ui->theme.generation == original.generation);

    shade_test_touch(f->device, x, visible_y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(f->device, x + 2, visible_y + 1, LV_INDEV_STATE_RELEASED);
    assert(ui->theme.effective_scheme != original.effective_scheme);
    assert(ui->notification_shade_open);

    theme = control(ui->notification_content, quick_theme_clicked, NULL);
    assert(has_label(theme, "Dark mode") && control(theme, appearance_dark_draw, NULL));
    lv_obj_send_event(theme, LV_EVENT_CLICKED, keypad);
    assert(ui->theme.effective_scheme == original.effective_scheme);
    theme = control(ui->notification_content, quick_theme_clicked, NULL);
    assert(has_label(theme, "Light mode") && control(theme, appearance_light_draw, NULL));
    lv_indev_delete(keypad);

    lv_obj_t* settings = control(ui->notification_panel, shade_settings_clicked, NULL);
    assert(settings != NULL);
    lv_obj_update_layout(settings);
    lv_obj_get_coords(settings, &area);
    const int32_t gear_x = (area.x1 + area.x2) / 2;
    const int32_t gear_y = (area.y1 + area.y2) / 2;
    shade_test_touch(f->device, gear_x, gear_y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(f->device, gear_x - 16, gear_y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(f->device, gear_x - 16, gear_y, LV_INDEV_STATE_RELEASED);
    assert(ui->notification_shade_open);
    shade_test_touch(f->device, gear_x, gear_y, LV_INDEV_STATE_PRESSED);
    shade_test_touch(f->device, gear_x, gear_y, LV_INDEV_STATE_RELEASED);
    assert(!ui->notification_shade_open);

    assert(pxsys_theme_service_update(pxsys_standard_system_theme(f->system),
                                      &original) == PXSYS_STATUS_OK);
    assert(pxsys_system_status_service_update(service, &original_status) == PXSYS_STATUS_OK);
    lv_indev_set_read_cb(f->device, read_device);
}

static void check_shade_regrab(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);
    lv_indev_set_read_cb(f->device, read_shade_pointer);
    build_notification_shade(ui, 192);
    lv_obj_update_layout(ui->notification_shade);
    const int32_t x = ui->display.width / 2;
    const int32_t y = ui->notification_shade_height / 3;
    settle_notification_shade(ui, 0);
    assert(pxa_lvgl_motion_is_running(&ui->notification_settle_motion));
    lv_obj_update_layout(ui->notification_shade);
    lv_point_t point = {x, y};
    assert(lv_indev_search_obj(ui->notification_shade, &point) == ui->notification_gesture_surface);
    shade_test_touch(f->device, x, y, LV_INDEV_STATE_PRESSED);
    assert(!pxa_lvgl_motion_is_running(&ui->notification_settle_motion));
    assert(ui->notification_drag_origin == 192 && ui->notification_dragging);
    shade_test_touch(f->device, x, y + 16, LV_INDEV_STATE_PRESSED);
    assert(ui->notification_progress > 192);
    shade_test_touch(f->device, x, y + 16, LV_INDEV_STATE_RELEASED);
    settle(ui);
    assert(ui->notification_applied_progress == 256);
    assert(lv_indev_search_obj(ui->notification_shade, &point) != ui->notification_gesture_surface);
    notification_shade_progress_set(ui, 255);
    settle_notification_shade(ui, 256);
    lv_tick_inc(16);
    lv_anim_refr_now();
    assert(ui->notification_applied_progress == 256);
    assert(!pxa_lvgl_motion_is_running(&ui->notification_settle_motion));
    close_notification_shade(ui);
    lv_indev_set_read_cb(f->device, read_device);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
}

static void check_lock_retraction(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(pxsys_reference_lvgl_set_locked(ui, true) == PXSYS_STATUS_OK);
    lock_gesture_set(ui, 8);
    lock_return(ui);
    lv_tick_inc(16);
    lv_anim_refr_now();
    assert(ui->locked && ui->lock_gesture_progress == 0);
    assert(!pxa_lvgl_motion_is_running(&ui->lock_return_motion));
    assert(pxsys_reference_lvgl_set_locked(ui, false) == PXSYS_STATUS_OK);
}

static void check_landscape_shade(lv_display_t* display) {
    fixture_t fixture;
    lv_display_set_resolution(display, 854, 480);
    create(&fixture, display, false, LV_INDEV_TYPE_POINTER);
    pxsys_reference_lvgl_t* ui = fixture.ui;
    ui->display.density_dpi = 240;
    build_notification_shade(ui, 256);
    lv_obj_update_layout(ui->notification_shade);
    lv_obj_t* wifi = lv_obj_get_child(ui->notification_content, 0);
    assert(wifi && ui->notification_volume && ui->notification_brightness);
    lv_area_t network, volume, brightness;
    lv_obj_get_coords(wifi, &network);
    lv_obj_get_coords(ui->notification_volume, &volume);
    lv_obj_get_coords(ui->notification_brightness, &brightness);
    assert(network.x1 == volume.x1 && network.y2 < volume.y1);
    assert(volume.y1 == brightness.y1 && volume.y2 == brightness.y2);
    assert(volume.x2 < brightness.x1 && network.x2 - brightness.x2 <= 1);
    destroy(&fixture);
}

static void check_connected_wifi(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    pxsys_system_status_service_t* service = pxsys_standard_system_status(f->system);
    pxsys_system_status_snapshot_t before = {.struct_size = sizeof(before)};
    assert(pxsys_system_status_service_get(service, &before) == PXSYS_STATUS_OK);
    lv_obj_t* page = ui->content;
    lv_obj_t* wifi_row = control(page, wifi_settings_clicked, NULL);
    assert(wifi_row != NULL);
    lv_obj_t* toggle = control(wifi_row, network_switch_changed, NULL);
    assert(toggle != NULL && lv_obj_has_state(toggle, LV_STATE_CHECKED));
    const int32_t scroll_y = scroll_to(f, wifi_row, 34);
    assert(scroll_y > 0);
    const unsigned retired_trees = f->retired_trees;
    pxsys_system_status_snapshot_t connected = before;
    connected.wifi_connected = 1;
    assert(pxsys_system_status_service_update(service, &connected) == PXSYS_STATUS_OK);
    settle(ui);
    assert(ui->content == page && f->retired_trees == retired_trees);
    assert(lv_obj_get_scroll_y(page) == scroll_y);
    if (f->group != NULL) assert(lv_group_get_focused(f->group) == wifi_row);
    assert(has_label(wifi_row, translated(ui, "settings.wifi", "Wi-Fi")));
    assert(has_label(wifi_row, "Studio LAN"));
    lv_obj_t* icon = lv_obj_get_child(wifi_row, 0);
    assert(icon == ui->wifi_live_icon && control(icon, live_wifi_icon_event, NULL) == icon);
    build_notification_shade(ui, 256);
    assert(has_label(ui->notification_content, "Studio LAN"));
    close_notification_shade(ui);
    pxsys_system_status_snapshot_t off = before;
    off.wifi_enabled = 0;
    assert(pxsys_system_status_service_update(service, &off) == PXSYS_STATUS_OK);
    settle(ui);
    assert(ui->content == page && f->retired_trees == retired_trees);
    assert(has_label(wifi_row, translated(ui, "state.off", "Off")));
    assert(!lv_obj_has_state(toggle, LV_STATE_CHECKED));
    assert(pxsys_system_status_service_update(service, &before) == PXSYS_STATUS_OK);
    settle(ui);
    assert(ui->content == page && f->retired_trees == retired_trees);
    assert(has_label(wifi_row, translated(ui, "state.on", "On")));
    assert(lv_obj_has_state(toggle, LV_STATE_CHECKED));

    off.wifi_supported = 0;
    off.network_type = PXSYS_NETWORK_NONE;
    assert(pxsys_system_status_service_update(service, &off) == PXSYS_STATUS_OK);
    settle(ui);
    assert(f->retired_trees == retired_trees + 1);
    assert(control(ui->content, wifi_settings_clicked, NULL) == NULL);
    assert(pxsys_system_status_service_update(service, &before) == PXSYS_STATUS_OK);
    settle(ui);
    assert(control(ui->content, wifi_settings_clicked, NULL) != NULL);
}

static void check_saved_wifi_selection(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    f->wifi_test_switch = true;
    ui->wifi_scan_start = wifi_scan_start;
    ui->wifi_scan_on_open = wifi_scan_open;
    ui->wifi_details = wifi_details;
    show_wifi_networks(ui);
    settle(ui);
    assert(f->wifi_opens == 1 && f->wifi_scans == 0 && ui->wifi_network_count == 2);
    ui->wifi_join_target = wifi_join_target;
    f->wifi_joining = "Saved secure";
    lv_tick_inc(350);
    status_refresh_poll(ui->status_refresh_timer);
    settle(ui);
    assert(!strcmp(ui->wifi_join_ssid, "Saved secure") && ui->wifi_status_icon != NULL);
    assert(has_label(ui->content, translated(ui, "settings.wifi.connecting", "Connecting…")));
    assert(!has_label(ui->wifi_network_list, "Saved secure"));
    lv_obj_t* list_during_join = ui->wifi_network_list;
    lv_tick_inc(350);
    status_refresh_poll(ui->status_refresh_timer);
    assert(ui->wifi_network_list == list_during_join);
    f->wifi_joining = NULL;
    lv_tick_inc(350);
    status_refresh_poll(ui->status_refresh_timer);
    settle(ui);
    assert(!ui->wifi_join_ssid[0] && has_label(ui->wifi_network_list, "Saved secure"));
    ui->wifi_join_target = NULL;
    ui->wifi_join_status = wifi_join_status;
    f->wifi_failure = (pxsys_reference_wifi_failure_t){
        .ssid = "Failed hotspot", .reason = PXSYS_WIFI_FAILURE_ASSOCIATION, .driver_code = 203};
    lv_tick_inc(350);
    status_refresh_poll(ui->status_refresh_timer);
    settle(ui);
    char expected[160];
    snprintf(expected, sizeof(expected), "%s (203)", translated(ui, "settings.wifi.failure.association",
                                                               "Could not establish a link with the access point."));
    assert(has_label(ui->content, "Failed hotspot") && has_label(ui->content, expected));
    lv_obj_t* unchanged = ui->wifi_network_list;
    lv_tick_inc(350);
    status_refresh_poll(ui->status_refresh_timer);
    assert(ui->wifi_network_list == unchanged);
    f->wifi_failure = (pxsys_reference_wifi_failure_t){0};
    lv_tick_inc(350);
    status_refresh_poll(ui->status_refresh_timer);
    settle(ui);
    assert(!has_label(ui->content, "Failed hotspot"));
    ui->wifi_join_status = NULL;
    click(control(ui->content, wifi_details_clicked, NULL));
    assert(ui->app_dialog && has_label(ui->app_dialog, "Studio LAN"));
    assert(has_label(ui->app_dialog, "5 GHz") && has_label(ui->app_dialog, "192.0.2.2"));
    assert(has_label(ui->app_dialog, "WPA2-Personal"));
    click(ui->app_dialog);
    settle(ui);
    click(control(ui->wifi_network_list, wifi_details_clicked, NULL));
    assert(ui->app_dialog && has_label(ui->app_dialog, "Saved secure") && f->wifi_saved_joins == 0);
    assert(has_label(ui->app_dialog, "02:00:00:00:00:01") && has_label(ui->app_dialog, "2.4 GHz"));
    assert(has_label(ui->app_dialog, "-51 dBm") && !has_label(ui->app_dialog, "IPv4"));
    click(ui->app_dialog);
    settle(ui);
    click(control(navigation_page_root(ui), wifi_scan_clicked, NULL));
    assert(ui->wifi_scan_state == PXSYS_REFERENCE_WIFI_SCANNING);
    assert(has_label(ui->wifi_network_list, "Saved secure"));
    settle(ui);
    assert(f->wifi_scans == 1 && ui->wifi_network_count == 2);
    assert(has_label(ui->content, "Studio LAN"));
    lv_obj_t* saved = control(ui->wifi_network_list, wifi_network_clicked, NULL);
    assert(saved != NULL && has_label(saved, "Saved secure"));
    assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(saved, 0), 0),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY)));
    click(saved);
    assert(f->wifi_saved_joins == 1 && f->wifi_password_joins == 0);
    assert(ui->wifi_input_stage == 0 && f->wifi_scans == 1);
    assert(control(ui->wifi_network_list, wifi_network_clicked, NULL) == saved);
    f->wifi_reject_join = true;
    click(saved);
    assert(f->wifi_saved_joins == 2 && ui->wifi_input_stage == 0 && f->wifi_scans == 1);
    f->wifi_ssid = "Saved secure";
    rebuild(ui);
    assert(has_label(ui->content, translated(ui, "state.connected", "Connected")));
    lv_obj_t* list = ui->wifi_network_list;
    assert(ui->wifi_live_icon != NULL && !has_label(list, "Saved secure"));
    assert(has_label(control(ui->content, wifi_details_clicked, NULL), "Saved secure"));
    lv_obj_t* last = lv_obj_get_child(list, -1);
    lv_obj_t* new_network = control(last, wifi_network_clicked, NULL);
    assert(new_network != NULL && has_label(new_network, "New secure"));
    click(new_network);
    assert(ui->wifi_input_stage == 2 && ui->wifi_password_input != NULL);
    lv_textarea_set_text(ui->wifi_password_input, "new-password");
    wifi_submit_input(ui);
    assert(f->wifi_password_joins == 1 && f->wifi_scans == 1 && ui->wifi_input_stage == 0);
    f->wifi_test_switch = false;
    f->wifi_ssid = NULL;
    ui->wifi_scan_start = NULL;
    ui->wifi_scan_on_open = NULL;
    ui->wifi_details = NULL;
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    settle(ui);
}
static void check_developer_options(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(open_role(ui, PXSYS_ROLE_DEVICE_INFO) == PXSYS_STATUS_OK);
    settle(ui);
    lv_obj_t* about_header = NULL;
    for (uint32_t i = 0; i < lv_obj_get_child_count(ui->content); ++i) {
        lv_obj_t* child = lv_obj_get_child(ui->content, (int32_t)i);
        if (has_label(child, "0.12.0")) {
            about_header = child;
            break;
        }
    }
    assert(about_header != NULL);
    lv_obj_t* brand = lv_obj_get_child(about_header, 0);
    assert(lv_obj_check_type(brand, &lv_image_class) && lv_image_get_src(brand) == &about_logo_image);
    assert(has_label(ui->content, "Test board") && has_label(ui->content, "Test processor"));
    assert(has_label(ui->content, "1.5 / 4.0 MiB") && has_label(ui->content, "test-2026"));
    assert(!has_label(ui->content, translated(ui, "settings.about.storage.removable", "Removable storage")));
    lv_obj_t* version = control(ui->content, system_version_clicked, NULL);
    if (PXSYS_REFERENCE_UI_HIDE_DEVELOPER_OPTIONS) {
        assert(version != NULL && !has_label(ui->content, translated(ui, "settings.pxadb", "PXADB")));
        for (unsigned i = 0; i < 6; ++i) {
            lv_tick_inc(20);
            click(version);
        }
        assert(!has_label(ui->content, translated(ui, "settings.pxadb", "PXADB")));
        click(version);
    } else {
        assert(version == NULL);
    }
    assert(has_label(ui->content, translated(ui, "settings.pxadb", "PXADB")));
    assert(has_label(ui->content, translated(ui, "settings.pxadb.lan", "Wi-Fi PXADB")));
    assert(!has_label(ui->content, "192.0.2.10:47012"));
    lv_obj_t* lan = performance_toggle(ui->content, &ui->performance_controls[3]);
    assert(lan != NULL);
    lv_obj_add_state(lan, LV_STATE_CHECKED);
    lv_obj_send_event(lan, LV_EVENT_VALUE_CHANGED, NULL);
    assert(has_label(ui->content, "192.0.2.10:47012"));
    assert(has_label(ui->content, "012345"));
    lan = performance_toggle(ui->content, &ui->performance_controls[3]);
    assert(lan != NULL);
    lv_obj_remove_state(lan, LV_STATE_CHECKED);
    lv_obj_send_event(lan, LV_EVENT_VALUE_CHANGED, NULL);
    assert(!has_label(ui->content, "192.0.2.10:47012"));
    click(header_back(ui));
}
static void check_app_identity_display(fixture_t* f) {
    pxsys_reference_managed_app_t app = {0};
    const char* identity = "f51ae392de0ca33cf8721d850d313d00911125b7796f3a456bde9ada789917fa:game-boy-emulator";
    snprintf(app.identity, sizeof(app.identity), "%s", identity);
    snprintf(app.name, sizeof(app.name), "GB/GBC emulator");
    snprintf(app.version, sizeof(app.version), "1.0");
    app.installed = app.enabled = 1;
    assert(open_role(f->ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    f->ui->managed_apps[0] = app;
    click(control(f->ui->content, app_row_clicked, NULL));
    assert(f->ui->active_page == REFERENCE_PAGE_APP_DETAIL && !strcmp(f->ui->pending_identity, identity));
    char expected[160];
    snprintf(expected, sizeof(expected), "%s: game-boy-emulator",
        translated(f->ui, "settings.apps.app_id", "App ID"));
    assert(has_label(f->ui->content, expected));
    snprintf(expected, sizeof(expected), "%s: f51ae392…789917fa",
        translated(f->ui, "settings.apps.signer", "Signing key"));
    assert(has_label(f->ui->content, expected));
    assert(!has_label(f->ui->content, identity));
    click(header_back(f->ui));
    snprintf(app.identity, sizeof(app.identity), "system.settings");
    f->ui->managed_apps[0] = app;
    click(control(f->ui->content, app_row_clicked, NULL));
    snprintf(expected, sizeof(expected), "%s: system.settings",
        translated(f->ui, "settings.apps.app_id", "App ID"));
    assert(has_label(f->ui->content, expected));
    assert(!strcmp(f->ui->pending_identity, "system.settings"));
    click(header_back(f->ui));
    click(header_back(f->ui));
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void check_application_restore_timeline(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    lv_obj_t* app = application_root(ui);
    application_motion_set(ui, 208, 12, -15, 6);
    const uint16_t active = lv_anim_count_running();
    animate_application(ui, LV_SCALE_NONE, 0, 0);
    assert(lv_anim_count_running() == active + 1);
    lv_tick_inc(70);
    lv_anim_refr_now();
    const int32_t scale = lv_obj_get_style_transform_scale_x(app, LV_PART_MAIN);
    assert(scale > 208 && scale < LV_SCALE_NONE);
    assert(application_x_get(app) > 0 && application_x_get(app) < 12);
    assert(application_y_get(app) < 0 && application_y_get(app) > -15);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(lv_obj_get_style_transform_scale_x(app, LV_PART_MAIN) == LV_SCALE_NONE);
    assert(application_x_get(app) == 0 && application_y_get(app) == 0);
    assert(lv_obj_get_style_radius(app, LV_PART_MAIN) == 0);
    assert(ui->application_restore_motion.owner == NULL);
    assert(lv_anim_get(&ui->application_restore_motion, NULL) == NULL);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);
}

#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
static void check_recents_preview_timeline(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    task_preview_t preview = {
        .image = lv_draw_buf_create(20, 12, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO),
        .capture_bounds = {.x = 7, .y = 10, .width = 40, .height = 24},
        .transition_pending = 1,
    };
    assert(preview.image != NULL && ui->task_switcher == NULL);
    ui->task_switcher = lv_obj_create(lv_layer_top());
    lv_obj_t* target = lv_image_create(ui->task_switcher);
    lv_image_set_src(target, preview.image);
    lv_obj_set_pos(target, 64, 65);
    ui->task_transition_target = target;
    ui->task_transition_preview = &preview;
    const uint16_t active = lv_anim_count_running();
    assert(start_task_transition(ui) && lv_anim_count_running() == active + 1);
    lv_obj_set_hidden(target, true);
    lv_obj_t* image = ui->task_transition_image;
    assert(lv_image_get_scale(image) == 512);
    lv_tick_inc(50);
    lv_anim_refr_now();
    assert(lv_obj_get_style_x(image, LV_PART_MAIN) > 7);
    assert(lv_obj_get_style_y(image, LV_PART_MAIN) > 10);
    assert(lv_image_get_scale(image) < 512);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(ui->task_transition_image == NULL && !lv_obj_is_hidden(target));
    assert(!preview.transition_pending && ui->task_transition_motion.owner == NULL);
    assert(lv_anim_get(&ui->task_transition_motion, NULL) == NULL);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);
    lv_obj_delete(ui->task_switcher);
    ui->task_switcher = NULL;
    lv_draw_buf_destroy(preview.image);
}
#endif

static void check_settings_title_motion(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(pxsys_reference_lvgl_animations_enabled(ui));
    lv_obj_t* appearance = control(ui->content, theme_clicked, NULL);
    assert(appearance != NULL);
    const int32_t saved_y = scroll_to(f, appearance, 91);
    click(appearance);
    assert(ui->active_page == REFERENCE_PAGE_APPEARANCE);
    const int32_t start = ui->settings_title_motion.offset;
    assert(start > 0);
    lv_obj_update_layout(ui->content);
    lv_area_t viewport, moving_viewport, title, moving_title;
    lv_obj_get_coords(ui->content, &viewport);
    lv_obj_get_coords(ui->title, &title);
    lv_tick_inc(50);
    (void)lv_timer_handler();
    const int32_t moving = ui->settings_title_motion.offset;
    assert(moving > 0 && moving < start);
    lv_obj_get_coords(ui->content, &moving_viewport);
    assert(lv_area_is_equal(&viewport, &moving_viewport));
    lv_obj_get_coords(ui->title, &moving_title);
    assert(lv_area_is_equal(&title, &moving_title));

    /* A status/theme rebuild on the same page must settle the old motion. */
    rebuild(ui);
    assert(ui->settings_title_motion.offset == 0);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    assert(ui->settings_title_motion.offset < 0);
    assert(lv_obj_get_scroll_y(ui->content) == saved_y);
    appearance = control(ui->content, theme_clicked, NULL);
    assert(lv_group_get_focused(f->group) == appearance);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(ui->settings_title_motion.offset == 0);
    click(appearance);
    assert(ui->settings_title_motion.offset == 0);
    click(header_back(ui));
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);

    click(control(ui->content, input_method_clicked, NULL));
    assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD);
    click(control(ui->content, input_method_manage_clicked, NULL));
    assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD);
    assert(ui->settings_title_motion.offset < 0);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    settle(ui);
    assert(ui->settings_title_motion.offset == 0);

    click(control(ui->content, language_clicked, NULL));
    assert(ui->active_page == REFERENCE_PAGE_LANGUAGE && ui->settings_title_motion.offset > 0);
    assert(has_label(ui->content, "English") && has_label(ui->content, "简体中文"));
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);

}

static void check_page_dialog_motion(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(pxsys_reference_lvgl_animations_enabled(ui));
    assert(open_role(ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    lv_obj_t* row = control(ui->content, app_row_clicked, NULL);
    assert(row != NULL);
    click(row);
    assert(ui->active_page == REFERENCE_PAGE_APP_DETAIL && !ui->app_dialog);
    assert(ui->settings_title_motion.offset > 0);
    lv_obj_t* detail = ui->content;
    show_page_confirm(ui, "Confirm?");
    settle(ui);
    lv_obj_t* confirm = ui->confirm_dialog;
    lv_obj_t* cancel = control(confirm, page_confirm_clicked, NULL);
    assert(confirm && cancel && lv_obj_is_visible(detail));
    click(cancel);
    assert(ui->dismissing_dialog == confirm && !lv_obj_is_clickable(cancel));
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(ui->confirm_dialog == confirm && ui->content == detail);
    settle(ui);
    assert(!ui->confirm_dialog && ui->content == detail);
    rebuild(ui);
    assert(ui->active_page == REFERENCE_PAGE_APP_DETAIL && !ui->app_dialog);
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(ui->active_page == REFERENCE_PAGE_APP_MANAGER && !ui->dismissing_dialog);
    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    row = control(ui->content, file_entry_long_pressed, NULL);
    assert(row != NULL);
    lv_obj_send_event(row, LV_EVENT_LONG_PRESSED, NULL);
    assert(ui->app_dialog != NULL);
    lv_obj_t* panel = lv_obj_get_child(ui->app_dialog, 0);
    assert(lv_obj_get_style_translate_y(panel, LV_PART_MAIN) > 0);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(lv_obj_get_style_translate_y(panel, LV_PART_MAIN) == 0);
    click(ui->app_dialog);
    assert(ui->app_dialog == NULL);
}
#endif

static void check_damped_motion_curve(void) {
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_values(&animation, INT32_MAX, INT32_MIN);
    lv_anim_set_duration(&animation, 150);
    animation.act_time = -3;
    assert(pxa_lvgl_motion_path_critical_damped(&animation) == INT32_MAX);
    int32_t previous = INT32_MAX;
    for (animation.act_time = 0; animation.act_time < 150; animation.act_time += 7) {
        const int32_t value = pxa_lvgl_motion_path_critical_damped(&animation);
        assert(value <= previous && value > INT32_MIN);
        previous = value;
    }
    animation.act_time = 156;
    assert(pxa_lvgl_motion_path_critical_damped(&animation) == INT32_MIN);
    lv_anim_set_values(&animation, -10, 30);
    animation.act_time = 60;
    const int32_t middle = pxa_lvgl_motion_path_critical_damped(&animation);
    assert(middle > -10 && middle < 30);
}

typedef struct {
    pxa_lvgl_motion_t motion;
    int32_t values[3];
    unsigned frames;
    unsigned completions;
    bool redirect_on_frame;
    bool delete_on_frame;
} motion_test_t;

static void motion_test_frame(void* context, const int32_t* values, size_t count) {
    motion_test_t* test = context;
    assert(count == 3);
    memcpy(test->values, values, sizeof(test->values));
    ++test->frames;
    if (test->redirect_on_frame) {
        test->redirect_on_frame = false;
        const int32_t targets[] = {12, -24, 36};
        assert(pxa_lvgl_motion_retarget(&test->motion, targets, 3, 90, lv_anim_path_linear));
    }
    if (test->delete_on_frame) lv_obj_delete(test->motion.owner);
}

static void motion_test_completed(void* context) {
    motion_test_t* test = context;
    ++test->completions;
}

static void check_motion_timeline(void) {
    lv_obj_t* owner = lv_obj_create(lv_screen_active());
    motion_test_t test = {0};
    pxa_lvgl_motion_track_t tracks[] = {{0, 100}, {200, 0}, {-50, 50}};
    pxa_lvgl_motion_spec_t spec = {
        .tracks = tracks, .count = 3, .duration_ms = 100, .easing = lv_anim_path_linear,
        .frame = motion_test_frame, .completed = motion_test_completed, .context = &test,
    };
    const uint16_t existing = lv_anim_count_running();
    assert(pxa_lvgl_motion_start(&test.motion, owner, &spec));
    assert(lv_anim_count_running() == existing + 1 && test.frames == 1);
    tracks[0].to = 500;
    lv_tick_inc(13);
    lv_anim_refr_now();
    lv_tick_inc(37);
    lv_anim_refr_now();
    assert(test.values[0] == 50 && test.values[1] == 100 && test.values[2] == 0);
    const int32_t targets[] = {0, 200, -50};
    const unsigned frames = test.frames;
    assert(pxa_lvgl_motion_retarget(&test.motion, targets, 3, 100, lv_anim_path_linear));
    assert(test.frames == frames && lv_anim_count_running() == existing + 1);
    lv_tick_inc(50);
    lv_anim_refr_now();
    assert(test.values[0] == 25 && test.values[1] == 150 && test.values[2] == -25);
    pxa_lvgl_motion_finish(&test.motion);
    pxa_lvgl_motion_finish(&test.motion);
    assert(test.completions == 1 && memcmp(test.values, targets, sizeof(targets)) == 0);

    assert(pxa_lvgl_motion_start(&test.motion, owner, &spec));
    pxa_lvgl_motion_cancel(&test.motion);
    lv_tick_inc(200);
    lv_anim_refr_now();
    assert(test.completions == 1 && test.values[0] == 0);

    /* A replacement queued by the final frame owns the next completion. */
    spec.duration_ms = 0;
    test.redirect_on_frame = true;
    assert(pxa_lvgl_motion_start(&test.motion, owner, &spec));
    assert(pxa_lvgl_motion_is_running(&test.motion) && test.completions == 1);
    lv_tick_inc(100);
    lv_anim_refr_now();
    assert(test.completions == 2 && test.values[0] == 12 && test.values[1] == -24 && test.values[2] == 36);

    spec.duration_ms = 100;
    assert(pxa_lvgl_motion_start(&test.motion, owner, &spec));
    test.delete_on_frame = true;
    lv_tick_inc(41);
    lv_anim_refr_now();
    assert(test.motion.owner == NULL && !pxa_lvgl_motion_is_running(&test.motion));
    assert(test.completions == 2 && lv_anim_count_running() == existing);
}

int main(void) {
    static uint32_t pixels[480 * 16];
    lv_init();
    check_damped_motion_curve();
    lv_display_t* display = lv_display_create(320, 240);
    lv_display_set_buffers(display, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    check_motion_timeline();
    const int sizes[][2] = {{320, 240}, {240, 320}, {480, 320}};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        lv_display_set_resolution(display, sizes[i][0], sizes[i][1]);
        for (unsigned mode = 0; mode < 3; ++mode) {
            fixture_t f;
            create(&f, display, mode == 1, mode == 0 ? LV_INDEV_TYPE_KEYPAD :
                mode == 1 ? LV_INDEV_TYPE_ENCODER : LV_INDEV_TYPE_POINTER);
#if REFERENCE_BT_SETTINGS
            if (i == 0 && mode == 0) check_bluetooth(&f);
#endif
            check_toast(&f);
            if (i < 2 && mode == 2) check_screenshot(&f);
            if (i == 0 && mode == 2) check_shade_updates(&f);
            if (i < 2 && mode == 2) check_shade_level_layout(&f, i == 0);
            if (i == 0 && mode == 2) check_shade_button_taps(&f);
            if (i == 0 && mode == 2) check_shade_regrab(&f);
            if (i == 0 && mode == 1) {
                check_volume_osd_motion(&f);
                check_lock_retraction(&f);
            }
            check_settings_header(&f);
#if PXA_ENABLE_PERMISSIONS
            if (i == 0 && mode == 2) check_permission_disclosure(&f);
#endif
            check_roles(&f);
            check_subpages(&f);
            check_connected_wifi(&f);
            if (i == 0 && mode == 0) check_saved_wifi_selection(&f);
            if (i == 0 && mode == 0) check_theme_preferences(&f);
            if (i == 0 && mode == 2) check_page_chrome_reuse(&f);
            check_files_and_cache(&f);
            if (i == 0) {
                check_storage_mount(&f);
                check_file_rows(&f);
            }
            if (i == 0 && mode == 0) check_file_view(&f);
            check_dynamic_apps(&f);
            if (i == 0 && mode != 1) check_large_app_list(&f);
            check_app_identity_display(&f);
            check_developer_options(&f);
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
            if (i == 0 && mode == 1) {
                check_application_restore_timeline(&f);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
                check_recents_preview_timeline(&f);
#endif
                check_settings_title_motion(&f);
                check_page_dialog_motion(&f);
            }
#endif
            destroy(&f);
        }
    }
    check_landscape_shade(display);
    lv_deinit();
    puts("Settings navigation: child back, task lifecycle, scroll, controller focus, folders and bounded cache passed");
    return 0;
}

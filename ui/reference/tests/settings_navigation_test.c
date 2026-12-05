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
    unsigned settings_bt_toggles;
    unsigned retired_trees;
    unsigned loaded_icons;
    unsigned released_icons;
    const char* wifi_joining;
    unsigned wifi_opens;
    unsigned wifi_scans;
    unsigned wifi_saved_joins;
    unsigned wifi_password_joins;
    bool wifi_test_switch;
    bool wifi_reject_join;
    const char* wifi_ssid;
} fixture_t;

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
    for (size_t i = 0; i < PXSYS_REFERENCE_DEVICE_FIELD_COUNT; ++i)
        snprintf(values[i], PXSYS_REFERENCE_DEVICE_VALUE_MAX, "Navigation test");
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
static pxsys_status_t record_settings_bt_toggle(void* context, pxsys_toggle_control_t control,
                                                 uint8_t enabled) {
    fixture_t* f = context;
    (void)enabled;
    if (control != PXSYS_TOGGLE_BLUETOOTH) return PXSYS_STATUS_UNSUPPORTED;
    ++f->settings_bt_toggles;
    return PXSYS_STATUS_OK;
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
    system_config.control_context = f;
    system_config.set_toggle = record_settings_bt_toggle;
    pxsys_display_profile_init(&system_config.initial_display,
        lv_display_get_horizontal_resolution(display), lv_display_get_vertical_resolution(display));
    system_config.initial_system_status.wifi_supported = 1;
    system_config.initial_system_status.wifi_enabled = 1;
    system_config.initial_system_status.volume_supported = 1;
    system_config.initial_system_status.brightness_supported = 1;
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
    toast_hide(timer);
    assert(lv_obj_is_hidden(label) && lv_timer_get_paused(timer));
    assert(pxsys_toast_service_post(service, &message) == PXSYS_STATUS_OK);
    assert(ui->toast == label && ui->toast_timer == timer);
    assert(!lv_obj_is_hidden(label) && !lv_timer_get_paused(timer));
    toast_hide(timer);
}
static void check_settings_header(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    assert(ui->page_frame != NULL && lv_obj_get_parent(ui->title) == ui->page_frame);
    lv_obj_update_layout(ui->content);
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
        }
        if (pages[i] == REFERENCE_PAGE_APP_MANAGER) {
            assert(f->app_list_calls == app_list_calls + 1);
            click(control(ui->content, app_row_clicked, NULL));
            lv_obj_t* dialog = ui->app_dialog;
            assert(dialog != NULL);
            if (ui->display.width == 480) {
                lv_obj_t* first = control(dialog, app_action_clicked, NULL);
                lv_obj_t* next = lv_obj_get_child(lv_obj_get_parent(first), 1);
                lv_obj_update_layout(dialog);
                lv_area_t first_area, next_area;
                lv_obj_get_coords(first, &first_area);
                lv_obj_get_coords(next, &next_area);
                assert(first_area.y1 == next_area.y1 && first_area.x2 < next_area.x1);
            }
            pxsys_system_status_snapshot_t status = ui->system_status;
            status.wifi_connected = !status.wifi_connected;
            system_status_changed(ui, &status);
            settle(ui);
            assert(f->retired_trees == deleted + 1 && ui->app_dialog == dialog);
            lv_obj_t* page = ui->content;
            show_page_confirm(ui, "Confirm?");
            assert(ui->confirm_dialog != NULL && lv_obj_is_hidden(dialog));
            click(control(ui->confirm_dialog, page_confirm_clicked, NULL));
            assert(ui->confirm_dialog == NULL && ui->app_dialog == dialog);
            assert(!lv_obj_is_hidden(dialog));
            click(dialog);
            settle(ui);
            assert(ui->app_dialog == NULL && ui->content == page);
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
    assert(lv_obj_is_hidden(lv_obj_get_child(row, 2)));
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
    fixture.state.last_error = PXSYS_STATUS_NO_MEMORY;
    bluetooth_refresh(ui);
    assert(lv_obj_has_state(page->le, LV_STATE_DISABLED) && lv_obj_has_state(page->classic, LV_STATE_DISABLED));
    assert(!page->owned_session && !lv_obj_is_hidden(page->message));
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
    lv_obj_send_event(photo, LV_EVENT_LONG_PRESSED, NULL);
    assert(ui->app_dialog != NULL &&
           !strcmp(ui->file_selected.path, "/sdcard/photo.jpg"));
    assert(control(ui->app_dialog, file_property_action, NULL) != NULL);
    page_close_dialogs(ui);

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
    assert(intent.arguments.size < sizeof(viewer->path) && intent.mime_type.size < sizeof(viewer->mime));
    snprintf(viewer->path, sizeof(viewer->path), "%.*s", (int)intent.arguments.size,
             (const char*)intent.arguments.data);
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

    open_file(ui, &ui->file_entries[0], false, 0);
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
    open_file(ui, &ui->file_entries[0], false, 0);
    assert(selected->calls == 2 && selected->deliveries == 1);
    assert(preferences.saves == 1 && ui->app_dialog == NULL);
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    open_file(ui, &ui->file_entries[0], true, 0);
    click(control(ui->app_dialog, file_clear_default_clicked, NULL));
    assert(!preferences.key.app_id[0] && preferences.saves == 2);
    const unsigned player_calls = player.calls;
    open_file(ui, &ui->file_entries[1], false, 0);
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
    lv_obj_t* row = app_row(ui, ui->content, "test.app-08");
    assert(row != NULL);
    int32_t saved_y = scroll_to(f, row, 137);
    uint32_t key = navigation_object_key(ui->content, row);
    unsigned moved = f->order[8];
    memmove(&f->order[1], &f->order[0], 8 * sizeof(f->order[0]));
    f->order[0] = moved;
    pxsys_reference_lvgl_refresh_apps(ui);
    assert(lv_obj_get_scroll_y(ui->content) == saved_y);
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
    ui->app_icon_context = f;
    assert(open_role(ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    assert(ui->managed_app_count == TEST_APP_ITEMS);
    assert(lv_obj_get_child_count(ui->managed_app_rows) == TEST_APP_ITEMS);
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
    assert(last != NULL);
    assert(lv_obj_get_child_count(first) == 1);
    assert(lv_obj_get_child_count(last) == 0);
    lv_obj_scroll_to_y(ui->content, lv_obj_get_scroll_bottom(ui->content), LV_ANIM_OFF);
    for (unsigned i = 0; i < 8; ++i) settle(ui);
    assert(lv_obj_get_child_count(first) == 0);
    assert(lv_obj_get_child_count(last) == 1);
    assert(f->loaded_icons == 2);
    const managed_app_icon_t* last_icon =
        &ui->managed_icons[(TEST_APP_ITEMS - 1u) % ui->managed_icon_capacity];
    assert(last_icon->row_index == TEST_APP_ITEMS && last_icon->icon.source != NULL);
    /* A downscaled icon can release its original source before the row is evicted. */
    const bool last_icon_rasterized = last_icon->icon.source != &launcher_gear_image;
    assert(f->released_icons == (last_icon_rasterized ? 2u : 1u));
    click(last);
    assert(ui->app_dialog != NULL && strcmp(ui->pending_identity, "test.app-79") == 0);
    page_close_dialogs(ui);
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
    pxsys_system_status_snapshot_t connected = before;
    connected.wifi_connected = 1;
    assert(pxsys_system_status_service_update(service, &connected) == PXSYS_STATUS_OK);
    settle(ui);
    lv_obj_t* wifi_row = control(ui->content, wifi_settings_clicked, NULL);
    assert(wifi_row != NULL && has_label(wifi_row, "Studio LAN"));
    lv_obj_t* icon = lv_obj_get_child(wifi_row, 0);
    assert(icon == ui->wifi_live_icon && control(icon, live_wifi_icon_event, NULL) == icon);
    build_notification_shade(ui, 256);
    assert(has_label(ui->notification_content, "Studio LAN"));
    close_notification_shade(ui);
    assert(pxsys_system_status_service_update(service, &before) == PXSYS_STATUS_OK);
    settle(ui);
    wifi_row = control(ui->content, wifi_settings_clicked, NULL);
    assert(wifi_row != NULL && has_label(wifi_row, translated(ui, "settings.wifi", "Wi-Fi")));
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
    show_app_detail(f->ui, &app);
    assert(f->ui->app_dialog != NULL && !strcmp(f->ui->pending_identity, identity));
    char expected[160];
    snprintf(expected, sizeof(expected), "%s: game-boy-emulator",
        translated(f->ui, "settings.apps.app_id", "App ID"));
    assert(has_label(f->ui->app_dialog, expected));
    snprintf(expected, sizeof(expected), "%s: f51ae392…789917fa",
        translated(f->ui, "settings.apps.signer", "Signing key"));
    assert(has_label(f->ui->app_dialog, expected));
    assert(!has_label(f->ui->app_dialog, identity));
    page_close_dialogs(f->ui);
    snprintf(app.identity, sizeof(app.identity), "system.settings");
    show_app_detail(f->ui, &app);
    snprintf(expected, sizeof(expected), "%s: system.settings",
        translated(f->ui, "settings.apps.app_id", "App ID"));
    assert(has_label(f->ui->app_dialog, expected));
    assert(!strcmp(f->ui->pending_identity, "system.settings"));
    page_close_dialogs(f->ui);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void check_settings_title_motion(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(pxsys_reference_lvgl_animations_enabled(ui));
    lv_obj_t* appearance = control(ui->content, theme_clicked, NULL);
    assert(appearance != NULL);
    const int32_t saved_y = scroll_to(f, appearance, 91);
    click(appearance);
    assert(ui->active_page == REFERENCE_PAGE_APPEARANCE);
    const int32_t start = ui->settings_title_offset;
    assert(start > 0);
    lv_obj_update_layout(ui->content);
    lv_area_t viewport, moving_viewport, title, moving_title;
    lv_obj_get_coords(ui->content, &viewport);
    lv_obj_get_coords(ui->title, &title);
    lv_tick_inc(50);
    (void)lv_timer_handler();
    const int32_t moving = ui->settings_title_offset;
    assert(moving > 0 && moving < start);
    lv_obj_get_coords(ui->content, &moving_viewport);
    assert(lv_area_is_equal(&viewport, &moving_viewport));
    lv_obj_get_coords(ui->title, &moving_title);
    assert(lv_area_is_equal(&title, &moving_title));

    /* A status/theme rebuild on the same page must settle the old motion. */
    rebuild(ui);
    assert(ui->settings_title_offset == 0);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    assert(ui->settings_title_offset < 0);
    assert(lv_obj_get_scroll_y(ui->content) == saved_y);
    appearance = control(ui->content, theme_clicked, NULL);
    assert(lv_group_get_focused(f->group) == appearance);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(ui->settings_title_offset == 0);
    click(appearance);
    assert(ui->settings_title_offset == 0);
    click(header_back(ui));
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);

    click(control(ui->content, input_method_clicked, NULL));
    assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD);
    click(control(ui->content, input_method_manage_clicked, NULL));
    assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_INPUT_METHOD);
    assert(ui->settings_title_offset < 0);
    click(header_back(ui));
    assert(ui->active_page == REFERENCE_PAGE_SETTINGS);
    settle(ui);
    assert(ui->settings_title_offset == 0);
}

static void check_page_dialog_motion(fixture_t* f) {
    pxsys_reference_lvgl_t* ui = f->ui;
    assert(pxsys_reference_lvgl_animations_enabled(ui));
    assert(open_role(ui, PXSYS_ROLE_APP_MANAGER) == PXSYS_STATUS_OK);
    lv_obj_t* row = control(ui->content, app_row_clicked, NULL);
    assert(row != NULL);
    click(row);
    lv_obj_t* detail = ui->app_dialog;
    assert(detail != NULL);
    lv_obj_t* panel = lv_obj_get_child(detail, 0);
    const int32_t entry_offset = lv_obj_get_style_translate_y(panel, LV_PART_MAIN);
    assert(entry_offset > 0);
    lv_tick_inc(50);
    (void)lv_timer_handler();
    const int32_t moving_offset = lv_obj_get_style_translate_y(panel, LV_PART_MAIN);
    assert(moving_offset > 0 && moving_offset < entry_offset);
    assert(lv_obj_get_style_bg_opa(detail, LV_PART_MAIN) == LV_OPA_60);
    settle(ui);
    assert(lv_obj_get_style_translate_y(panel, LV_PART_MAIN) == 0);

    show_page_confirm(ui, "Confirm?");
    settle(ui);
    lv_obj_t* confirm = ui->confirm_dialog;
    lv_obj_t* cancel = control(confirm, page_confirm_clicked, NULL);
    assert(confirm != NULL && cancel != NULL && lv_obj_is_hidden(detail));
    click(cancel);
    assert(ui->dismissing_dialog == confirm && !lv_obj_is_clickable(cancel));
    assert(lv_obj_is_clickable(confirm));
    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(ui->confirm_dialog == confirm && ui->app_dialog == detail);
    settle(ui);
    assert(ui->confirm_dialog == NULL && ui->app_dialog == detail && !lv_obj_is_hidden(detail));

    assert(pxsys_reference_lvgl_back(ui) == PXSYS_STATUS_OK);
    assert(ui->dismissing_dialog == detail);
    lv_tick_inc(80);
    (void)lv_timer_handler();
    assert(lv_obj_get_style_translate_y(panel, LV_PART_MAIN) > 0);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(ui->app_dialog == NULL && ui->dismissing_dialog == NULL);
    click(row);
    assert(lv_obj_get_style_translate_y(lv_obj_get_child(ui->app_dialog, 0), LV_PART_MAIN) == 0);
    click(ui->app_dialog);
    assert(ui->app_dialog == NULL);

    assert(pxsys_reference_lvgl_set_animations_enabled(ui, true) == PXSYS_STATUS_OK);
    click(row);
    assert(ui->app_dialog != NULL);
    rebuild(ui);
    settle(ui);
    assert(ui->app_dialog == NULL && ui->confirm_dialog == NULL && ui->dismissing_dialog == NULL);

    assert(open_role(ui, PXSYS_ROLE_FILE_MANAGER) == PXSYS_STATUS_OK);
    row = control(ui->content, file_entry_long_pressed, NULL);
    assert(row != NULL);
    lv_obj_send_event(row, LV_EVENT_LONG_PRESSED, NULL);
    assert(ui->app_dialog != NULL);
    panel = lv_obj_get_child(ui->app_dialog, 0);
    assert(lv_obj_get_style_translate_y(panel, LV_PART_MAIN) > 0);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(lv_obj_get_style_translate_y(panel, LV_PART_MAIN) == 0);
    click(ui->app_dialog);
    assert(ui->app_dialog == NULL);
}
#endif

int main(void) {
    static uint32_t pixels[480 * 16];
    lv_init();
    lv_display_t* display = lv_display_create(320, 240);
    lv_display_set_buffers(display, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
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
            if (i == 2) check_settings_header(&f);
            check_roles(&f);
            check_subpages(&f);
            check_connected_wifi(&f);
            if (i == 0 && mode == 0) check_saved_wifi_selection(&f);
            check_files_and_cache(&f);
            if (i == 0) check_storage_mount(&f);
            if (i == 0 && mode == 0) check_file_view(&f);
            check_dynamic_apps(&f);
            if (i == 0 && mode == 0) check_large_app_list(&f);
            check_app_identity_display(&f);
            check_developer_options(&f);
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
            if (i == 0 && mode == 1) {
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

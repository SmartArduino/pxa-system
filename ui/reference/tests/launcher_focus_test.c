/* Exercise real LVGL group focus and launcher paging together. */
#undef NDEBUG
#include "../lvgl/src/reference_lvgl.c"
#include <assert.h>

static void* allocate(void* context, size_t bytes) {
    (void)context;
    return malloc(bytes);
}

static void release(void* context, void* memory) {
    (void)context;
    free(memory);
}

static void flush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels) {
    (void)area;
    (void)pixels;
    lv_display_flush_ready(display);
}

typedef struct { size_t live, acquired, released; } icon_counts_t;
static size_t managed_list(void* context, pxsys_reference_managed_app_t* apps,
                           size_t capacity, pxsys_reference_app_filter_t filter) {
    assert(filter == PXSYS_REFERENCE_APPS_ALL);
    if (apps == NULL) return 2;
    assert(capacity >= 2);
    ++*(unsigned*)context;
    memset(apps, 0, 2 * sizeof(*apps));
    strcpy(apps[0].identity, "focus-test-0");
    strcpy(apps[1].identity, "focus-test-1");
    apps[0].installed = apps[1].installed = apps[1].built_in = true;
    return 2;
}
static bool app_action(void* context, const char* identity, pxsys_reference_app_action_t action) {
    (void)context; (void)identity; (void)action;
    assert(!"edit preparation must not perform an app action");
    return false;
}
typedef struct {
    lv_image_dsc_t image;
    icon_counts_t* counts;
    uint32_t pixels[4];
} owned_icon_t;

static void release_icon(void* context) {
    owned_icon_t* icon = context;
    assert(icon->counts->live > 0);
    --icon->counts->live;
    ++icon->counts->released;
    lv_image_cache_drop(&icon->image);
    free(icon);
}

static bool resolve_icon(void* context, const pxsys_app_descriptor_t* app,
                         pxsys_reference_lvgl_app_icon_t* output) {
    (void)app;
    owned_icon_t* icon = calloc(1, sizeof(*icon));
    assert(icon != NULL);
    icon->counts = context;
    ++icon->counts->live;
    ++icon->counts->acquired;
    icon->image.header.magic = LV_IMAGE_HEADER_MAGIC;
    icon->image.header.cf = LV_COLOR_FORMAT_ARGB8888;
    icon->image.header.w = icon->image.header.h = 2;
    icon->image.header.stride = 2 * sizeof(uint32_t);
    icon->image.data_size = sizeof(icon->pixels);
    icon->image.data = (const uint8_t*)icon->pixels;
    *output = (pxsys_reference_lvgl_app_icon_t){
        &icon->image, release_icon, icon};
    return true;
}

#if LV_USE_SNAPSHOT
static void check_launcher_raster(lv_display_t* display, int32_t size) {
    static uint32_t pixels[160 * 96];
    for (unsigned y = 16; y < 80; ++y)
        for (unsigned x = 20; x < 140; ++x)
            pixels[y * 160 + x] = UINT32_C(0xffc08040);
    const lv_image_dsc_t source = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = 160, .h = 96, .stride = 160 * sizeof(uint32_t)},
        .data_size = sizeof(pixels), .data = (const uint8_t*)pixels};
    launcher_item_t item = {.icon = {.source = &source}};
    item.icon_marker = lv_obj_create(lv_display_get_layer_top(display));
    style_plain(item.icon_marker);
    lv_obj_set_size(item.icon_marker, size, size);
    lv_obj_t* image = lv_image_create(item.icon_marker);
    lv_obj_set_size(image, LV_PCT(100), LV_PCT(100));
    lv_image_set_src(image, &source);
    lv_image_set_inner_align(image, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_center(image);
    lv_draw_buf_t* original = lv_snapshot_take(image, LV_COLOR_FORMAT_ARGB8888);
    assert(original != NULL && lv_image_get_scale(image) < LV_SCALE_NONE);
    rasterize_icon(image, &item.icon, NULL);
    assert(item.icon.source != &source && lv_image_get_scale(image) == LV_SCALE_NONE);
    lv_draw_buf_t* raster = lv_snapshot_take(image, LV_COLOR_FORMAT_ARGB8888);
    assert(raster != NULL && raster->header.w == (uint32_t)size &&
           raster->header.h == (uint32_t)size);
    for (uint32_t y = 0; y < raster->header.h; ++y)
        assert(memcmp(lv_draw_buf_goto_xy(original, 0, y),
                      lv_draw_buf_goto_xy(raster, 0, y), (size_t)size * sizeof(uint32_t)) == 0);
    lv_draw_buf_destroy(original);
    lv_draw_buf_destroy(raster);
    lv_obj_delete(item.icon_marker);
    item.icon.release(item.icon.release_context);
}
#endif

static void focus_tile(pxsys_reference_lvgl_t* ui, lv_obj_t* tile,
                       uint16_t page) {
    lv_group_focus_obj(tile);
    /* The board adapter makes this call after changing group focus. */
    lv_obj_scroll_to_view_recursive(tile, LV_ANIM_OFF);
    lv_tick_inc(500);
    (void)lv_timer_handler();
    lv_obj_update_layout(ui->content);
    assert(ui->launcher_page == page);
    assert(lv_obj_get_scroll_x(ui->content) ==
           (int32_t)page * lv_obj_get_width(ui->content));
    lv_area_t viewport, bounds;
    lv_obj_get_coords(ui->content, &viewport);
    lv_obj_get_coords(tile, &bounds);
    assert(bounds.x1 >= viewport.x1 && bounds.x2 <= viewport.x2);
    assert(bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2);
    for (size_t i = 0; i < PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                            PXSYS_REFERENCE_UI_LAUNCHER_ROWS; ++i) {
        lv_tick_inc(32);
        (void)lv_timer_handler();
    }
    for (size_t i = 0; i < ui->launcher_count; ++i) {
        launcher_item_t* item = &ui->launcher_items[i];
        if (lv_obj_get_index(item->tile) / (PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                PXSYS_REFERENCE_UI_LAUNCHER_ROWS) == page) {
            assert(item->icon.source != NULL);
            assert(lv_obj_has_class(lv_obj_get_child(item->icon_marker, 0), &lv_image_class));
        }
    }
}

/* Match the board adapter: rebuilding its ordered group must suppress LVGL's
 * first-item autofocus while the restored target is still alive. */
static void collect_launcher(pxsys_reference_lvgl_t* ui, lv_group_t* group) {
    lv_obj_t* previous = lv_group_get_focused(group);
    lv_group_remove_all_objs(group);
    if (previous != NULL) lv_group_focus_freeze(group, true);
    for (size_t i = 0; i < ui->launcher_count; ++i)
        lv_group_add_obj(group, lv_obj_get_child(ui->content, (int32_t)i));
    if (previous != NULL) {
        lv_group_focus_freeze(group, false);
        lv_group_focus_obj(previous);
    }
}

#if LV_USE_SNAPSHOT
static unsigned polls, cancelled;
static int poll_icon(void* context, const pxsys_app_descriptor_t* app,
                     size_t row, uint32_t side, const uint8_t** data) {
    (void)context;
    static uint8_t pixels[64 * 64 * 4];
    if (!side) { ++cancelled; return 0; }
    assert(!row && app && side <= 64 && data);
    if (++polls % 2) return 0;
    memset(pixels, (int)polls, sizeof(pixels));
    *data = pixels;
    return 1;
}
#endif

static void check_paging(lv_display_t* display, bool animations) {
    const size_t per_page = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                            PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    const size_t count = per_page * 2u + 1u;
    pxsys_standard_system_config_t system_config;
    pxsys_standard_system_config_init(&system_config);
    system_config.allocator.context = NULL;
    system_config.allocator.allocate = allocate;
    system_config.allocator.release = release;
    system_config.max_apps = count + REFERENCE_APP_COUNT;
    pxsys_display_profile_init(&system_config.initial_display,
        lv_display_get_horizontal_resolution(display),
        lv_display_get_vertical_resolution(display));
    pxsys_standard_system_t* system = NULL;
    assert(pxsys_standard_system_create(&system_config, &system) == PXSYS_STATUS_OK);
    for (size_t i = 0; i < count; ++i) {
        char id[32];
        snprintf(id, sizeof(id), "focus-test-%u", (unsigned)i);
        pxsys_app_descriptor_t app = {.struct_size = sizeof(app)};
        app.identity.app_id = pxsys_string_from_cstr(id);
        app.display_name = app.identity.app_id;
        app.version = pxsys_string_from_cstr("1.0.0");
        app.runtime_id = pxsys_string_from_cstr(PXSYS_NATIVE_RUNTIME_ID);
        app.flags = PXSYS_APP_FLAG_ENABLED | PXSYS_APP_FLAG_LAUNCHER;
        assert(pxsys_app_registry_register(pxsys_standard_system_apps(system),
                                           &app) == PXSYS_STATUS_OK);
    }
    pxsys_reference_lvgl_config_t config;
    pxsys_reference_lvgl_config_init(&config);
    config.system = system;
    config.allocator = system_config.allocator;
    config.parent = lv_display_get_layer_top(display);
    config.features = PXSYS_REFERENCE_UI_HOME | PXSYS_REFERENCE_UI_STATUS_BAR |
                      PXSYS_REFERENCE_UI_NAVIGATION_BAR;
    config.max_launcher_apps = count;
    icon_counts_t icons = {0};
    unsigned list_calls = 0;
    config.app_manager_context = &list_calls;
    config.app_list = managed_list;
    config.app_action = app_action;
    config.app_icon_context = &icons;
    config.resolve_app_icon = resolve_icon;
    pxsys_reference_lvgl_t* ui = NULL;
    assert(pxsys_reference_lvgl_create(&config, &ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, animations) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_start(ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_is_launcher_visible(ui));
    assert(ui->launcher_count == count);
    assert(!ui->launcher_keep_tiles);
    assert(lv_obj_get_child_count(ui->content) == per_page + 1u);
    assert(launcher_item_at(ui, count - 1u)->tile == NULL);
    assert(icons.live == 0);
    /* Home is interactive before any icon files are resolved. Each idle
     * turn fills at most one slot of the visible page. */
    for (size_t i = 0; i < per_page; ++i) {
        lv_tick_inc(32);
        (void)lv_timer_handler();
        assert(icons.live == i + 1);
    }
    assert(icons.acquired == per_page);
    lv_group_t* group = lv_group_create();
    lv_indev_t* keypad = lv_indev_create();
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_display(keypad, display);
    lv_indev_set_group(keypad, group);
    assert(pxsys_reference_lvgl_key_navigation_scope(ui) == NULL);
    assert(pxsys_reference_lvgl_launcher_focus_scope(ui) == ui->content);
    assert(lv_obj_get_child_count(ui->content) == count + 1u);
    collect_launcher(ui, group);
    /* Exposing the neighboring page must not resolve files synchronously.
     * Once the snap settles on Home the idle timer preloads nearby icons. */
    lv_obj_scroll_to_x(ui->content, lv_obj_get_width(ui->content) / 2, LV_ANIM_OFF);
    assert(icons.acquired == per_page);
    for (unsigned step = 0; step < 30; ++step) {
        lv_tick_inc(10);
        (void)lv_timer_handler();
    }
    const size_t acquired = icons.acquired;
    assert(acquired > per_page && acquired <= 2u * per_page);
    lv_obj_scroll_to_x(ui->content, 0, LV_ANIM_OFF);
    assert(icons.acquired == acquired);
    /* Forward/backward, both edge columns, and a last page with one icon. */
    const size_t indices[] = {per_page - 1u, per_page, per_page * 2u,
                             per_page * 2u - 1u, 0u, count - 1u, 0u};
    for (size_t i = 0; i < sizeof(indices) / sizeof(indices[0]); ++i)
        focus_tile(ui, lv_obj_get_child(ui->content, (int32_t)indices[i]),
                   (uint16_t)(indices[i] / per_page));
    /* Reordered icons use their current slot, not their registration order. */
    lv_obj_t* moved = lv_obj_get_child(ui->content, 0);
    lv_obj_move_to_index(moved, (int32_t)per_page);
    launcher_position_tiles(ui, (uint32_t)lv_obj_get_width(ui->content),
                            (uint32_t)lv_obj_get_height(ui->content));
    focus_tile(ui, lv_obj_get_child(ui->content, 1), 0);
    focus_tile(ui, moved, 1);
    /* Reordering/rebuilding follows the signed application identity, even
     * when the same tile's new slot belongs to another page. */
    const uint32_t moved_key = navigation_object_key(ui->content, moved);
    rebuild(ui);
    assert(navigation_object_key(ui->content, lv_group_get_focused(group)) == moved_key);
    assert(ui->launcher_page == 0);
    collect_launcher(ui, group);
    focus_tile(ui, lv_obj_get_child(ui->content, (int32_t)(per_page + 1u)), 1);
    const uint32_t selected_key = navigation_object_key(ui->content, lv_group_get_focused(group));
    /* Leaving home must retire icons immediately, including when another
     * app owns the screen. Repeated background/rebuild must not double free. */
    app_context_t home = {ui, REFERENCE_PAGE_HOME};
    for (unsigned round = 0; round < 3; ++round) {
        assert(app_background(NULL, &home) == PXSYS_STATUS_OK);
        assert(!pxsys_reference_lvgl_is_launcher_visible(ui));
        assert(!pxsys_reference_lvgl_is_system_page_visible(ui));
        assert(icons.live == 0);
        assert(icons.acquired == icons.released);
        rebuild(ui);
        assert(icons.live == 0);
        assert(app_foreground(NULL, &home) == PXSYS_STATUS_OK);
        assert(pxsys_reference_lvgl_is_launcher_visible(ui));
        assert(pxsys_reference_lvgl_is_system_page_visible(ui));
        assert(ui->launcher_count == count && icons.live == 0);
        for (size_t i = 0; i < per_page; ++i) {
            lv_tick_inc(32);
            (void)lv_timer_handler();
        }
        assert(icons.live == per_page);
        lv_tick_inc(500);
        (void)lv_timer_handler();
        assert(ui->launcher_page == 1);
        assert(navigation_object_key(ui->content, lv_group_get_focused(group)) == selected_key);
        /* GameKit consumes a held Back/Home key after foreground() and clears
         * its group until release. The next scope query precedes collection. */
        lv_group_remove_all_objs(group);
        assert(lv_group_get_obj_count(group) == 0);
        assert(pxsys_reference_lvgl_key_navigation_scope(ui) == NULL);
        assert(navigation_object_key(ui->content, lv_group_get_focused(group)) == selected_key);
        collect_launcher(ui, group);
        assert(navigation_object_key(ui->content, lv_group_get_focused(group)) == selected_key);
    }
#if LV_USE_SNAPSHOT
    /* Exercise the opt-in cache with the same input, focus and paging setup.
     * The cache must restore final images synchronously, without retaining the
     * provider's source or reopening its files on an intervening rebuild. */
    ui->launcher_thumbnail_bytes = 288 * 1024;
    rebuild(ui);
    const size_t first = ui->launcher_page * per_page;
    assert(first + per_page <= count);
    assert(launcher_load_icons(ui, ui->launcher_page, 0, per_page, false) == 0);
    launcher_item_t* sample = launcher_item_at(ui, first);
    assert(sample->icon.release == release_icon_raster);
    lv_draw_buf_t* previous = sample->icon.release_context;
    const size_t bytes_per_icon = previous->data_size + sizeof(*previous);
    const size_t before_return = icons.acquired;
    assert(app_background(NULL, &home) == PXSYS_STATUS_OK);
    const size_t kept = LV_MIN(per_page, ui->launcher_thumbnail_bytes / bytes_per_icon);
    assert(ui->launcher_thumbnail_count == kept && !icons.live);
    rebuild(ui);
    assert(ui->launcher_thumbnail_count == kept);
    assert(app_foreground(NULL, &home) == PXSYS_STATUS_OK);
    sample = launcher_item_at(ui, first);
    assert(sample->icon.source == previous && sample->icon_attempted);
    assert(!ui->launcher_thumbnail_count && icons.acquired == before_return);
    for (size_t i = 0; i < kept; ++i)
        assert(launcher_item_at(ui, first+i)->icon.release == release_icon_raster);
    ui->launcher_thumbnail_bytes = bytes_per_icon;
    assert(app_background(NULL, &home) == PXSYS_STATUS_OK);
    assert(ui->launcher_thumbnail_count == 1);
    pxsys_reference_lvgl_refresh_apps(ui);
    assert(!ui->launcher_thumbnail_count);
    assert(app_foreground(NULL, &home) == PXSYS_STATUS_OK);
    assert(launcher_item_at(ui, first)->icon.source == NULL);
    /* A delayed provider must not fall through to synchronous decoding.
     * All pages should reuse one pool and an unchanged set of markers. */
    ui->launcher_pool_bytes = 384 * 1024;
    ui->launcher_thumbnail_bytes = 128 * 1024;
    ui->launcher_poll = poll_icon;
    polls = cancelled = 0;
    rebuild(ui);
    const size_t sync_count = icons.acquired;
    assert(ui->launcher_pool && !launcher_load_icons(ui, ui->launcher_page, 0, 1, false));
    assert(!launcher_item_at(ui, first)->icon_attempted && polls == 1);
    for (size_t i = 0; i < count * 3; ++i) launcher_icons_idle(ui->launcher_icon_timer);
    assert(icons.acquired == sync_count && polls == count * 2);
    assert(ui->launcher_window_first == 0 && ui->launcher_window_end == count);
    for (size_t i = 0; i < count; ++i) {
        launcher_item_t* item = launcher_item_at(ui, i);
        assert(item->icon.release == release_pool_slot);
        assert(lv_obj_get_child_count(item->icon_marker) == 0);
        lv_draw_buf_t* buf = item->icon.release_context;
        assert(buf->data == lv_draw_buf_align(buf->data, LV_COLOR_FORMAT_ARGB8888));
        for (size_t j = 0; j < i; ++j)
            assert(item->icon.source != launcher_item_at(ui, j)->icon.source);
    }
    sample = launcher_item_at(ui, first);
    lv_obj_t* marker = sample->icon_marker;
    lv_draw_buf_t* raster = sample->icon.release_context;
    const uint8_t saved = raster->data[0];
    launcher_set_window(ui, 0, per_page);
    launcher_set_window(ui, count - 1, count);
    assert(sample->icon_marker == marker && sample->icon.source == raster);
    assert(app_background(NULL, &home) == PXSYS_STATUS_OK);
    assert(!ui->launcher_pool && ui->launcher_stash && ui->launcher_thumbnail_count == per_page);
    assert(cancelled);
    assert(app_foreground(NULL, &home) == PXSYS_STATUS_OK);
    sample = launcher_item_at(ui, first);
    assert(sample->icon.release == release_pool_slot);
    assert(((lv_draw_buf_t*)sample->icon.release_context)->data[0] == saved);
    assert(!ui->launcher_stash);
    /* Hide with a partially loaded window and repeatedly restore. A
     * completed or cancelled job must never keep an old marker alive. */
    for (unsigned cycle = 0; cycle < 8; ++cycle) {
        for (size_t tick = 0; tick <= cycle; ++tick)
            launcher_icons_idle(ui->launcher_icon_timer);
        lv_refr_now(display);
        assert(app_background(NULL, &home) == PXSYS_STATUS_OK);
        assert(!ui->launcher_pool);
        assert(app_foreground(NULL, &home) == PXSYS_STATUS_OK);
        assert(ui->launcher_pool && !ui->launcher_stash);
        assert(icons.acquired == sync_count);
    }
    ui->launcher_pool_bytes = 1;
    ui->launcher_thumbnail_bytes = 0;
    launcher_discard_thumbnails(ui);
    rebuild(ui);
    assert(!ui->launcher_pool && ui->launcher_poll);
    for (size_t i = 0; i < per_page * 3; ++i)
        launcher_icons_idle(ui->launcher_icon_timer);
    assert(launcher_item_at(ui, first)->icon.release == release_icon_raster);
    assert(icons.acquired == sync_count);
    ui->launcher_poll = NULL;
    launcher_discard_thumbnails(ui);
    rebuild(ui);
    assert(!ui->launcher_pool && !ui->launcher_stash);
#endif
    /* Desktop selection survives eviction of the bounded page/folder cache. */
    memset(ui->navigation_states, 0, sizeof(ui->navigation_states));
    lv_group_remove_all_objs(group);
    (void)pxsys_reference_lvgl_key_navigation_scope(ui);
    assert(navigation_object_key(ui->content, lv_group_get_focused(group)) == selected_key);
    /* Removing that application falls back to a remaining tile on the same
     * page. The removed identity must never remain as a dangling LVGL object. */
    pxsys_app_identity_t removed = ui->launcher_items[per_page + 1u].identity;
    assert(pxsys_app_registry_unregister(pxsys_standard_system_apps(system), &removed) == PXSYS_STATUS_OK);
    rebuild(ui);
    assert(ui->launcher_count == count - 1u && ui->launcher_page == 1);
    assert(list_calls == 0);
    for (size_t i = 0; i < ui->launcher_count; ++i)
        assert(!ui->launcher_items[i].remove_button);
    ui->launcher_editing = 1;
    launcher_prepare_edit(ui);
    assert(list_calls == 1);
    unsigned removable = 0;
    for (size_t i = 0; i < ui->launcher_count; ++i) {
        launcher_item_t* item = &ui->launcher_items[i];
        if (item->remove_button) {
            assert(!strcmp(item->app_id, "focus-test-0"));
            ++removable;
        }
    }
    assert(removable == 1);
    assert(lv_group_get_focused(group) == lv_obj_get_child(ui->content, (int32_t)per_page));
    /* A touch-selected page has no focus bookmark. Restore its first tile
     * when the keypad is attached, before applying the directional input. */
    lv_group_remove_all_objs(group);
    ui->launcher_focus_key = 0;
    assert(pxsys_reference_lvgl_key_navigation_scope(ui) == NULL);
    assert(lv_group_get_focused(group) == lv_obj_get_child(ui->content, (int32_t)per_page));
    lv_indev_delete(keypad);
    lv_group_delete(group);
    assert(pxsys_task_manager_finish_all(pxsys_standard_system_tasks(system),
        PXSYS_STOP_SHUTDOWN) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_destroy(ui) == PXSYS_STATUS_OK);
    assert(icons.live == 0 && icons.acquired == icons.released);
    assert(pxsys_standard_system_destroy(system) == PXSYS_STATUS_OK);
}

static lv_obj_t* recent_control(lv_obj_t* object) {
    for (uint32_t i = 0; i < lv_obj_get_event_count(object); ++i)
        if (lv_event_dsc_get_cb(lv_obj_get_event_dsc(object, i)) == recent_key)
            return object;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) {
        lv_obj_t* found = recent_control(lv_obj_get_child(object, (int32_t)i));
        if (found != NULL) return found;
    }
    return NULL;
}

static void check_recent_delete(lv_display_t* display) {
    pxsys_standard_system_config_t system_config;
    pxsys_standard_system_config_init(&system_config);
    system_config.allocator.allocate = allocate;
    system_config.allocator.release = release;
    pxsys_display_profile_init(&system_config.initial_display, 320, 240);
    pxsys_standard_system_t* system = NULL;
    assert(pxsys_standard_system_create(&system_config, &system) == PXSYS_STATUS_OK);
    pxsys_reference_lvgl_config_t config;
    pxsys_reference_lvgl_config_init(&config);
    config.system = system;
    config.allocator = system_config.allocator;
    config.parent = lv_display_get_layer_top(display);
    config.features = PXSYS_REFERENCE_UI_HOME | PXSYS_REFERENCE_UI_SETTINGS;
    pxsys_reference_lvgl_t* ui = NULL;
    assert(pxsys_reference_lvgl_create(&config, &ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_start(ui) == PXSYS_STATUS_OK);
    assert(ui->recent_items == NULL && ui->recent_history == NULL);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    assert(ui->recent_items == NULL);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    lv_tick_inc(20);
    (void)lv_timer_handler();
    assert(ui->task_switcher == NULL && ui->recent_items == NULL);
    assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    assert(!pxsys_reference_lvgl_is_launcher_visible(ui));
    assert(pxsys_reference_lvgl_is_system_page_visible(ui));
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    task_preview_t* preview = &ui->task_previews[0];
    assert(pxsys_task_manager_current(pxsys_standard_system_tasks(system), &preview->instance) ==
           PXSYS_STATUS_OK);
    preview->image = lv_draw_buf_create(16, 16, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
    assert(preview->image != NULL);
#endif
    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    lv_obj_t* control = recent_control(ui->task_switcher);
    assert(control != NULL);
    lv_group_t* group = lv_group_create();
    lv_group_add_obj(group, control);
    lv_group_focus_obj(control);
    pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(system);
    const size_t before = pxsys_task_manager_count(tasks);
    uint32_t key = LV_KEY_DEL;
    lv_obj_send_event(control, LV_EVENT_KEY, &key);
    lv_tick_inc(20);
    (void)lv_timer_handler();
    assert(pxsys_task_manager_count(tasks) + 1u == before);
    assert(ui->recent_history_count == 0);
    assert(ui->recent_history == NULL);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    assert(preview->image == NULL);
#endif
    lv_group_delete(group);
    assert(pxsys_task_manager_finish_all(tasks, PXSYS_STOP_SHUTDOWN) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_destroy(ui) == PXSYS_STATUS_OK);
    assert(pxsys_standard_system_destroy(system) == PXSYS_STATUS_OK);
}

#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
static size_t preview_color_count(const lv_draw_buf_t* image, uint32_t color) {
    size_t count = 0;
    uint16_t pixel = lv_color_to_u16(lv_color_hex(color));
    for (uint32_t y = 0; y < image->header.h; ++y) {
        const uint16_t* row = (const uint16_t*)(image->data + y * image->header.stride);
        for (uint32_t x = 0; x < image->header.w; ++x)
            if (row[x] == pixel) ++count;
    }
    return count;
}

static void check_hardware_navigation_previews(lv_display_t* display) {
    pxsys_standard_system_config_t system_config;
    pxsys_standard_system_config_init(&system_config);
    system_config.allocator.allocate = allocate;
    system_config.allocator.release = release;
    pxsys_display_profile_init(&system_config.initial_display, 320, 240);
    pxsys_standard_system_t* system = NULL;
    assert(pxsys_standard_system_create(&system_config, &system) == PXSYS_STATUS_OK);
    pxsys_reference_lvgl_config_t config;
    pxsys_reference_lvgl_config_init(&config);
    config.system = system;
    config.allocator = system_config.allocator;
    config.parent = lv_display_get_layer_top(display);
    config.features = PXSYS_REFERENCE_UI_HOME | PXSYS_REFERENCE_UI_SETTINGS;
    pxsys_reference_lvgl_t* ui = NULL;
    assert(pxsys_reference_lvgl_create(&config, &ui) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_set_animations_enabled(ui, false) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_start(ui) == PXSYS_STATUS_OK);
    assert(open_role(ui, PXSYS_ROLE_SETTINGS) == PXSYS_STATUS_OK);
    pxsys_instance_ref_t current;
    pxsys_instance_snapshot_t instance = {.struct_size = sizeof(instance)};
    pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(system);
    assert(pxsys_task_manager_task(tasks, 0, &current, &instance) == PXSYS_STATUS_OK);
    const pxsys_app_identity_t* identity = &instance.app->identity;
    lv_obj_t* swatch = lv_obj_create(application_root(ui));
    lv_obj_remove_style_all(swatch);
    lv_obj_set_pos(swatch, 20, 20);
    lv_obj_set_size(swatch, 80, 40);
    lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(swatch, lv_color_hex(0xff0000), 0);
    assert(find_task_preview(ui, identity) == NULL);
    /* The public entry is used by physical MENU/START and desktop keys. */
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    assert(task_switcher_is_open(ui) && find_task_preview(ui, identity) == NULL);
    lv_tick_inc(220);
    (void)lv_timer_handler();
    task_preview_t* preview = find_task_preview(ui, identity);
    assert(preview != NULL && preview->image != NULL);
    assert(preview_color_count(preview->image, 0xff0000) >= 3000);
    assert(task_switcher_is_open(ui));
    /* Reopening displays the existing card before refreshing the new frame. */
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    assert(!task_switcher_is_open(ui));
    lv_tick_inc(20);
    (void)lv_timer_handler();
    assert(ui->task_switcher == NULL && ui->recent_items == NULL);
    assert(find_task_preview(ui, identity) == preview);
    lv_obj_set_style_bg_color(swatch, lv_color_hex(0x0000ff), 0);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    assert(preview_color_count(preview->image, 0xff0000) >= 3000);
    lv_tick_inc(220);
    (void)lv_timer_handler();
    preview = find_task_preview(ui, identity);
    assert(preview != NULL && preview_color_count(preview->image, 0x0000ff) >= 3000);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    /* Physical Home must retain the leaving app before the launcher takes over. */
    lv_obj_set_style_bg_color(swatch, lv_color_hex(0x00ff00), 0);
    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    preview = find_task_preview(ui, identity);
    assert(preview != NULL && preview_color_count(preview->image, 0x00ff00) >= 3000);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    preview = find_task_preview(ui, identity);
    assert(preview != NULL && preview_color_count(preview->image, 0x00ff00) >= 3000);
    /* A physical keypad has no pointer coordinates. ENTER must activate the
     * selected preview even though (0,0) is outside its letterboxed image. */
    lv_indev_t* keypad = lv_indev_create();
    lv_indev_set_type(keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_display(keypad, display);
    lv_obj_t* card = recent_control(ui->task_switcher);
    assert(card != NULL);
    lv_indev_t* pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(pointer, display);
    lv_obj_send_event(card, LV_EVENT_CLICKED, pointer);
    pxsys_instance_ref_t active;
    assert(pxsys_task_manager_current(tasks, &active) == PXSYS_STATUS_OK);
    assert(!instance_equal(active, current));
    assert(!task_switcher_is_open(ui));
    lv_indev_delete(pointer);
    assert(pxsys_reference_lvgl_show_recents(ui) == PXSYS_STATUS_OK);
    card = recent_control(ui->task_switcher);
    assert(card != NULL);
    lv_obj_send_event(card, LV_EVENT_CLICKED, keypad);
    assert(pxsys_task_manager_current(tasks, &active) == PXSYS_STATUS_OK);
    assert(instance_equal(active, current));
    assert(!task_switcher_is_open(ui));
    lv_indev_delete(keypad);
    /* An external stop below Home retains the recent app's last screen. */
    assert(pxsys_reference_lvgl_home(ui) == PXSYS_STATUS_OK);
    assert(find_task_preview(ui, identity) != NULL);
    assert(pxsys_task_manager_finish_instance(tasks, current, PXSYS_STOP_NORMAL) == PXSYS_STATUS_OK);
    pxsys_reference_lvgl_task_destroyed(ui, current);
    assert(find_task_preview(ui, identity) != NULL);
    assert(pxsys_task_manager_finish_all(tasks, PXSYS_STOP_SHUTDOWN) == PXSYS_STATUS_OK);
    assert(pxsys_reference_lvgl_destroy(ui) == PXSYS_STATUS_OK);
    assert(pxsys_standard_system_destroy(system) == PXSYS_STATUS_OK);
}
#endif

int main(void) {
    static uint32_t buffer[320 * 240];
    lv_init();
    lv_display_t* display = lv_display_create(320, 240);
    lv_display_set_buffers(display, buffer, NULL, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
#if LV_USE_SNAPSHOT
    check_launcher_raster(display, 48);
    check_launcher_raster(display, 96);
#endif
    const int sizes[][2] = {{320, 240}, {240, 320}, {480, 320}};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        lv_display_set_resolution(display, sizes[i][0], sizes[i][1]);
        check_paging(display, false);
        check_paging(display, true);
    }
    lv_display_set_resolution(display, 320, 240);
    check_recent_delete(display);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    check_hardware_navigation_previews(display);
#endif
    lv_deinit();
    puts("Launcher focus: paging, task deletion and hardware navigation previews passed");
    return 0;
}

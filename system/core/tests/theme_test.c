#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pxsys/theme.h"

typedef struct {
    size_t calls;
    uint64_t generation;
    pxsys_color_scheme_t scheme;
} observer_t;

static void* allocate(void* context, size_t size) {
    size_t* count = (size_t*)context;
    void* memory = malloc(size);
    if (memory != NULL)
        (*count)++;
    return memory;
}

static void release(void* context, void* memory) {
    size_t* count = (size_t*)context;
    if (memory != NULL)
        (*count)--;
    free(memory);
}

static void changed(void* context, const pxsys_theme_snapshot_t* snapshot) {
    observer_t* observer = (observer_t*)context;
    observer->calls++;
    observer->generation = snapshot->generation;
    observer->scheme = snapshot->effective_scheme;
}

static pxsys_theme_snapshot_t theme(pxsys_color_scheme_t scheme) {
    pxsys_theme_snapshot_t value = {0};
    pxsys_theme_snapshot_init(&value, scheme);
    value.colors[PXSYS_COLOR_BACKGROUND] =
        scheme == PXSYS_COLOR_SCHEME_DARK ? UINT32_C(0xff101010) : UINT32_C(0xfffafafa);
    return value;
}

static unsigned brightness_rgb565(uint32_t color) {
    const unsigned r = (color >> 16) & 0xf8;
    const unsigned g = (color >> 8) & 0xfc;
    const unsigned b = color & 0xf8;
    return 2 * r + 5 * g + b;
}

static void test_palettes(void) {
    static const uint32_t generated_primary[2][PXSYS_THEME_PALETTE_CORAL] = {
        {0xff355a9f, 0xff006a62, 0xff6a548d, 0xff845316},
        {0xffadc8ff, 0xff81d5ca, 0xffd5bbfc, 0xfffbba73},
    };
    static const uint32_t generated_background[2][PXSYS_THEME_PALETTE_CORAL] = {
        {0xfff2f5fa, 0xfff0f4f2, 0xfff4f1f5, 0xfff5f3ee},
        {0xff10131a, 0xff0e1514, 0xff151218, 0xff19120c},
    };
    pxsys_theme_snapshot_t snapshot;
    uint32_t coral_primary;
    uint32_t coral_tertiary;
    assert(PXSYS_COLOR_SCRIM == 10);
    for (int scheme = PXSYS_COLOR_SCHEME_LIGHT; scheme <= PXSYS_COLOR_SCHEME_DARK; ++scheme) {
        uint32_t previous_primary = 0;
        for (int palette = PXSYS_THEME_PALETTE_BLUE;
             palette < PXSYS_THEME_PALETTE_COUNT; ++palette) {
            const char* name = pxsys_theme_palette_name((pxsys_theme_palette_t)palette);
            assert(name != NULL);
            pxsys_theme_snapshot_init(&snapshot, (pxsys_color_scheme_t)scheme);
            assert(pxsys_theme_snapshot_apply_palette(
                       &snapshot, (pxsys_theme_palette_t)palette) == PXSYS_STATUS_OK);
            assert(pxsys_theme_snapshot_validate(&snapshot) == PXSYS_STATUS_OK);
            for (int role = 0; role < PXSYS_COLOR_TOKEN_COUNT; ++role)
                assert(snapshot.colors[role] != 0);
            assert(snapshot.colors[PXSYS_COLOR_PRIMARY] != previous_primary);
            assert(snapshot.colors[PXSYS_COLOR_SECONDARY] != snapshot.colors[PXSYS_COLOR_PRIMARY]);
            assert(snapshot.colors[PXSYS_COLOR_TERTIARY] != snapshot.colors[PXSYS_COLOR_SECONDARY]);
            assert(snapshot.colors[PXSYS_COLOR_PRIMARY_CONTAINER] != 0);
            assert(snapshot.colors[PXSYS_COLOR_ON_PRIMARY_CONTAINER] != 0);
            assert(snapshot.colors[PXSYS_COLOR_SURFACE_CONTAINER_HIGH] !=
                   snapshot.colors[PXSYS_COLOR_SURFACE_CONTAINER_LOW]);
            if (scheme == PXSYS_COLOR_SCHEME_LIGHT) {
                const uint32_t* c = snapshot.colors;
                assert(brightness_rgb565(c[PXSYS_COLOR_SURFACE_CONTAINER_LOW]) >
                       brightness_rgb565(c[PXSYS_COLOR_BACKGROUND]));
                assert(brightness_rgb565(c[PXSYS_COLOR_BACKGROUND]) >
                       brightness_rgb565(c[PXSYS_COLOR_SURFACE_CONTAINER_HIGH]));
                assert(brightness_rgb565(c[PXSYS_COLOR_SURFACE_CONTAINER_HIGH]) >
                       brightness_rgb565(c[PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST]));
            }
            if (palette < PXSYS_THEME_PALETTE_CORAL) {
                assert(snapshot.colors[PXSYS_COLOR_PRIMARY] ==
                       generated_primary[scheme][palette]);
                assert(snapshot.colors[PXSYS_COLOR_BACKGROUND] ==
                       generated_background[scheme][palette]);
            }
            if (palette >= PXSYS_THEME_PALETTE_CORAL)
                assert(snapshot.colors[PXSYS_COLOR_BACKGROUND] !=
                       (scheme == PXSYS_COLOR_SCHEME_DARK ? UINT32_C(0xff111214)
                                                           : UINT32_C(0xfff7f7f8)));
            assert(snapshot.colors[PXSYS_COLOR_SURFACE_TINT] ==
                   snapshot.colors[PXSYS_COLOR_PRIMARY]);
            assert(snapshot.configured_mode ==
                   (palette == PXSYS_THEME_PALETTE_BLUE
                        ? (scheme == PXSYS_COLOR_SCHEME_DARK ? PXSYS_THEME_MODE_DARK
                                                              : PXSYS_THEME_MODE_LIGHT)
                        : PXSYS_THEME_MODE_CUSTOM));
            if (palette != PXSYS_THEME_PALETTE_BLUE)
                assert(strcmp(snapshot.theme_id, name) == 0 &&
                       snapshot.theme_id_size == strlen(name));
            previous_primary = snapshot.colors[PXSYS_COLOR_PRIMARY];
            pxsys_theme_snapshot_t normal = snapshot;
            snapshot.contrast = PXSYS_CONTRAST_HIGH;
            assert(pxsys_theme_snapshot_apply_palette(
                       &snapshot, (pxsys_theme_palette_t)palette) == PXSYS_STATUS_OK);
            assert(snapshot.colors[PXSYS_COLOR_TEXT_SECONDARY] !=
                   normal.colors[PXSYS_COLOR_TEXT_SECONDARY]);
            assert(snapshot.colors[PXSYS_COLOR_OUTLINE_VARIANT] !=
                   normal.colors[PXSYS_COLOR_OUTLINE_VARIANT]);
            assert(snapshot.colors[PXSYS_COLOR_PRIMARY] == previous_primary &&
                   snapshot.colors[PXSYS_COLOR_BACKGROUND] ==
                       normal.colors[PXSYS_COLOR_BACKGROUND]);
            snapshot.contrast = PXSYS_CONTRAST_NORMAL;
            assert(pxsys_theme_snapshot_apply_palette(
                       &snapshot, (pxsys_theme_palette_t)palette) == PXSYS_STATUS_OK);
            assert(memcmp(snapshot.colors, normal.colors, sizeof(normal.colors)) == 0);
        }
    }
    assert(pxsys_theme_palette_name(PXSYS_THEME_PALETTE_COUNT) == NULL);
    pxsys_theme_snapshot_init(&snapshot, PXSYS_COLOR_SCHEME_LIGHT);
    assert(pxsys_theme_snapshot_apply_palette(&snapshot, PXSYS_THEME_PALETTE_CORAL) ==
           PXSYS_STATUS_OK);
    coral_primary = snapshot.colors[PXSYS_COLOR_PRIMARY];
    coral_tertiary = snapshot.colors[PXSYS_COLOR_TERTIARY];
    assert(pxsys_theme_snapshot_apply_palette(&snapshot, PXSYS_THEME_PALETTE_ROSE) ==
           PXSYS_STATUS_OK);
    assert((snapshot.colors[PXSYS_COLOR_PRIMARY] & UINT32_C(0xff)) >
           (coral_primary & UINT32_C(0xff)) + 80u);
    assert(snapshot.colors[PXSYS_COLOR_TERTIARY] != coral_tertiary);
    pxsys_theme_snapshot_init(&snapshot, PXSYS_COLOR_SCHEME_DARK);
    assert(pxsys_theme_snapshot_apply_palette(&snapshot, PXSYS_THEME_PALETTE_GRAPHITE) ==
           PXSYS_STATUS_OK);
    assert(pxsys_theme_snapshot_apply_palette(&snapshot, PXSYS_THEME_PALETTE_COUNT) ==
           PXSYS_STATUS_INVALID_ARGUMENT);
    assert(pxsys_theme_snapshot_apply_palette(NULL, PXSYS_THEME_PALETTE_BLUE) ==
           PXSYS_STATUS_INVALID_ARGUMENT);
    assert(pxsys_theme_snapshot_apply_palette(&snapshot, PXSYS_THEME_PALETTE_BLUE) ==
           PXSYS_STATUS_OK);
    assert(snapshot.configured_mode == PXSYS_THEME_MODE_DARK &&
           snapshot.theme_id_size == 0 && snapshot.theme_id[0] == '\0');
    assert(snapshot.colors[PXSYS_COLOR_BACKGROUND] == UINT32_C(0xff10131a) &&
           snapshot.colors[PXSYS_COLOR_SURFACE_CONTAINER_HIGH] == UINT32_C(0xff273141));
}

int main(void) {
    size_t allocations = 0;
    pxsys_theme_service_config_t config;
    pxsys_theme_snapshot_t initial = theme(PXSYS_COLOR_SCHEME_LIGHT);
    pxsys_theme_snapshot_t dark = theme(PXSYS_COLOR_SCHEME_DARK);
    pxsys_theme_snapshot_t custom = {0};
    pxsys_theme_snapshot_t current = {0};
    pxsys_theme_service_t* service = NULL;
    observer_t observer = {0};

    test_palettes();
    pxsys_theme_service_config_init(&config);
    config.allocator.struct_size = sizeof(config.allocator);
    config.allocator.context = &allocations;
    config.allocator.allocate = allocate;
    config.allocator.release = release;
    assert(pxsys_theme_service_create(&config, &initial, &service) == PXSYS_STATUS_OK);
    assert(pxsys_theme_service_subscribe(service, &observer, changed) == PXSYS_STATUS_OK);
    assert(observer.calls == 1 && observer.generation == 1 &&
           observer.scheme == PXSYS_COLOR_SCHEME_LIGHT);
    assert(pxsys_theme_typography_px(&initial, PXSYS_TYPOGRAPHY_DISPLAY) == 28);
    assert(pxsys_theme_typography_px(&initial, PXSYS_TYPOGRAPHY_CAPTION) == 12);
    assert(pxsys_theme_service_update(service, &dark) == PXSYS_STATUS_OK);
    assert(observer.calls == 2 && observer.generation == 2 &&
           observer.scheme == PXSYS_COLOR_SCHEME_DARK);
    current.struct_size = sizeof(current);
    assert(pxsys_theme_service_get(service, &current) == PXSYS_STATUS_OK);
    assert(current.generation == 2 &&
           current.colors[PXSYS_COLOR_BACKGROUND] == UINT32_C(0xff101010));
    assert(pxsys_theme_snapshot_init_custom(
               &custom, pxsys_string_from_cstr("vendor.ocean"),
               PXSYS_COLOR_SCHEME_DARK) == PXSYS_STATUS_OK);
    custom.colors[PXSYS_COLOR_ACCENT] = UINT32_C(0xff00a896);
    assert(pxsys_theme_service_update(service, &custom) == PXSYS_STATUS_OK);
    current.struct_size = sizeof(current);
    assert(pxsys_theme_service_get(service, &current) == PXSYS_STATUS_OK);
    assert(current.configured_mode == PXSYS_THEME_MODE_CUSTOM &&
           current.theme_id_size == strlen("vendor.ocean") &&
           strcmp(current.theme_id, "vendor.ocean") == 0 &&
           current.colors[PXSYS_COLOR_ACCENT] == UINT32_C(0xff00a896));
    assert(pxsys_theme_service_unsubscribe(service, &observer, changed) == PXSYS_STATUS_OK);
    assert(pxsys_theme_service_destroy(service) == PXSYS_STATUS_OK);
    assert(allocations == 0);
    puts("theme tests passed");
    return 0;
}

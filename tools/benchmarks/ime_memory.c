#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pxsys/reference_ime.h"
#include "pxsys/reference_layout.h"
#include "ime_alloc_trace.h"

// LVGL may allocate on its draw workers. Read and reset the trace under
// the same lock used by the allocation hooks.
static size_t sample_bytes(int reset_peak, size_t *peak) {
    pthread_mutex_lock(&allocation_mutex);
    size_t live = live_bytes;
    if (reset_peak)
        peak_bytes = live;
    if (peak)
        *peak = peak_bytes;
    pthread_mutex_unlock(&allocation_mutex);
    return live;
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *p) {
    (void)a;
    (void)p;
    lv_display_flush_ready(d);
}
static uint32_t fixed_tick(void) { return 0; }
int main(int argc, char **argv) {
    if (argc != 2 || (strcmp(argv[1], "0") && strcmp(argv[1], "1")))
        return 2;
    unsigned shape = (unsigned)atoi(argv[1]);
    unsigned w = shape ? 454 : 296, h = shape ? 454 : 240;
    lv_init();
    lv_tick_set_cb(fixed_tick);
    lv_display_t *d = lv_display_create(w, h);
    static uint8_t pixels[454 * 10 * 4];
    lv_display_set_buffers(d, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    pxsys_display_profile_t profile;
    pxsys_display_profile_init(&profile, w, h);
    profile.shape = shape ? PXSYS_DISPLAY_SHAPE_CIRCLE : PXSYS_DISPLAY_SHAPE_ROUNDED_RECTANGLE;
    profile.corner_radii = (pxsys_corner_radii_t){40, 40, 40, 40};
    profile.safe_insets = (pxsys_insets_t){4, 4, 4, 4};
    pxsys_theme_snapshot_t theme = {0};
    theme.colors[PXSYS_COLOR_ON_SURFACE] = 0xffffff;
    theme.colors[PXSYS_COLOR_SURFACE_CONTAINER] = 0x202830;
    theme.colors[PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST] = 0x344454;
    theme.colors[PXSYS_COLOR_PRIMARY_CONTAINER] = 0x1565c0;
    theme.colors[PXSYS_COLOR_ON_PRIMARY_CONTAINER] = 0xffffff;
    lv_obj_t *input = lv_textarea_create(lv_screen_active());
    lv_obj_set_size(input, w - 24, 36);
    lv_textarea_set_text(input, "");
    lv_textarea_set_one_line(input, true);
    size_t initial = 0, peak = 0;
    ptrdiff_t stable = 0, end = 0;
    for (unsigned pass = 0; pass < 9; ++pass) {
        size_t begin = sample_bytes(pass != 0, NULL);
        pxsys_reference_ime_config_t config = {.display = &profile,
                                               .theme = &theme,
                                               .body_font = LV_FONT_DEFAULT,
                                               .caption_font = LV_FONT_DEFAULT,
                                               .icon_font = LV_FONT_DEFAULT,
                                               .layout = 2};
        pxsys_reference_ime_t *ime = pxsys_reference_ime_create(lv_screen_active(), input, &config);
        assert(ime);
        lv_refr_now(d);
        size_t loaded = sample_bytes(0, NULL);
        pxsys_reference_ime_destroy(ime);
        lv_refr_now(d);
        size_t high;
        size_t closed = sample_bytes(0, &high);
        if (!pass)
            initial = high;
        else {
            stable = (ptrdiff_t)loaded - (ptrdiff_t)begin;
            if (high - begin > peak)
                peak = high - begin;
            end = (ptrdiff_t)closed - (ptrdiff_t)begin;
        }
    }
    printf("{\"shape\":%u,\"loaded_delta\":%td,\"initialization_absolute_peak\":%zu,\"reopen_peak_"
           "delta\":%zu,\"closed_delta\":%td}\n",
           shape, stable, initial, peak, end);
    lv_obj_delete(input);
    lv_display_delete(d);
    lv_deinit();
}

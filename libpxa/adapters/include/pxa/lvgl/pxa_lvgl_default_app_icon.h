/* SPDX-License-Identifier: MIT */
#ifndef PXA_LVGL_DEFAULT_APP_ICON_H
#define PXA_LVGL_DEFAULT_APP_ICON_H

#include "lvgl.h"

/* Draw into a square at the requested display size; list rows need no child widget. */
static inline void pxa_lvgl_draw_default_app_icon(lv_layer_t *layer, const lv_area_t *area,
                                                  lv_color_t background, lv_color_t ink) {
    const int32_t size = lv_area_get_width(area);
    const int32_t x = (area->x1 + area->x2) / 2;
    const int32_t y = (area->y1 + area->y2) / 2;
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = background;
    rect.radius = size / 3;
    lv_draw_rect(layer, &rect, area);
    rect.bg_color = ink;
    const int32_t half_w = size * 27 / 100;
    const int32_t half_h = size * 33 / 100;
    const int32_t inset = LV_MAX(2, size / 10);
    const int32_t left = x - half_w + inset;
    const int32_t right = x + half_w - inset;
    const int32_t header = y - half_h + inset;
    const int32_t dot = LV_MAX(2, size / 12);
    const int32_t line = LV_MAX(1, size / 24);
    const lv_area_t window = {x - half_w, y - half_h, x + half_w, y + half_h};
    const lv_area_t avatar = {left, header, left + dot, header + dot};
    const lv_area_t title = {left + dot + line + 1, header + 1, right, header + 1 + line};
    const lv_area_t card = {left, y - line, right, y + size / 9};
    const lv_area_t caption = {left, y + size / 6, x + line, y + size / 6 + line};
    rect.radius = size / 8;
    lv_draw_rect(layer, &rect, &window);
    rect.bg_color = background;
    rect.radius = LV_RADIUS_CIRCLE;
    lv_draw_rect(layer, &rect, &avatar);
    lv_draw_rect(layer, &rect, &title);
    lv_draw_rect(layer, &rect, &caption);
    rect.bg_color = lv_color_mix(background, ink, LV_OPA_50);
    rect.radius = dot / 2;
    lv_draw_rect(layer, &rect, &card);
}

static inline void pxa_lvgl_default_app_icon_draw(lv_event_t *event) {
    lv_obj_t *icon = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(icon, &area);
    pxa_lvgl_draw_default_app_icon(lv_event_get_layer(event), &area,
        lv_obj_get_style_bg_color(icon, 0), lv_obj_get_style_text_color(icon, 0));
}

static inline lv_obj_t *pxa_lvgl_default_app_icon_create(lv_obj_t *parent, int32_t size,
                                                         lv_color_t background, lv_color_t ink) {
    lv_obj_t *icon = lv_obj_create(parent);
    lv_obj_remove_style_all(icon);
    lv_obj_set_clickable(icon, false);
    lv_obj_set_scrollable(icon, false);
    lv_obj_set_size(icon, size, size);
    lv_obj_set_style_bg_color(icon, background, 0);
    lv_obj_set_style_text_color(icon, ink, 0);
    lv_obj_add_event_cb(icon, pxa_lvgl_default_app_icon_draw, LV_EVENT_DRAW_MAIN, NULL);
    return icon;
}
#endif

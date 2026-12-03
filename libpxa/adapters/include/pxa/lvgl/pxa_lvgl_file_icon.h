/* SPDX-License-Identifier: MIT */
#ifndef PXA_LVGL_FILE_ICON_H
#define PXA_LVGL_FILE_ICON_H

#include "lvgl.h"

static inline void pxa_lvgl_draw_file_icon(lv_layer_t* layer, const lv_area_t* box, bool directory, lv_color_t color) {
    const int32_t size = lv_area_get_width(box);
    lv_draw_fill_dsc_t fill;
    lv_draw_fill_dsc_init(&fill);
    fill.color = color;
    fill.radius = LV_MAX(1, size / 14);
    if (directory) {
        const lv_area_t body = {box->x1 + size / 9, box->y1 + size / 3,
                                box->x2 - size / 9, box->y2 - size / 5};
        const lv_area_t tab = {body.x1, box->y1 + size / 5,
                               box->x1 + size / 2, body.y1 + fill.radius};
        lv_draw_fill(layer, &fill, &tab);
        lv_draw_fill(layer, &fill, &body);
    } else {
        const int32_t fold = LV_MAX(3, size / 5);
        const lv_area_t page = {box->x1 + size / 5, box->y1 + size / 10,
                                box->x2 - size / 5, box->y2 - size / 10};
        const lv_area_t body = {page.x1, page.y1 + fold, page.x2, page.y2};
        const lv_area_t spine = {page.x1, page.y1, page.x2 - fold, body.y1 + fill.radius};
        lv_draw_fill(layer, &fill, &spine);
        lv_draw_fill(layer, &fill, &body);
        lv_draw_triangle_dsc_t corner;
        lv_draw_triangle_dsc_init(&corner);
        corner.color = color;
        const int32_t crease = LV_MAX(1, size / 20);
        corner.p[0] = (lv_point_precise_t){spine.x2 + crease + 1, page.y1};
        corner.p[1] = (lv_point_precise_t){page.x2, body.y1 - crease - 1};
        corner.p[2] = (lv_point_precise_t){corner.p[0].x, corner.p[1].y};
        lv_draw_triangle(layer, &corner);
    }
}

#endif

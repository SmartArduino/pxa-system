#ifndef PXA_LVGL_BUTTON_H
#define PXA_LVGL_BUTTON_H

#include "lvgl.h"

static inline lv_obj_t *pxa_lvgl_button_create(lv_obj_t *parent) {
    lv_obj_t *button = lv_button_create(parent);
    if (button == NULL) return NULL;
    /* Retain the theme's pressed colors and transition without growing
     * past a scroll viewport or the edge of the display. */
    lv_obj_set_style_transform_width(button, 0, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(button, 0, LV_STATE_PRESSED);
    return button;
}

#endif

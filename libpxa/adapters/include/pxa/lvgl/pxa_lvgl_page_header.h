#ifndef PXA_LVGL_PAGE_HEADER_H
#define PXA_LVGL_PAGE_HEADER_H

#include "pxa_lvgl_symbol.h"
#include "pxa_lvgl_button.h"

/* The caller supplies positions, scaled dimensions and theme colors. */
typedef struct {
    lv_color_t foreground;
    lv_color_t action_background;
    lv_color_t action_pressed_background;
    const lv_font_t *title_font;
    int32_t action_size;
    int32_t gap;
} pxa_lvgl_page_header_style_t;

static inline lv_obj_t *pxa_lvgl_page_header_create(
    lv_obj_t *parent, int32_t width, int32_t height, const pxa_lvgl_page_header_style_t *style) {
    lv_obj_t *header = lv_obj_create(parent);
    if (header == NULL) return NULL;
    lv_obj_set_size(header, width, height);
    lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_radius(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_set_style_pad_column(header, style->gap, 0);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_clickable(header, false);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return header;
}

static inline lv_obj_t *pxa_lvgl_page_header_title_create(
    lv_obj_t *header, const char *text, const pxa_lvgl_page_header_style_t *style) {
    lv_obj_t *title = lv_label_create(header);
    if (title == NULL) return NULL;
    lv_label_set_text(title, text);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_color(title, style->foreground, 0);
    if (style->title_font != NULL) lv_obj_set_style_text_font(title, style->title_font, 0);
    lv_obj_set_flex_grow(title, 1);
    return title;
}

/* Add an icon or label as a child for actions other than Back. */
static inline lv_obj_t *pxa_lvgl_page_header_action_create(
    lv_obj_t *header, const pxa_lvgl_page_header_style_t *style,
    lv_event_cb_t clicked, void *context) {
    lv_obj_t *action = pxa_lvgl_button_create(header);
    if (action == NULL) return NULL;
    lv_obj_set_size(action, style->action_size, style->action_size);
    lv_obj_set_style_radius(action, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(action, style->action_background, 0);
    lv_obj_set_style_bg_color(action, style->action_pressed_background, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(action, 0, 0);
    lv_obj_set_style_shadow_width(action, 0, 0);
    lv_obj_set_style_pad_all(action, 0, 0);
    if (clicked != NULL) lv_obj_add_event_cb(action, clicked, LV_EVENT_CLICKED, context);
    return action;
}

static inline void pxa_lvgl_page_header_draw_back(lv_event_t *event) {
    lv_obj_t *button = lv_event_get_current_target(event);
    lv_area_t box;
    lv_obj_get_coords(button, &box);
    /* The 38-unit header button and 16-unit list indicator share a 12-unit glyph. */
    const int32_t pixels = (lv_area_get_width(&box) * 12 + 19) / 38;
    pxa_lvgl_draw_symbol(lv_event_get_layer(event), &box, pixels, PXA_LVGL_SYMBOL_LEFT,
                         lv_obj_get_style_text_color(button, 0));
}

static inline lv_obj_t *pxa_lvgl_page_header_back_create(
    lv_obj_t *header, const pxa_lvgl_page_header_style_t *style,
    lv_event_cb_t clicked, void *context) {
    lv_obj_t *action = pxa_lvgl_page_header_action_create(header, style, clicked, context);
    if (action == NULL) return NULL;
    lv_obj_set_style_text_color(action, style->foreground, 0);
    lv_obj_add_event_cb(action, pxa_lvgl_page_header_draw_back, LV_EVENT_DRAW_MAIN, NULL);
    return action;
}

#endif

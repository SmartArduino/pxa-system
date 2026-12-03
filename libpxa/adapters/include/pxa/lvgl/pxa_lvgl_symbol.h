/* SPDX-License-Identifier: MIT */
#ifndef PXA_LVGL_SYMBOL_H
#define PXA_LVGL_SYMBOL_H

#include "lvgl.h"

/* LVGL symbol codepoints for the built-in Font Awesome glyphs. */
typedef enum {
    PXA_LVGL_SYMBOL_CHECK = 0xf00c,
    PXA_LVGL_SYMBOL_LEFT = 0xf053,
    PXA_LVGL_SYMBOL_RIGHT = 0xf054,
} pxa_lvgl_symbol_t;

/* Pick among the bitmap sizes already enabled in this build. */
static inline const lv_font_t *pxa_lvgl_symbol_font(int32_t pixels) {
#if LV_FONT_MONTSERRAT_24
    if (pixels >= 22) return &lv_font_montserrat_24;
#endif
#if LV_FONT_MONTSERRAT_20
    if (pixels >= 19) return &lv_font_montserrat_20;
#endif
#if LV_FONT_MONTSERRAT_18
    if (pixels >= 17) return &lv_font_montserrat_18;
#endif
#if LV_FONT_MONTSERRAT_16
    if (pixels >= 15) return &lv_font_montserrat_16;
#endif
#if LV_FONT_MONTSERRAT_14
    if (pixels >= 13) return &lv_font_montserrat_14;
#endif
#if LV_FONT_MONTSERRAT_12
    return &lv_font_montserrat_12;
#else
    (void)pixels;
    return LV_FONT_DEFAULT;
#endif
}

/* Center the painted glyph, accounting for its side bearing and baseline. */
static inline void pxa_lvgl_draw_symbol(lv_layer_t *layer, const lv_area_t *box,
                                        int32_t pixels, pxa_lvgl_symbol_t symbol, lv_color_t color) {
    lv_font_glyph_dsc_t glyph;
    const lv_font_t *font = pxa_lvgl_symbol_font(pixels);
    if (!lv_font_get_glyph_dsc(font, &glyph, symbol, 0)) return;
    font = glyph.resolved_font;
    const lv_point_t origin = {
        box->x1 + (lv_area_get_width(box) - glyph.box_w) / 2 - glyph.ofs_x,
        box->y1 + (lv_area_get_height(box) - glyph.box_h) / 2
            - (font->line_height - font->base_line - glyph.box_h - glyph.ofs_y)
    };
    lv_draw_label_dsc_t ink;
    lv_draw_label_dsc_init(&ink);
    ink.font = font;
    ink.color = color;
    ink.text = symbol == PXA_LVGL_SYMBOL_CHECK ? LV_SYMBOL_OK :
               symbol == PXA_LVGL_SYMBOL_LEFT ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT;
    ink.flag = LV_TEXT_FLAG_FIT;
    const lv_area_t line = {origin.x, origin.y,
        origin.x + LV_MAX(glyph.adv_w, glyph.ofs_x + glyph.box_w) - 1,
        origin.y + font->line_height - 1};
    lv_draw_label(layer, &ink, &line);
}
#endif

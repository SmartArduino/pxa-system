#ifndef PXA_LVGL_LABEL_MOTION_H
#define PXA_LVGL_LABEL_MOTION_H

#include "lvgl.h"

/* Zero initialize one state per label and keep it alive until the label is
 * deleted. State and the animation are reused for repeated slides. */
typedef struct {
    lv_obj_t *label;
    lv_area_t ink;
    int32_t offset;
    int32_t margin;
    bool draw_events;
} pxa_lvgl_label_motion_t;

static inline void pxa_lvgl_label_motion_margin(lv_event_t *event) {
    const pxa_lvgl_label_motion_t *motion = (const pxa_lvgl_label_motion_t *)lv_event_get_user_data(event);
    const int32_t *margin = (const int32_t *)lv_event_get_param(event);
    lv_event_set_ext_draw_size(event, *margin + motion->margin);
}

static inline void pxa_lvgl_label_motion_draw(lv_event_t *event) {
    pxa_lvgl_label_motion_t *motion = (pxa_lvgl_label_motion_t *)lv_event_get_user_data(event);
    if (motion->offset == 0) return;
    lv_draw_task_t *task = lv_event_get_draw_task(event);
    lv_draw_label_dsc_t *text = lv_draw_task_get_label_dsc(task);
    if (text == NULL) return;
    text->ofs_x += motion->offset;

    /* Use LVGL's measured label bounds and keep them relative to the label. */
    lv_area_t ink, owner;
    lv_draw_task_get_area(task, &ink);
    lv_obj_get_coords(motion->label, &owner);
    const int32_t width = lv_area_get_width(&ink);
    const int32_t line_height = text->font->line_height;
    if (text->text_size.y <= line_height && text->text_size.x > 0 &&
        text->text_size.x < width && text->align != LV_TEXT_ALIGN_AUTO) {
        const int32_t remaining = width - text->text_size.x;
        if (text->align == LV_TEXT_ALIGN_RIGHT) ink.x1 += remaining;
        else if (text->align == LV_TEXT_ALIGN_CENTER) ink.x1 += remaining / 2;
        ink.x2 = ink.x1 + text->text_size.x - 1;
    }
    lv_area_increase(&ink, line_height / 4, line_height / 4);
    lv_area_move(&ink, -owner.x1, -owner.y1);
    motion->ink = ink;
}

static inline void pxa_lvgl_label_motion_offset(void *context, int32_t offset) {
    pxa_lvgl_label_motion_t *motion = (pxa_lvgl_label_motion_t *)context;
    const int32_t previous = motion->offset;
    motion->offset = offset;
    lv_obj_set_send_draw_task_events(motion->label, motion->draw_events || offset != 0);
    if (motion->ink.x2 < motion->ink.x1) {
        lv_obj_invalidate(motion->label);
        return;
    }

    lv_area_t owner, damage = motion->ink;
    lv_obj_get_coords(motion->label, &owner);
    /* Keep the stationary text origin inside the rasterizer's clip area. */
    damage.x1 += LV_MIN(0, LV_MIN(previous, offset));
    damage.x2 += LV_MAX(0, LV_MAX(previous, offset));
    lv_area_move(&damage, owner.x1, owner.y1);
    (void)lv_obj_invalidate_area(motion->label, &damage);
}

static inline void pxa_lvgl_label_motion_deleted(lv_event_t *event) {
    pxa_lvgl_label_motion_t *motion = (pxa_lvgl_label_motion_t *)lv_event_get_user_data(event);
    lv_anim_delete(motion, pxa_lvgl_label_motion_offset);
    motion->label = NULL;
    motion->offset = motion->margin = 0;
}

static inline void pxa_lvgl_label_motion_stop(pxa_lvgl_label_motion_t *motion) {
    lv_anim_delete(motion, pxa_lvgl_label_motion_offset);
    if (motion->label != NULL && motion->offset != 0)
        pxa_lvgl_label_motion_offset(motion, 0);
}

/* Slides glyphs horizontally in physical pixels without moving the layout.
 * A zero duration stops the slide. NULL easing uses ease-out. */
static inline bool pxa_lvgl_label_slide_in(
    pxa_lvgl_label_motion_t *motion, lv_obj_t *label, int32_t from_x,
    uint32_t duration_ms, lv_anim_path_cb_t easing) {
    if (label == NULL || !lv_obj_has_class(label, &lv_label_class) ||
        (motion->label != NULL && motion->label != label)) return false;
    pxa_lvgl_label_motion_stop(motion);
    from_x = LV_CLAMP(-LV_COORD_MAX / 4, from_x, LV_COORD_MAX / 4);
    if (from_x == 0 || duration_ms == 0) return true;
    if (motion->label == NULL) {
        if (!lv_obj_add_event_cb(label, pxa_lvgl_label_motion_draw, LV_EVENT_DRAW_TASK_ADDED, motion) ||
            !lv_obj_add_event_cb(label, pxa_lvgl_label_motion_margin, LV_EVENT_REFR_EXT_DRAW_SIZE, motion) ||
            !lv_obj_add_event_cb(label, pxa_lvgl_label_motion_deleted, LV_EVENT_DELETE, motion)) {
            lv_obj_remove_event_cb_with_user_data(label, pxa_lvgl_label_motion_draw, motion);
            lv_obj_remove_event_cb_with_user_data(label, pxa_lvgl_label_motion_margin, motion);
            return false;
        }
        motion->label = label;
        motion->draw_events = lv_obj_is_send_draw_task_events(label);
    }
    motion->ink.x1 = 0;
    motion->ink.x2 = -1;
    if (LV_ABS(from_x) > motion->margin) {
        motion->margin = LV_ABS(from_x);
        lv_obj_refresh_ext_draw_size(label);
    }
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, motion);
    lv_anim_set_exec_cb(&animation, pxa_lvgl_label_motion_offset);
    lv_anim_set_values(&animation, from_x, 0);
    lv_anim_set_duration(&animation, duration_ms);
    lv_anim_set_path_cb(&animation, easing != NULL ? easing : lv_anim_path_ease_out);
    return lv_anim_start(&animation) != NULL;
}

#endif

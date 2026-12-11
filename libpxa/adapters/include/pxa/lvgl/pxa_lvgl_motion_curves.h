#ifndef PXA_LVGL_MOTION_CURVES_H
#define PXA_LVGL_MOTION_CURVES_H

#include "lvgl.h"
#include "pxa/tween.h"

/* Fit a critically damped spring, starting at rest, to the animation duration.
 * The curve reaches the target exactly and stays inside the endpoints. */
static inline int32_t pxa_lvgl_motion_path_critical_damped(const lv_anim_t *animation) {
    if (animation->act_time >= animation->duration) return animation->end_value;
    if (animation->act_time <= 0) return animation->start_value;
    const uint16_t phase = pxa_tween_phase(PXA_TWEEN_CRITICAL_DAMPED,
        (uint32_t)animation->act_time, (uint32_t)animation->duration);
    return pxa_tween_lerp(animation->start_value, animation->end_value, phase);
}

#endif

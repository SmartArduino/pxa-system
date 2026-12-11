#ifndef PXA_LVGL_MOTION_H
#define PXA_LVGL_MOTION_H

#include "lvgl.h"
#include "pxa/tween.h"

enum { PXA_LVGL_MOTION_MAX_TRACKS = 4, PXA_LVGL_MOTION_PROGRESS = 65535 };

typedef struct {
    int32_t from;
    int32_t to;
} pxa_lvgl_motion_track_t;

/* Values are valid for the duration of one callback. Apply the whole frame
 * here before publishing damage or a new application surface. */
typedef void (*pxa_lvgl_motion_frame_cb_t)(void *context, const int32_t *values, size_t count);
typedef void (*pxa_lvgl_motion_done_cb_t)(void *context);

typedef struct {
    const pxa_lvgl_motion_track_t *tracks;
    size_t count;
    uint32_t duration_ms;
    lv_anim_path_cb_t easing;
    pxa_lvgl_motion_frame_cb_t frame;
    pxa_lvgl_motion_done_cb_t completed;
    void *context;
} pxa_lvgl_motion_spec_t;

/* Zero-initialize and keep at a stable address until detached or its owner is
 * deleted. Run on the LVGL owner thread. Callbacks can control the motion;
 * keep the state storage alive until the calling operation returns. */
typedef struct {
    lv_obj_t *owner;
    lv_event_dsc_t *delete_event;
    pxa_lvgl_motion_frame_cb_t frame;
    pxa_lvgl_motion_done_cb_t completed;
    void *context;
    pxa_lvgl_motion_track_t tracks[PXA_LVGL_MOTION_MAX_TRACKS];
    int32_t values[PXA_LVGL_MOTION_MAX_TRACKS];
    uint32_t revision;
    uint8_t count;
    bool running;
} pxa_lvgl_motion_t;

static inline bool pxa_lvgl_motion_is_running(const pxa_lvgl_motion_t *motion) {
    return motion->running;
}

/* Leave the last applied values in place and suppress completion. */
static inline void pxa_lvgl_motion_cancel(pxa_lvgl_motion_t *motion) {
    ++motion->revision;
    if (!motion->running) return;
    motion->running = false;
    /* The motion's address is reserved for its one LVGL animation. */
    lv_anim_delete(motion, NULL);
}

static inline void pxa_lvgl_motion_detach(pxa_lvgl_motion_t *motion) {
    pxa_lvgl_motion_cancel(motion);
    if (motion->owner != NULL)
        lv_obj_remove_event_dsc(motion->owner, motion->delete_event);
    motion->owner = NULL;
    motion->delete_event = NULL;
    motion->count = 0;
}

static inline void pxa_lvgl_motion_owner_deleted(lv_event_t *event) {
    pxa_lvgl_motion_t *motion = (pxa_lvgl_motion_t *)lv_event_get_user_data(event);
    if (lv_event_get_target_obj(event) != motion->owner) return;
    pxa_lvgl_motion_cancel(motion);
    motion->owner = NULL;
    motion->delete_event = NULL;
    motion->count = 0;
}

static inline void pxa_lvgl_motion_apply(pxa_lvgl_motion_t *motion, int32_t progress, bool force) {
    int32_t frame_values[PXA_LVGL_MOTION_MAX_TRACKS];
    const int32_t phase = LV_CLAMP(0, progress, PXA_LVGL_MOTION_PROGRESS);
    bool changed = force;
    for (uint8_t i = 0; i < motion->count; ++i) {
        const pxa_lvgl_motion_track_t *track = &motion->tracks[i];
        const int32_t sample = pxa_tween_lerp(track->from, track->to, (uint16_t)phase);
        frame_values[i] = sample;
        if (motion->values[i] != sample) changed = true;
        motion->values[i] = sample;
    }
    if (changed) motion->frame(motion->context, frame_values, motion->count);
}

static inline void pxa_lvgl_motion_end(pxa_lvgl_motion_t *motion, bool force) {
    if (!motion->running) return;
    const uint32_t revision = motion->revision;
    motion->running = false;
    pxa_lvgl_motion_apply(motion, PXA_LVGL_MOTION_PROGRESS, force);
    if (motion->revision == revision && motion->completed != NULL)
        motion->completed(motion->context);
}

static inline void pxa_lvgl_motion_step(void *object, int32_t progress) {
    pxa_lvgl_motion_t *motion = (pxa_lvgl_motion_t *)object;
    if (motion->running) pxa_lvgl_motion_apply(motion, progress, false);
}

static inline void pxa_lvgl_motion_ready(lv_anim_t *animation) {
    pxa_lvgl_motion_end((pxa_lvgl_motion_t *)animation->var, false);
}

/* Settle at the target and deliver completion once. */
static inline void pxa_lvgl_motion_finish(pxa_lvgl_motion_t *motion) {
    if (!motion->running) return;
    lv_anim_delete(motion, NULL);
    pxa_lvgl_motion_end(motion, false);
}

static inline void pxa_lvgl_motion_schedule(pxa_lvgl_motion_t *motion, uint32_t duration_ms,
                                            lv_anim_path_cb_t easing, bool first_frame) {
    motion->running = true;
    bool has_delta = false;
    for (uint8_t i = 0; i < motion->count; ++i)
        if (motion->tracks[i].from != motion->tracks[i].to) has_delta = true;
    if (duration_ms != 0 && has_delta) {
        lv_anim_t animation;
        lv_anim_init(&animation);
        lv_anim_set_var(&animation, motion);
        lv_anim_set_exec_cb(&animation, pxa_lvgl_motion_step);
        lv_anim_set_completed_cb(&animation, pxa_lvgl_motion_ready);
        lv_anim_set_early_apply(&animation, false);
        lv_anim_set_values(&animation, 0, PXA_LVGL_MOTION_PROGRESS);
        lv_anim_set_duration(&animation, duration_ms);
        lv_anim_set_path_cb(&animation, easing != NULL ? easing : lv_anim_path_ease_out);
        if (lv_anim_start(&animation) != NULL) {
            if (first_frame) pxa_lvgl_motion_apply(motion, 0, true);
            return;
        }
    }
    pxa_lvgl_motion_end(motion, first_frame);
}

/* Start a single time-based transition. Copies tracks from the spec. Zero
 * duration or failure to schedule settles synchronously. Easing receives a
 * normalized 0..65535 range, with samples bounded to the endpoints. */
static inline bool pxa_lvgl_motion_start(pxa_lvgl_motion_t *motion, lv_obj_t *owner,
                                        const pxa_lvgl_motion_spec_t *spec) {
    if (owner == NULL || spec == NULL || spec->frame == NULL || spec->tracks == NULL ||
        spec->count == 0 || spec->count > PXA_LVGL_MOTION_MAX_TRACKS ||
        spec->duration_ms > INT32_MAX / 2u) return false;
    if (motion->owner != owner) {
        lv_event_dsc_t *event = lv_obj_add_event_cb(
            owner, pxa_lvgl_motion_owner_deleted, LV_EVENT_DELETE, motion);
        if (event == NULL) return false;
        pxa_lvgl_motion_detach(motion);
        motion->owner = owner;
        motion->delete_event = event;
    } else {
        pxa_lvgl_motion_cancel(motion);
    }
    motion->count = (uint8_t)spec->count;
    motion->frame = spec->frame;
    motion->completed = spec->completed;
    motion->context = spec->context;
    for (uint8_t i = 0; i < motion->count; ++i) {
        motion->tracks[i] = spec->tracks[i];
        motion->values[i] = spec->tracks[i].from;
    }
    pxa_lvgl_motion_schedule(motion, spec->duration_ms, spec->easing, true);
    return true;
}

/* Redirect from the last delivered frame, keeping its position continuous.
 * The new easing starts from its own initial slope. */
static inline bool pxa_lvgl_motion_retarget(pxa_lvgl_motion_t *motion, const int32_t *targets,
                                            size_t count, uint32_t duration_ms,
                                            lv_anim_path_cb_t easing) {
    if (motion->owner == NULL || targets == NULL || count != motion->count ||
        duration_ms > INT32_MAX / 2u) return false;
    pxa_lvgl_motion_cancel(motion);
    for (uint8_t i = 0; i < motion->count; ++i) {
        motion->tracks[i].from = motion->values[i];
        motion->tracks[i].to = targets[i];
    }
    pxa_lvgl_motion_schedule(motion, duration_ms, easing, false);
    return true;
}

#endif

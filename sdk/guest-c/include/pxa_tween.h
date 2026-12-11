/* Generated from libpxa/include/pxa/tween.h. */
#ifndef PXA_TWEEN_H
#define PXA_TWEEN_H

#include <stdint.h>

typedef enum {
    PXA_TWEEN_LINEAR,
    PXA_TWEEN_EASE_OUT_CUBIC,
    PXA_TWEEN_CRITICAL_DAMPED
} pxa_tween_curve_t;

/* Unsigned magnitude keeps both INT32 endpoints representable. Split large
 * distances into whole 65535-unit ranges and a remainder before scaling. */
static inline int32_t pxa_tween_lerp(int32_t from, int32_t to, uint16_t phase) {
    const uint32_t distance = to >= from ? (uint32_t)to - (uint32_t)from
                                         : (uint32_t)from - (uint32_t)to;
    uint32_t step;
    if (distance <= UINT16_MAX) {
        step = (distance * phase + 32767u) / 65535u;
    } else {
        step = (distance / 65535u) * phase +
               ((distance % 65535u) * phase + 32767u) / 65535u;
    }
    return (int32_t)(to >= from ? (int64_t)from + step : (int64_t)from - step);
}

/* Scale a full-travel duration to the remaining distance, rounding up.
 * Inputs use the same distance units. An empty range settles immediately. */
static inline uint16_t pxa_tween_remaining_ms(uint16_t full_ms, uint16_t remaining,
                                             uint16_t full_distance) {
    if (full_distance == 0) return 0;
    if (remaining >= full_distance) return full_ms;
    return (uint16_t)(((uint32_t)full_ms * remaining + full_distance - 1u) / full_distance);
}

/* Compute one time-based phase for all properties on the same timeline.
 * The result ranges from 0 to 65535. A missed frame samples the current time. */
static inline uint16_t pxa_tween_phase(pxa_tween_curve_t curve, uint32_t elapsed_ms,
                                       uint32_t duration_ms) {
    if (elapsed_ms >= duration_ms) return UINT16_MAX;
    if (curve == PXA_TWEEN_CRITICAL_DAMPED) {
        /* Normalized samples of 1 - (1 + t) * exp(-t) over [0, 6]. */
        static const uint16_t samples[] = {
            0, 3667, 11562, 20682, 29490, 37288, 43847, 49179, 53411,
            56708, 59242, 61168, 62617, 63701, 64505, 65099, 65535,
        };
        const uint32_t phase = elapsed_ms <= UINT32_MAX / 4096u
            ? elapsed_ms * 4096u / duration_ms
            : (uint32_t)((uint64_t)elapsed_ms * 4096u / duration_ms);
        const uint32_t index = phase / 256u;
        const uint32_t fraction = phase % 256u;
        return (uint16_t)(samples[index] +
            ((samples[index + 1] - samples[index]) * fraction + 128u) / 256u);
    }
    const uint32_t phase = elapsed_ms <= UINT32_MAX / 65535u
        ? elapsed_ms * 65535u / duration_ms
        : (uint32_t)((uint64_t)elapsed_ms * 65535u / duration_ms);
    if (curve == PXA_TWEEN_EASE_OUT_CUBIC) {
        const uint32_t left = 65535u - phase;
        const uint32_t square = (left * left + 32767u) / 65535u;
        return (uint16_t)(65535u - (square * left + 32767u) / 65535u);
    }
    return (uint16_t)phase;
}

/* Sample once per presented frame with a monotonic millisecond tick. Unsigned
 * elapsed time also handles a tick wrap within the transition. A zero-initialized
 * tween is at rest at zero. Duration is 0..65535 ms. */
typedef struct {
    int32_t from, to;
    uint32_t start_ms;
    uint16_t duration_ms;
    pxa_tween_curve_t curve;
} pxa_tween_t;

static inline int32_t pxa_tween_sample(pxa_tween_t *tween, uint32_t now_ms) {
    const uint32_t elapsed = now_ms - tween->start_ms;
    if (elapsed >= tween->duration_ms) {
        tween->duration_ms = 0;
        return tween->to;
    }
    return pxa_tween_lerp(tween->from, tween->to,
                          pxa_tween_phase(tween->curve, elapsed, tween->duration_ms));
}

/* The new segment begins at the old curve's position at now_ms. */
static inline void pxa_tween_retarget(pxa_tween_t *tween, int32_t target,
                                      uint32_t now_ms, uint16_t duration_ms,
                                      pxa_tween_curve_t curve) {
    tween->from = pxa_tween_sample(tween, now_ms);
    tween->to = target;
    tween->start_ms = now_ms;
    tween->duration_ms = tween->from == target ? 0 : duration_ms;
    tween->curve = curve;
}

/* Repeated state notifications for the same target keep its arrival time. */
static inline void pxa_tween_set_target(pxa_tween_t *tween, int32_t target,
                                        uint32_t now_ms, uint16_t duration_ms,
                                        pxa_tween_curve_t curve) {
    if (target != tween->to)
        pxa_tween_retarget(tween, target, now_ms, duration_ms, curve);
}

#endif

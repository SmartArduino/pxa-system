#undef NDEBUG
#include "pxa/tween.h"

#include <assert.h>
#include <limits.h>
#include <stddef.h>

static void check_interpolation(void) {
    const int32_t endpoints[] = {INT32_MIN, -65536, -32768, 0, 65535, 65536, INT32_MAX};
    for (size_t i = 0; i < sizeof(endpoints) / sizeof(*endpoints); ++i) {
        for (size_t j = 0; j < sizeof(endpoints) / sizeof(*endpoints); ++j) {
            const int32_t from = endpoints[i], to = endpoints[j];
            const int64_t delta = (int64_t)to - from;
            for (uint32_t t = 0; t <= UINT16_MAX; ++t) {
                const int64_t rounded = delta * t + (delta < 0 ? -32767 : 32767);
                assert(pxa_tween_lerp(from, to, (uint16_t)t) == from + rounded / 65535);
            }
        }
    }
}

int main(void) {
    check_interpolation();
    for (int c = PXA_TWEEN_LINEAR; c <= PXA_TWEEN_CRITICAL_DAMPED; ++c) {
        const pxa_tween_curve_t curve = (pxa_tween_curve_t)c;
        uint16_t previous = 0;
        for (uint32_t t = 0; t <= UINT16_MAX; ++t) {
            const uint16_t phase = pxa_tween_phase(curve, t, UINT16_MAX);
            assert(phase >= previous);
            assert(phase == pxa_tween_phase(curve, t * 65537u, UINT32_MAX));
            previous = phase;
        }
        assert(previous == UINT16_MAX && pxa_tween_phase(curve, 0, 0) == UINT16_MAX);
    }
    assert(pxa_tween_remaining_ms(220, 1, 256) == 1);
    assert(pxa_tween_remaining_ms(220, 128, 256) == 110);
    assert(pxa_tween_remaining_ms(220, 257, 256) == 220);
    assert(pxa_tween_remaining_ms(UINT16_MAX, 65534, UINT16_MAX) == 65534);
    assert(pxa_tween_remaining_ms(UINT16_MAX, 1, 0) == 0);
    pxa_tween_t state = {0};
    pxa_tween_set_target(&state, 100, 0, 100, PXA_TWEEN_CRITICAL_DAMPED);
    pxa_tween_set_target(&state, 100, 90, 100, PXA_TWEEN_CRITICAL_DAMPED);
    assert(state.start_ms == 0 && pxa_tween_sample(&state, 100) == 100);
    const uint32_t start = UINT32_MAX - 30;
    pxa_tween_t tween = {0};
    pxa_tween_retarget(&tween, 100, start, 100, PXA_TWEEN_LINEAR);
    assert(pxa_tween_sample(&tween, start + 50) == 50);
    pxa_tween_retarget(&tween, -50, start + 50, 100, PXA_TWEEN_EASE_OUT_CUBIC);
    assert(pxa_tween_sample(&tween, start + 50) == 50);
    const int32_t middle = pxa_tween_sample(&tween, start + 100);
    assert(middle == -37 || middle == -38);
    assert(pxa_tween_sample(&tween, start + 200) == -50 && !tween.duration_ms);
    assert(pxa_tween_sample(&tween, start + 51) == -50);
    pxa_tween_retarget(&tween, INT32_MAX, 200, 0, PXA_TWEEN_LINEAR);
    assert(pxa_tween_sample(&tween, 200) == INT32_MAX);
    pxa_tween_retarget(&tween, INT32_MAX, 200, UINT16_MAX, PXA_TWEEN_LINEAR);
    assert(!tween.duration_ms);
    return 0;
}

/* Direct numerical regression for the private scanline kernel. Including the
 * implementation keeps this test from adding a production ABI or test hook. */
#undef NDEBUG
#include "../src/services/game_render/raster.c"
#include <assert.h>

static uint32_t random_state = UINT32_C(0x416cf251);
static uint32_t next_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void test_polygon_area(void) {
    raster_vertex_t vertices[4] = {0};
    for (unsigned trial = 0; trial < 3000; ++trial) {
        for (unsigned i = 0; i < 4; ++i) {
            vertices[i].x = (int16_t)next_random();
            vertices[i].y = (int16_t)next_random();
        }
        if (trial == 0) {
            vertices[0].x = vertices[3].x = vertices[0].y = vertices[1].y = INT16_MIN;
            vertices[1].x = vertices[2].x = vertices[2].y = vertices[3].y = INT16_MAX;
        } else if (trial % 4 == 0) {
            vertices[3] = vertices[2];
        }
        for (uint8_t count = 3; count <= 4; ++count) {
            int64_t expected = 0;
            for (unsigned i = 0; i < count; ++i) {
                const raster_vertex_t *a = &vertices[i];
                const raster_vertex_t *b = &vertices[(i + 1) % count];
                expected += (int64_t)a->x * b->y - (int64_t)a->y * b->x;
            }
            assert(polygon_area2(vertices, count) == expected);
        }
    }
}

static void test_constant_depth_projection(void) {
    for (uint32_t w = 2; w <= UINT16_MAX; ++w) {
        const uint32_t multiplier = UINT32_MAX / w + 1u;
        const int32_t multiple = (RASTER_PERSPECTIVE_UV_LIMIT / (int32_t)w) *
                                 (int32_t)w;
        const int32_t inputs[] = {
            INT32_MIN, -RASTER_PERSPECTIVE_UV_LIMIT, -multiple - 1,
            -multiple, -multiple + 1, -1, 0, 1, multiple - 1, multiple,
            multiple + 1, RASTER_PERSPECTIVE_UV_LIMIT, INT32_MAX,
            (int32_t)(next_random() % (2u * RASTER_PERSPECTIVE_UV_LIMIT)) -
                RASTER_PERSPECTIVE_UV_LIMIT,
        };
        for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i)
            assert(painter_project_constant_depth(inputs[i], w, multiplier) ==
                   painter_texture_q8(inputs[i], (int32_t)w));
    }
}

/* A perspective face uses one UV representation for its entire edge.
 * Exercise the first and last covered centers for every possible positive
 * Q4 height, including clipped starts and the two extreme depth directions.
 * The intervening depth steps are monotone. */
static void test_perspective_edge_depth(void) {
    for (int32_t dy = 1; dy <= UINT16_MAX; ++dy) {
        // End just past a pixel center, so even a one-subpixel edge has a row.
        const int16_t bottom = dy <= UINT16_MAX - 6 ? INT16_MAX - 6 : INT16_MAX;
        const int32_t top = bottom - dy;
        const raster_vertex_t a = {.y = (int16_t)top, .u = 8, .v = -3};
        const raster_vertex_t b = {.y = bottom, .u = -2, .v = 7};
        const int32_t first = painter_row_ceil(a.y) > 0 ? painter_row_ceil(a.y) : 0;
        const int32_t last = painter_row_ceil(b.y) - 1;
        for (int direction = 0; direction < 2; ++direction) {
            const int32_t wa = (int32_t)reciprocal_depth(direction ? UINT16_MAX : 1);
            const int32_t wb = (int32_t)reciprocal_depth(direction ? 1 : UINT16_MAX);
            raster_painter_edge_t edge;
            assert(painter_setup_edge(&a, &b, first, wa, wb, 1, &edge));
            const int64_t last_w = edge.w + (int64_t)(last - first) * edge.dw;
            assert(edge.w > 0 && last_w > 0);
            assert(painter_setup_edge(&a, &b, last, wa, wb, 1, &edge));
            assert(edge.w == last_w);
            const int32_t u0 = (int32_t)a.u * wa;
            const int32_t du = (int32_t)((float)((int32_t)b.u * wb - u0) *
                                         (16.0f / (float)dy));
            const int32_t offset = last * 16 + 8 - top;
            assert(edge.u == u0 + (((int64_t)du * offset) >> 4));
        }
    }
}

/* An off-screen Q4 rectangle maps each visible pixel center to the
 * matching texel. Both axes can span almost the full wire coordinate range. */
static void test_clipped_texture_coordinates(void) {
    enum { width = 9, height = 6, stride = 12 };
    const int16_t x[] = {INT16_MIN, INT16_MAX, INT16_MAX, INT16_MIN};
    const int16_t y[] = {INT16_MIN, INT16_MIN, INT16_MAX, INT16_MAX};
    uint8_t texels[16 * 16];
    uint16_t palette[256], pixels[height * stride], depth[height * stride];
    const pxa_raster_texture_t texture = {texels, 16, 16};
    const pxa_raster_target_t target = {
        .width = width, .height = height, .stride_pixels = stride,
        .depth_stride_pixels = stride, .pixels = pixels, .depth_pixels = depth,
        .scratch_mode = PXA_RASTER_SCRATCH_DEPTH16,
    };
    for (unsigned i = 0; i < 256; ++i) {
        texels[i] = (uint8_t)i;
        palette[i] = (uint16_t)(1 + i);
    }
    for (int affine = 0; affine <= 1; ++affine) {
        for (int reverse = 0; reverse <= 1; ++reverse) {
            raster_vertex_t vertices[4];
            for (int i = 0; i < 4; ++i) {
                vertices[i] = (raster_vertex_t){
                    .x = x[i], .y = y[i], .depth = UINT16_MAX,
                    .u = reverse ? -1 - x[i] : x[i],
                    .v = reverse ? -1 - y[i] : y[i],
                };
            }
            memset(pixels, 0, sizeof(pixels));
            memset(depth, 0, sizeof(depth));
            const uint8_t flags = PXA_RASTER_QUAD_PAINTER |
                PXA_RASTER_QUAD_LIT_PALETTE | (affine ? PXA_RASTER_QUAD_AFFINE_UV : 0);
            assert(draw_painter_polygon(vertices, 4, flags, 0, &texture, palette,
                                        &target, 1, height - 1, 3) == width * (height - 2));
            for (int row = 0; row < height; ++row) {
                for (int col = 0; col < stride; ++col) {
                    const int visible = row > 0 && row < height - 1 && col < width;
                    const unsigned u = (unsigned)(reverse ? -1 - col : col) & 15u;
                    const unsigned v = (unsigned)(reverse ? -1 - row : row) & 15u;
                    assert(pixels[row * stride + col] ==
                           (visible ? palette[v * 16 + u] : 0));
                    assert(depth[row * stride + col] ==
                           (visible ? reciprocal_depth(UINT16_MAX) : 0));
                }
            }
        }
    }
}

static void test_flat_triangle_coverage(void) {
    enum { width = 37, height = 19, stride = 41 };
    uint16_t pixels[height * stride];
    const pxa_raster_target_t target = {
        .width = width, .height = height, .stride_pixels = stride, .pixels = pixels,
    };
    for (unsigned trial = 0; trial < 3000; ++trial) {
        raster_vertex_t vertices[3] = {0};
        for (unsigned index = 0; index < 3; ++index) {
            vertices[index].x = trial % 4 == 0 ? (int16_t)next_random()
                : (int16_t)((int32_t)(next_random() % (width * 24)) - width * 4);
            vertices[index].y = trial % 4 == 0 ? (int16_t)next_random()
                : (int16_t)((int32_t)(next_random() % (height * 24)) - height * 4);
        }
        if (trial % 5 == 0) vertices[0].y = vertices[1].y = 8;
        if (trial % 7 == 0) vertices[1].x = vertices[2].x = 24;
        const uint16_t begin = next_random() % height;
        const uint16_t end = begin + 1 + next_random() % (height - begin);
        const int64_t area = edge(vertices, vertices + 1, vertices[2].x, vertices[2].y);
        memset(pixels, 0, sizeof(pixels));
        const uint32_t covered = draw_triangle(vertices, vertices + 1, vertices + 2,
            0x6bad, NULL, NULL, 0, &target, begin, end);
        uint32_t expected = 0;
        for (int row = 0; row < height; ++row) {
            for (int col = 0; col < stride; ++col) {
                int inside = area != 0 && col < width && row >= begin && row < end;
                for (unsigned index = 0; inside && index < 3; ++index) {
                    const int64_t weight = edge(&vertices[index], &vertices[(index + 1) % 3],
                                                col * 16 + 8, row * 16 + 8);
                    inside = area < 0 ? weight <= 0 : weight >= 0;
                }
                expected += inside;
                assert(pixels[row * stride + col] == (inside ? 0x6bad : 0));
            }
        }
        assert(covered == expected);
    }
}

static void test_texture_spans(const uint8_t *texels, const uint16_t *palette) {
    const int32_t steps[] = {0, -1, 1, -65536, 65536, INT32_MIN, INT32_MAX};
    for (unsigned trial = 0; trial < 5000; ++trial) {
        _Alignas(4) uint16_t actual[516], expected[516];
        const uint32_t offset = 1u + (trial & 1u);
        const uint32_t count = trial < 32 ? trial / 2 : next_random() % 514;
        const uint8_t width_log2 = next_random() % 9;
        const uint32_t width = 1u << width_log2;
        const uint32_t height = 1u << (next_random() % 9);
        const uint32_t start_u = next_random(), start_v = next_random();
        const int32_t delta_u = (int32_t)next_random();
        const int32_t delta_v = trial % 3 ? steps[trial % 7] : (int32_t)next_random();
        for (int mode = 0; mode < 4; ++mode) {
            const int transparent = mode & 1, blend = mode >> 1;
            memset(actual, 0xa5, sizeof(actual));
            memcpy(expected, actual, sizeof(actual));
            for (uint32_t index = 0; index < count; ++index) {
                const uint32_t col = ((start_u + index * (uint32_t)delta_u) >> 16) % width;
                const uint32_t row = ((start_v + index * (uint32_t)delta_v) >> 16) % height;
                const uint8_t texel = texels[row * width + col];
                if (transparent && !texel) continue;
                expected[offset + index] = blend ? blend_rgb565_75(0xa5a5, palette[texel])
                                                  : palette[texel];
            }
            painter_span_textured(actual + offset, count, start_u, start_v, delta_u, delta_v,
                                  texels, palette, width - 1u, height - 1u, width_log2,
                                  transparent, blend);
            assert(memcmp(actual, expected, sizeof(actual)) == 0);
        }
    }
}

int main(void) {
    static uint8_t texels[256 * 256];
    uint16_t palette[256];
    for (unsigned i = 0; i < sizeof(texels); ++i)
        texels[i] = i % 5 == 0 ? 0 : (uint8_t)(i ^ (i >> 8));
    for (unsigned i = 0; i < 256; ++i) {
        palette[i] = (uint16_t)next_random();
    }
    for (unsigned trial = 0; trial < 3000; ++trial) {
        uint16_t actual[66], expected[66], depths[66], expected_depths[66];
        const uint32_t count = next_random() % 65;
        const uint8_t width_log2 = next_random() % 9;
        const uint32_t width = 1u << width_log2;
        const uint32_t height = 1u << (next_random() % 9);
        const uint32_t u = next_random(), v = next_random();
        const int32_t du = (int32_t)(next_random() % 524289) - 262144;
        const int32_t dv = (int32_t)(next_random() % 524289) - 262144;
        const int32_t initial[] = {
            INT32_MIN, -1, 0, 1, 65534, 65535, 65536, 80000, INT32_MAX};
        const int32_t steps[] = {INT32_MIN, INT32_MAX, -65536, 65536};
        const int32_t w = trial % 2 ? initial[trial % 9]
                                     : (int32_t)(next_random() % 80001);
        const int32_t dw = trial % 3 ? (int32_t)(next_random() % 2001) - 1000
                                    : steps[trial % 4];
        const int transparent = trial % 2;
        uint32_t expected_covered = 0;
        for (unsigned i = 0; i < 66; ++i) {
            actual[i] = expected[i] = (uint16_t)next_random();
            depths[i] = expected_depths[i] = (uint16_t)next_random();
        }
        // Independent per-pixel oracle: evaluate each interpolant from its
        // origin, without the kernel's incremental steps or endpoint shortcut.
        for (uint32_t i = 0; i < count; ++i) {
            int64_t z = (int64_t)w + (int64_t)i * dw;
            if (z > UINT16_MAX) z = UINT16_MAX;
            if (z <= 0 || z <= expected_depths[i + 1]) continue;
            const uint32_t tx = ((u + (uint32_t)du * i) >> 16) & (width - 1u);
            const uint32_t ty = ((v + (uint32_t)dv * i) >> 16) & (height - 1u);
            const uint8_t texel = texels[ty * width + tx];
            if (transparent && texel == 0) continue;
            expected[i + 1] = palette[texel];
            expected_depths[i + 1] = (uint16_t)z;
            ++expected_covered;
        }
        assert(painter_span_depth_textured(actual + 1, depths + 1, count,
            u, v, du, dv, texels, palette, width - 1u, height - 1u,
            width_log2, w, dw, transparent) == expected_covered);
        assert(memcmp(actual, expected, sizeof(actual)) == 0);
        assert(memcmp(depths, expected_depths, sizeof(depths)) == 0);
    }
    for (unsigned trial = 0; trial < 3000; ++trial) {
        uint16_t actual[66], expected[66], depths[66], expected_depths[66];
        const uint32_t count = next_random() % 65;
        const int32_t initial[] = {
            INT32_MIN, -1, 0, 1, 65534, 65535, 65536, INT32_MAX};
        const int32_t steps[] = {0, 1, -1, INT32_MIN, INT32_MAX};
        const int32_t w = trial % 2 ? initial[trial % 8]
                                     : (int32_t)(next_random() % 80001);
        const int32_t dw = trial % 3 ? steps[trial % 5]
                                      : (int32_t)(next_random() % 2001) - 1000;
        const uint16_t color = (uint16_t)next_random();
        uint32_t covered = 0;
        for (unsigned i = 0; i < 66; ++i) {
            actual[i] = expected[i] = (uint16_t)next_random();
            /* Exercise equal-depth and fully occluded spans as well. */
            depths[i] = expected_depths[i] = trial % 3 == 0 ? (uint16_t)w
                : trial % 3 == 1 ? UINT16_MAX : (uint16_t)next_random();
        }
        for (uint32_t i = 0; i < count; ++i) {
            int64_t z = (int64_t)w + (int64_t)i * dw;
            if (z > UINT16_MAX) z = UINT16_MAX;
            if (z <= 0 || z <= expected_depths[i + 1]) continue;
            expected[i + 1] = color;
            expected_depths[i + 1] = (uint16_t)z;
            ++covered;
        }
        assert(painter_span_depth_flat(actual + 1, depths + 1, count,
                                      color, w, dw) == covered);
        assert(memcmp(actual, expected, sizeof(actual)) == 0);
        assert(memcmp(depths, expected_depths, sizeof(depths)) == 0);
    }
    for (unsigned trial = 0; trial < 3000; ++trial) {
        uint16_t depths[64];
        const uint32_t count = next_random() % 65;
        const int32_t starts[] = {INT32_MIN, -1, 0, 1, 65535, INT32_MAX};
        const int32_t steps[] = {INT32_MIN, -65536, -1, 0, 1, 65536, INT32_MAX};
        const int32_t w = trial % 3 ? (int32_t)(next_random() % 65536)
                                    : starts[trial % 6];
        const int32_t dw = steps[trial % 7];
        int hidden = 1;
        for (uint32_t i = 0; i < count; ++i) {
            depths[i] = trial % 2 ? UINT16_MAX : (uint16_t)next_random();
            int64_t z = (int64_t)w + (int64_t)i * dw;
            if (z > UINT16_MAX) z = UINT16_MAX;
            if (z > 0 && z > depths[i]) hidden = 0;
        }
        const int actual = painter_depth_span_occluded(depths, count, w, dw);
        // Rejection may be conservative, but must never hide a visible pixel.
        assert(!actual || hidden);
        if (count == 0) assert(actual);
        else {
            const int64_t last = (int64_t)w + (int64_t)(count - 1) * dw;
            if (w > 0 && w <= UINT16_MAX && last > 0 && last <= UINT16_MAX)
                assert(actual == hidden);
        }
    }
    // An independent wide-arithmetic bound protects INT32_MIN slopes and the
    // small-span cases when perspective setup stays on 32-bit hardware.
    for (unsigned trial = 0; trial < 3000; ++trial) {
        const int32_t lengths[] = {-1, 0, 1, 8, 9, 24, 25, 412, INT32_MAX};
        const int32_t slopes[] = {INT32_MIN, -65536, -1, 0, 1, 65536, INT32_MAX};
        const int32_t remaining = lengths[trial % 9];
        const int32_t w = trial % 3 ? (int32_t)(next_random() % 65536)
                                    : (trial % 2 ? INT32_MIN : INT32_MAX);
        const int32_t dw = slopes[trial % 7];
        int64_t expected = remaining;
        if (remaining > 8) {
            expected = 8;
            if (w > 0) {
                const int64_t magnitude = dw < 0 ? -(int64_t)dw : dw;
                expected = magnitude ? ((int64_t)w / 8) / magnitude : 24;
                if (expected < 8) expected = 8;
                if (expected > 24) expected = 24;
                if (expected > remaining) expected = remaining;
            }
        }
        assert(painter_perspective_block(remaining, w, dw) == expected);
    }
    test_clipped_texture_coordinates();
    test_polygon_area();
    test_perspective_edge_depth();
    test_constant_depth_projection();
    test_flat_triangle_coverage();
    test_texture_spans(texels, palette);
    return 0;
}

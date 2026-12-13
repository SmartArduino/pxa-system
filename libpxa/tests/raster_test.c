#include "pxa/raster.h"
#include "pxa/wire.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

/* Every existing pixel regression runs with only the dependencies advertised
 * by validation. Missing a dependency must fail here, including solid sprite,
 * lit painter, coverage, depth, and batched command paths. */
static void execute_used_rows(const uint8_t *bytes,
    const pxa_raster_draw_list_view_t *list, const pxa_raster_target_t *target,
    const pxa_raster_resources_t *resources, uint16_t begin, uint16_t end,
    pxa_raster_telemetry_t *telemetry) {
    pxa_raster_resources_t used = *resources;
    for (unsigned i = 0; i < PXA_RASTER_MAX_TEXTURES; ++i)
        if (!(list->texture_mask & (UINT64_C(1) << i)))
            memset(&used.textures[i], 0, sizeof(used.textures[i]));
    if (!list->uses_palette) {
        used.palette = NULL;
        used.palette_light_levels = 0;
    }
    pxa_raster_execute_draw_list_rows(bytes, list, target, &used,
                                     begin, end, telemetry);
}
static void execute_used(const uint8_t *bytes,
    const pxa_raster_draw_list_view_t *list, const pxa_raster_target_t *target,
    const pxa_raster_resources_t *resources, pxa_raster_telemetry_t *telemetry) {
    execute_used_rows(bytes, list, target, resources, 0, target->height, telemetry);
}
#define pxa_raster_execute_draw_list execute_used
#define pxa_raster_execute_draw_list_rows execute_used_rows

static void put_u16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static void put_u64(uint8_t *bytes, uint64_t value) {
    uint8_t index;
    for (index = 0; index < 8; ++index)
        bytes[index] = (uint8_t)(value >> (index * 8u));
}

static void put_vertex_depth(uint8_t *bytes, int16_t x, int16_t y, int16_t u,
                             int16_t v, uint8_t light, uint16_t depth) {
    put_u16(bytes, (uint16_t)x);
    put_u16(bytes + 2, (uint16_t)y);
    put_u16(bytes + 4, (uint16_t)u);
    put_u16(bytes + 6, (uint16_t)v);
    bytes[8] = light;
    bytes[9] = 0;
    put_u16(bytes + 10, depth);
}

static void put_vertex(uint8_t *bytes, int16_t x, int16_t y, int16_t u,
                       int16_t v, uint8_t light) {
    put_vertex_depth(bytes, x, y, u, v, light, 256);
}

static uint32_t begin_list(uint8_t *bytes, uint32_t required,
                           uint32_t commands, uint64_t frame_id,
                           uint32_t total) {
    memset(bytes, 0, total);
    put_u32(bytes, PXA_RASTER_DRAW_MAGIC);
    put_u16(bytes + 4, PXA_RASTER_ABI_MAJOR);
    put_u16(bytes + 6, PXA_RASTER_ABI_MINOR);
    put_u32(bytes + 8, total);
    put_u32(bytes + 12, required);
    put_u32(bytes + 16, commands);
    put_u64(bytes + 20, frame_id);
    return PXA_RASTER_DRAW_HEADER_BYTES;
}

static void test_upload_validation(void) {
    uint8_t upload[PXA_RASTER_UPLOAD_HEADER_BYTES + 4] = {0};
    pxa_raster_upload_view_t view;
    put_u32(upload, PXA_RASTER_UPLOAD_MAGIC);
    put_u16(upload + 4, PXA_RASTER_ABI_MAJOR);
    upload[8] = PXA_RASTER_UPLOAD_TEXTURE_INDEX8;
    upload[9] = 3;
    put_u16(upload + 12, 2);
    put_u16(upload + 14, 2);
    put_u32(upload + 16, 4);
    assert(pxa_raster_decode_upload(upload, sizeof(upload), &view) ==
           PXA_STATUS_OK);
    assert(view.kind == PXA_RASTER_UPLOAD_TEXTURE_INDEX8);
    assert(view.slot == 3 && view.width == 2 && view.height == 2);
    upload[10] = 1;
    assert(pxa_raster_decode_upload(upload, sizeof(upload), &view) ==
           PXA_STATUS_PROTOCOL_ERROR);
    {
        uint8_t lit[PXA_RASTER_UPLOAD_HEADER_BYTES + 2u * 256u * 2u] = {0};
        put_u32(lit, PXA_RASTER_UPLOAD_MAGIC);
        put_u16(lit + 4, PXA_RASTER_ABI_MAJOR);
        put_u16(lit + 6, PXA_RASTER_ABI_MINOR);
        lit[8] = PXA_RASTER_UPLOAD_LIT_PALETTE_RGB565;
        put_u16(lit + 12, 256);
        put_u16(lit + 14, 2);
        put_u32(lit + 16, 2u * 256u * 2u);
        assert(pxa_raster_decode_upload(lit, sizeof(lit), &view) ==
               PXA_STATUS_OK);
        assert(view.height == 2 && view.payload_bytes == 1024);
    }
}

static void put_painter_quad(uint8_t *record, uint8_t flags,
                             uint8_t texture_slot, uint8_t palette_index,
                             uint8_t light) {
    static const int16_t xy[8] = {0, 0, 128, 0, 128, 128, 0, 128};
    uint8_t vertex;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = flags;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    record[4] = texture_slot;
    put_u16(record + 6, palette_index);
    for (vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         xy[vertex * 2], xy[vertex * 2 + 1], 0, 0, light, 0);
}

static void test_painter_lit_palette_and_transparency(void) {
    enum {
        COMMANDS = 4,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES +
                      COMMANDS * PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint8_t transparent_texel = 0;
    uint8_t blend_texel = 7;
    uint16_t palette[2 * 256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    palette[7] = UINT16_C(0xf800);
    palette[256 + 7] = UINT16_C(0x07e0);
    memset(pixels, 0, sizeof(pixels));
    memset(depth, 0x5a, sizeof(depth));
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.palette_light_levels = 2;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_PAINTER_POLYGON |
                             PXA_RASTER_CAP_FIXED_ALPHA_BLEND;
    resources.textures[0].pixels = &transparent_texel;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    resources.textures[1].pixels = &blend_texel;
    resources.textures[1].width = 1;
    resources.textures[1].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    offset = begin_list(bytes, resources.capabilities, COMMANDS, 11,
                        sizeof(bytes));
    put_painter_quad(bytes + offset,
                     PXA_RASTER_QUAD_SOLID_COLOR |
                         PXA_RASTER_QUAD_PAINTER,
                     0, 7, 1);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    put_painter_quad(bytes + offset,
                     PXA_RASTER_QUAD_SOLID_COLOR |
                         PXA_RASTER_QUAD_PAINTER,
                     0, 7, 0);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    put_painter_quad(bytes + offset,
                     PXA_RASTER_QUAD_PAINTER |
                         PXA_RASTER_QUAD_TRANSPARENT_INDEX0,
                     0, 0, 1);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    put_painter_quad(bytes + offset,
                     PXA_RASTER_QUAD_PAINTER |
                         PXA_RASTER_QUAD_BLEND_75,
                     1, 0, 1);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (offset = 0; offset < 8u * 8u; ++offset) {
        assert(pixels[offset] == UINT16_C(0x3dc0));
        assert(depth[offset] == UINT16_C(0x5a5a));
    }
}

static void test_painter_triangle(void) {
    enum {
        RECORD_BYTES = PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES +
                       3 * PXA_RASTER_VERTEX_BYTES,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + RECORD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8] = {0};
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint8_t *record;
    palette[3] = UINT16_C(0x1234);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.palette_light_levels = 1;
    resources.capabilities = PXA_RASTER_CAP_TRIANGLE_BATCH |
                             PXA_RASTER_CAP_PAINTER_POLYGON;
    target.pixels = pixels;
    target.stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    record = bytes + begin_list(bytes, resources.capabilities, 1, 12,
                                sizeof(bytes));
    record[0] = PXA_RASTER_RECORD_TRIANGLE_BATCH;
    record[1] = PXA_RASTER_QUAD_SOLID_COLOR | PXA_RASTER_QUAD_PAINTER;
    put_u16(record + 2, RECORD_BYTES);
    put_u16(record + 6, 3);
    put_u16(record + 8, 1);
    put_vertex_depth(record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES,
                     0, 0, 0, 0, 0, 0);
    put_vertex_depth(record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES + 12,
                     128, 0, 0, 0, 0, 0);
    put_vertex_depth(record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES + 24,
                     0, 128, 0, 0, 0, 0);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[0] == UINT16_C(0x1234));
    assert(pixels[7 * 8 + 7] == 0);

    /* The horizontal edge sits exactly on row 3's pixel centers. */
    uint8_t *vertices = record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES;
    put_vertex_depth(vertices, 0, 56, 0, 0, 0, 0);
    put_vertex_depth(vertices + PXA_RASTER_VERTEX_BYTES, 128, 56, 0, 0, 0, 0);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    memset(pixels, 0, sizeof(pixels));
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[2 * 8] == 0 && pixels[3 * 8] == UINT16_C(0x1234));
    uint16_t expected[8 * 8];
    memcpy(expected, pixels, sizeof(expected));

    /* The reverse winding must also agree when the viewport is split. */
    put_vertex_depth(vertices, 128, 56, 0, 0, 0, 0);
    put_vertex_depth(vertices + PXA_RASTER_VERTEX_BYTES, 0, 56, 0, 0, 0, 0);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    memset(pixels, 0, sizeof(pixels));
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 0, 3,
                                      NULL);
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 3, 4,
                                      NULL);
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 4, 8,
                                      NULL);
    assert(memcmp(pixels, expected, sizeof(pixels)) == 0);
}

static void test_quads_clipping_uv_and_telemetry(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                  PXA_RASTER_TEXTURED_QUAD_BYTES +
                  PXA_RASTER_FLAT_QUAD_BYTES];
    uint8_t texture[4] = {1, 2, 3, 4};
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    pxa_raster_telemetry_t telemetry;
    uint32_t offset;
    uint8_t *record;
    palette[1] = UINT16_C(0xf800);
    palette[2] = UINT16_C(0x07e0);
    palette[3] = UINT16_C(0x001f);
    palette[4] = UINT16_C(0xffff);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.capabilities = PXA_RASTER_CAP_FLAT_QUAD |
                             PXA_RASTER_CAP_TEXTURED_QUAD;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 2;
    resources.textures[0].height = 2;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    target.scratch_mode = PXA_RASTER_SCRATCH_DEPTH16;
    offset = begin_list(bytes,
                        PXA_RASTER_CAP_FLAT_QUAD |
                            PXA_RASTER_CAP_TEXTURED_QUAD,
                        3, 7, sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    put_u16(record + 4, UINT16_C(0x1234));
    offset += PXA_RASTER_CLEAR_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    record[4] = 0;
    put_vertex(record + 8, 0, 0, 0, 0, 255);
    put_vertex(record + 20, 64, 0, 32, 0, 255);
    put_vertex(record + 32, 64, 64, 32, 32, 255);
    put_vertex(record + 44, 0, 64, 0, 32, 255);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_FLAT_QUAD;
    put_u16(record + 2, PXA_RASTER_FLAT_QUAD_BYTES);
    put_u16(record + 4, UINT16_C(0xabcd));
    put_u16(record + 8, (uint16_t)-32);
    put_u16(record + 10, 64);
    put_u16(record + 12, 32);
    put_u16(record + 14, 64);
    put_u16(record + 16, 32);
    put_u16(record + 18, 160);
    put_u16(record + 20, (uint16_t)-32);
    put_u16(record + 22, 160);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    memset(&telemetry, 0, sizeof(telemetry));
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources,
                                 &telemetry);
    assert(pixels[0] == UINT16_C(0xf800));
    assert(pixels[3] == UINT16_C(0x07e0));
    assert(pixels[3 * 8] == UINT16_C(0x001f));
    assert(pixels[2 * 8 + 6] == UINT16_C(0x1234));
    assert(pixels[5 * 8] == UINT16_C(0xabcd));
    assert(telemetry.clear_commands == 1);
    assert(telemetry.textured_quad_commands == 1);
    assert(telemetry.flat_quad_commands == 1);
    assert(telemetry.last_draw_list_bytes == sizeof(bytes));
    assert(telemetry.last_covered_pixels >= 64);
}

static void test_additive_capability_fallback(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_SPRITE_BYTES];
    uint8_t texture = 1;
    uint16_t palette[256] = {0};
    uint16_t pixel = UINT16_C(0x7bef);
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint8_t *record;
    palette[1] = UINT16_C(0x8410);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.textures[0].pixels = &texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    target.pixels = &pixel;
    target.stride_pixels = 1;
    target.width = 1;
    target.height = 1;
    begin_list(bytes, PXA_RASTER_CAP_ADDITIVE_SPRITE, 1, 1,
               sizeof(bytes));
    record = bytes + PXA_RASTER_DRAW_HEADER_BYTES;
    record[0] = PXA_RASTER_RECORD_SPRITE;
    record[1] = PXA_RASTER_SPRITE_ADDITIVE |
                PXA_RASTER_SPRITE_SOLID_COLOR;
    put_u16(record + 2, PXA_RASTER_SPRITE_BYTES);
    put_u16(record + 6, UINT16_C(0x8410));
    put_u16(record + 12, 1);
    put_u16(record + 14, 1);
    put_u16(record + 20, 1);
    put_u16(record + 22, 1);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    resources.capabilities = PXA_RASTER_CAP_ADDITIVE_SPRITE;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixel == UINT16_C(0xffff));
}

static void test_sprite_scaling_and_clipping(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_SPRITE_BYTES];
    uint8_t texture[3 * 2] = {1, 2, 3, 4, 5, 6};
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 4];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint8_t *record;
    uint32_t x;
    uint32_t y;
    for (x = 1; x <= 6; ++x) palette[x] = (uint16_t)(0x1000u + x);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 3;
    resources.textures[0].height = 2;
    target.pixels = pixels;
    target.stride_pixels = 8;
    target.width = 5;
    target.height = 4;
    begin_list(bytes, 0, 1, 2, sizeof(bytes));
    record = bytes + PXA_RASTER_DRAW_HEADER_BYTES;
    record[0] = PXA_RASTER_RECORD_SPRITE;
    put_u16(record + 2, PXA_RASTER_SPRITE_BYTES);
    put_u16(record + 8, (uint16_t)-2);
    put_u16(record + 10, (uint16_t)-1);
    put_u16(record + 12, 9);
    put_u16(record + 14, 6);
    put_u16(record + 20, 3);
    put_u16(record + 22, 2);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    for (unsigned split = 0; split < target.height; ++split) {
        memset(pixels, 0x5a, sizeof(pixels));
        pxa_raster_telemetry_t telemetry = {0};
        /* The lower band can start on a repeated row before the upper
         * band has written its preceding destination row. */
        pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources,
                                         split, target.height, &telemetry);
        if (split != 0)
            pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources,
                                             0, split, &telemetry);
        assert(telemetry.covered_pixels == target.width * target.height);
        for (y = 0; y < target.height; ++y) {
            const uint32_t source_y = (y + 1u) * 2u / 6u;
            for (x = 0; x < target.width; ++x) {
                const uint32_t source_x = (x + 2u) * 3u / 9u;
                const uint8_t texel = texture[source_y * 3u + source_x];
                assert(pixels[y * target.stride_pixels + x] == palette[texel]);
            }
            for (; x < target.stride_pixels; ++x)
                assert(pixels[y * target.stride_pixels + x] == UINT16_C(0x5a5a));
        }
    }
}

static uint16_t reference_sprite_blend(uint16_t source, uint16_t dest,
                                        uint32_t alpha) {
    const uint32_t inv = 255u - alpha;
    const uint32_t r = ((source >> 11) * alpha + (dest >> 11) * inv + 127u) / 255u;
    const uint32_t g = (((source >> 5) & 63u) * alpha +
                         ((dest >> 5) & 63u) * inv + 127u) / 255u;
    const uint32_t b = ((source & 31u) * alpha + (dest & 31u) * inv + 127u) / 255u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void test_sprite_texel_alpha(void) {
    const uint8_t modes[] = {
        PXA_RASTER_SPRITE_TRANSPARENT_INDEX0,
        PXA_RASTER_SPRITE_TEXEL_ALPHA,
        PXA_RASTER_SPRITE_TRANSPARENT_INDEX0 | PXA_RASTER_SPRITE_SOLID_COLOR |
            PXA_RASTER_SPRITE_TEXEL_ALPHA,
    };
    const unsigned widths[] = {171, 256, 512};
    const uint16_t tint = 0xe7a9u;
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_SPRITE_BYTES];
    uint8_t texture[2 * 256];
    uint16_t palette[256], pixels[4 * 259];
    pxa_raster_target_t target = {
        .pixels = pixels, .stride_pixels = 259, .width = 257, .height = 4,
    };
    pxa_raster_resources_t resources = {
        .capabilities = PXA_RASTER_CAP_SPRITE_TEXEL_ALPHA, .palette = palette,
    };
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 256;
    resources.textures[0].height = 2;
    for (unsigned i = 0; i < 256; ++i) {
        texture[i] = (uint8_t)i;
        texture[i + 256] = (uint8_t)(255u - i);
        palette[i] = (uint16_t)(i * 4571u);
    }
    for (unsigned mode = 0; mode < sizeof(modes); ++mode) {
        for (unsigned scale = 0; scale < sizeof(widths) / sizeof(widths[0]); ++scale) {
            const unsigned width = widths[scale];
            pxa_raster_draw_list_view_t list;
            pxa_raster_telemetry_t telemetry = {0};
            for (unsigned i = 0; i < sizeof(pixels) / sizeof(pixels[0]); ++i)
                pixels[i] = (uint16_t)(i * 4051u);
            const uint32_t offset = begin_list(bytes, 0, 1, 2, sizeof(bytes));
            uint8_t *record = bytes + offset;
            record[0] = PXA_RASTER_RECORD_SPRITE;
            record[1] = modes[mode];
            put_u16(record + 2, PXA_RASTER_SPRITE_BYTES);
            if ((modes[mode] & PXA_RASTER_SPRITE_SOLID_COLOR) != 0)
                put_u16(record + 6, tint);
            put_u16(record + 8, (uint16_t)-1);
            put_u16(record + 10, (uint16_t)-1);
            put_u16(record + 12, (uint16_t)width);
            put_u16(record + 14, 4);
            put_u16(record + 20, 256);
            put_u16(record + 22, 2);
            assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                                &resources, &list) == PXA_STATUS_OK);
            pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 0, 1, &telemetry);
            pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 1, 4, &telemetry);
            uint32_t covered = 0;
            for (unsigned y = 0; y < 4; ++y) {
                for (unsigned x = 0; x < target.stride_pixels; ++x) {
                    const unsigned i = y * target.stride_pixels + x;
                    uint16_t expected = (uint16_t)(i * 4051u);
                    if (y + 1 < 4 && x < target.width && x + 1 < width) {
                        const uint8_t alpha = texture[(y + 1) / 2 * 256 +
                                                       (x + 1) * 256 / width];
                        if (alpha != 0 || (modes[mode] &
                                           PXA_RASTER_SPRITE_TRANSPARENT_INDEX0) == 0) {
                            const uint16_t color = (modes[mode] & PXA_RASTER_SPRITE_SOLID_COLOR) != 0
                                ? tint : palette[alpha];
                            expected = (modes[mode] & PXA_RASTER_SPRITE_TEXEL_ALPHA) != 0
                                ? reference_sprite_blend(color, expected, alpha) : color;
                            ++covered;
                        }
                    }
                    assert(pixels[i] == expected);
                }
            }
            assert(telemetry.covered_pixels == covered);
        }
    }
}

static void test_sprite_scaling_ratios(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_SPRITE_BYTES];
    uint8_t texture[16];
    uint16_t palette[256] = {0};
    uint16_t pixels[31];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint8_t *record;
    uint32_t output_width;
    uint32_t x;
    for (x = 0; x < 16; ++x) {
        texture[x] = (uint8_t)(x + 1u);
        palette[x + 1u] = (uint16_t)(0x2000u + x);
    }
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 16;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.stride_pixels = 31;
    target.width = 31;
    target.height = 1;
    begin_list(bytes, 0, 1, 3, sizeof(bytes));
    record = bytes + PXA_RASTER_DRAW_HEADER_BYTES;
    record[0] = PXA_RASTER_RECORD_SPRITE;
    put_u16(record + 2, PXA_RASTER_SPRITE_BYTES);
    put_u16(record + 14, 1);
    put_u16(record + 20, 16);
    put_u16(record + 22, 1);
    for (output_width = 1; output_width <= 31; ++output_width) {
        memset(pixels, 0, sizeof(pixels));
        put_u16(record + 12, (uint16_t)output_width);
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                             &resources, &list) ==
               PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        for (x = 0; x < output_width; ++x) {
            const uint32_t source_x = x * 16u / output_width;
            assert(pixels[x] == palette[texture[source_x]]);
        }
        for (; x < target.width; ++x) assert(pixels[x] == 0);
    }
}

static void test_perspective_uv_and_solid_depth(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                  PXA_RASTER_TEXTURED_QUAD_BYTES * 2u];
    uint8_t texture[4] = {1, 2, 3, 4};
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    uint8_t *record;
    palette[1] = UINT16_C(0x1111);
    palette[2] = UINT16_C(0x2222);
    palette[3] = UINT16_C(0x3333);
    palette[4] = UINT16_C(0x4444);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 4;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* This list declares no depth cut-out, so the clear record leaves the
     * depth buffer alone and the depth test would otherwise run against
     * whatever the stack happened to hold. */
    memset(pixels, 0, sizeof(pixels));
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes, PXA_RASTER_CAP_TEXTURED_QUAD, 3, 9,
                        sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    put_vertex_depth(record + 8, 0, 0, 0, 0, 255, 256);
    put_vertex_depth(record + 20, 128, 0, 0, 0, 255, 256);
    put_vertex_depth(record + 32, 128, 128, 0, 64, 255, 1024);
    put_vertex_depth(record + 44, 0, 128, 0, 64, 255, 1024);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_SOLID_COLOR;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    put_u16(record + 6, UINT16_C(0xbeef));
    put_vertex_depth(record + 8, 0, 0, 0, 0, 255, 768);
    put_vertex_depth(record + 20, 128, 0, 0, 0, 255, 768);
    put_vertex_depth(record + 32, 128, 128, 0, 0, 255, 768);
    put_vertex_depth(record + 44, 0, 128, 0, 0, 255, 768);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[4 * 8 + 4] == palette[1]);
    assert(pixels[7 * 8 + 4] == UINT16_C(0xbeef));
    assert(depth[1 * 8 + 4] > depth[7 * 8 + 4]);
}

static void test_affine_uv_flag_and_depth(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                  PXA_RASTER_TEXTURED_QUAD_BYTES];
    uint8_t texture[4] = {1, 2, 3, 4};
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    uint8_t *record;
    uint32_t x;
    palette[1] = UINT16_C(0x1001);
    palette[2] = UINT16_C(0x2002);
    palette[3] = UINT16_C(0x3003);
    palette[4] = UINT16_C(0x4004);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 4;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* The depth buffer is only reset by a clear record when the list
     * declares depth cut-out, so start it from a known state instead
     * of whatever the stack held. */
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes, PXA_RASTER_CAP_TEXTURED_QUAD, 2, 11,
                        sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_AFFINE_UV;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    put_vertex_depth(record + 8, 0, 0, 0, 0, 255, 256);
    put_vertex_depth(record + 20, 128, 0, 64, 0, 255, 1024);
    put_vertex_depth(record + 32, 128, 128, 64, 0, 255, 1024);
    put_vertex_depth(record + 44, 0, 128, 0, 0, 255, 256);
    /* The Host rejects the flag unless it advertised the capability. */
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_AFFINE_UV;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    /* Screen-linear UV: the 4 texel row is stretched to 8 pixels, so the
     * far end of the depth ramp does not compress the texels. */
    for (x = 0; x < 8; ++x)
        assert(pixels[4 * 8 + x] == palette[texture[x / 2u]]);
    assert(depth[4 * 8] > depth[4 * 8 + 7]);
    /* A solid depth-only quad still validates and rejects affine. */
    record[1] = PXA_RASTER_QUAD_SOLID_COLOR | PXA_RASTER_QUAD_AFFINE_UV;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_PROTOCOL_ERROR);
}

static void test_lit_palette_depth(void) {
    enum {
        COMMANDS = 3,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      2 * PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    static const int16_t xy[8] = {0, 0, 128, 0, 128, 128, 0, 128};
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture = 7;
    uint16_t palette[2 * 256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    uint8_t *record;
    uint8_t vertex;
    palette[7] = UINT16_C(0xf800);
    palette[256 + 7] = UINT16_C(0x07e0);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.palette_light_levels = 2;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_AFFINE_UV |
                             PXA_RASTER_CAP_LIT_PALETTE_DEPTH;
    resources.textures[0].pixels = &texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* The depth buffer is only reset by a clear record when the list
     * declares depth cut-out, so start it from a known state instead
     * of whatever the stack held. */
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes, resources.capabilities, COMMANDS, 13,
                        sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    /* Draw the near green quad first, then a far red quad. Depth must retain
     * the green result even though list order is deliberately wrong. */
    for (uint8_t quad = 0; quad < 2; ++quad) {
        record = bytes + offset;
        record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
        record[1] = PXA_RASTER_QUAD_AFFINE_UV |
                    PXA_RASTER_QUAD_LIT_PALETTE;
        put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
        for (vertex = 0; vertex < 4; ++vertex) {
            put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                             xy[vertex * 2], xy[vertex * 2 + 1], 0, 0,
                             quad == 0 ? 1 : 0, quad == 0 ? 256 : 512);
        }
        offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    }
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (offset = 0; offset < 8u * 8u; ++offset)
        assert(pixels[offset] == UINT16_C(0x07e0));
    put_u16(bytes + 6, 3);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
}

static void test_painter_depth(void) {
    enum {
        COMMANDS = 4,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      3 * PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    static const int16_t xy[8] = {0, 0, 128, 0, 128, 128, 0, 128};
    uint8_t bytes[TOTAL_BYTES];
    uint8_t green = 1;
    uint8_t red = 2;
    uint16_t palette[256] = {0};
    uint16_t pixels[64];
    uint16_t depth[64];
    pxa_raster_resources_t resources = {0};
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    palette[1] = UINT16_C(0x07e0);
    palette[2] = UINT16_C(0xf800);
    resources.palette = palette;
    resources.palette_light_levels = 1;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_PAINTER_POLYGON |
                             PXA_RASTER_CAP_LIT_PALETTE_DEPTH |
                             PXA_RASTER_CAP_PAINTER_DEPTH;
    resources.textures[0].pixels = &green;
    resources.textures[1].pixels = &red;
    resources.textures[0].width = resources.textures[1].width = 1;
    resources.textures[0].height = resources.textures[1].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.width = target.height = 8;
    target.stride_pixels = target.depth_stride_pixels = 8;
    offset = begin_list(bytes, resources.capabilities, COMMANDS, 29,
                        sizeof(bytes));
    bytes[offset] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(bytes + offset + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    for (uint8_t quad = 0; quad < 3; ++quad) {
        uint8_t *record = bytes + offset;
        record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
        record[1] = PXA_RASTER_QUAD_PAINTER |
                    PXA_RASTER_QUAD_LIT_PALETTE;
        if (quad == 2) record[1] |= PXA_RASTER_QUAD_SOLID_COLOR;
        record[4] = quad == 0 ? 0 : 1;
        put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
        if (quad == 2) put_u16(record + 6, UINT16_C(0x001f));
        for (uint8_t vertex = 0; vertex < 4; ++vertex)
            put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                             xy[vertex * 2], xy[vertex * 2 + 1], 0, 0,
                             quad == 2 ? 255 : 0,
                             quad == 0 ? 256 : quad == 1 ? 512 : 1024);
        offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    }
    resources.capabilities &= ~PXA_RASTER_CAP_PAINTER_DEPTH;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    resources.capabilities |= PXA_RASTER_CAP_PAINTER_DEPTH;
    put_u32(bytes + 12, resources.capabilities & ~PXA_RASTER_CAP_PAINTER_DEPTH);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_PROTOCOL_ERROR);
    put_u32(bytes + 12, resources.capabilities);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    memset(depth, 0xff, sizeof(depth));
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (uint32_t pixel = 0; pixel < 64; ++pixel) {
        assert(pixels[pixel] == UINT16_C(0x07e0));
        assert(depth[pixel] == 2048u);
    }
    {
        uint8_t *record = bytes + PXA_RASTER_DRAW_HEADER_BYTES +
            PXA_RASTER_CLEAR_BYTES + 2 * PXA_RASTER_TEXTURED_QUAD_BYTES;
        for (uint8_t vertex = 0; vertex < 4; ++vertex)
            put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                             xy[vertex * 2], xy[vertex * 2 + 1], 0, 0, 0,
                             128);
    }
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (uint32_t pixel = 0; pixel < 64; ++pixel) {
        assert(pixels[pixel] == UINT16_C(0x001f));
        assert(depth[pixel] > 2048u);
    }
    for (uint8_t quad = 0; quad < 3; ++quad) {
        uint8_t *record = bytes + PXA_RASTER_DRAW_HEADER_BYTES +
            PXA_RASTER_CLEAR_BYTES +
            quad * PXA_RASTER_TEXTURED_QUAD_BYTES;
        for (uint8_t vertex = 0; vertex < 4; ++vertex)
            put_u16(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES + 10,
                    quad == 0 ? (vertex == 0 || vertex == 3 ? 256 : 1024)
                    : quad == 1 ? 512 : 2048);
    }
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[3 * 8 + 1] == UINT16_C(0x07e0));
    assert(pixels[3 * 8 + 6] == UINT16_C(0xf800));

    /* The second quad can reuse the first material. Its vertices still
     * determine validity, and a changed material must be checked anew. */
    uint8_t *first = bytes + PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES;
    uint8_t *second = first + PXA_RASTER_TEXTURED_QUAD_BYTES;
    second[4] = first[4];
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) ==
           PXA_STATUS_OK);
    assert(list.texture_mask == 1 && list.uses_palette && list.uses_depth);
    uint8_t *last_vertex = second + 8 + 3 * PXA_RASTER_VERTEX_BYTES;
    last_vertex[9] = 1;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) ==
           PXA_STATUS_PROTOCOL_ERROR);
    last_vertex[9] = 0;
    last_vertex[8] = (uint8_t)resources.palette_light_levels;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) ==
           PXA_STATUS_PROTOCOL_ERROR);
    last_vertex[8] = 0;
    put_u16(last_vertex + 10, 0);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) ==
           PXA_STATUS_PROTOCOL_ERROR);
    put_u16(last_vertex + 10, 128);
    second[4] = PXA_RASTER_MAX_TEXTURES;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) ==
           PXA_STATUS_BAD_STATE);
    second[4] = first[4];
    memcpy(last_vertex, second + 8 + PXA_RASTER_VERTEX_BYTES, 4);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) ==
           PXA_STATUS_INVALID_ARGUMENT);
    pxa_raster_rejection_t fault;
    assert(pxa_raster_validate_draw_list_detailed(bytes, sizeof(bytes), &target, &resources,
        &list, &fault) == PXA_STATUS_INVALID_ARGUMENT);
    assert(fault.byte_offset == (uint32_t)(second - bytes) && fault.command_index == 2);
    assert(fault.opcode == PXA_RASTER_RECORD_TEXTURED_QUAD && fault.slot == first[4]);
    assert(fault.reason == PXA_RASTER_REJECT_DEGENERATE);
    second[4] = 47;
    resources.textures[47].pixels = NULL;
    assert(pxa_raster_validate_draw_list_detailed(bytes, sizeof(bytes), &target, &resources,
        &list, &fault) == PXA_STATUS_BAD_STATE);
    assert(fault.reason == PXA_RASTER_REJECT_TEXTURE && fault.slot == 47);
    resources.palette = NULL;
    assert(pxa_raster_validate_draw_list_detailed(bytes, sizeof(bytes), &target, &resources,
        &list, &fault) == PXA_STATUS_UNSUPPORTED);
    assert(fault.reason == PXA_RASTER_REJECT_PALETTE && fault.command_index == 1);
    assert(pxa_raster_validate_draw_list_detailed(bytes, 3, &target, &resources,
        &list, &fault) == PXA_STATUS_LIMIT_EXCEEDED);
    assert(fault.reason == PXA_RASTER_REJECT_HEADER && fault.frame_id == 0 && fault.command_index == UINT32_MAX);
}

static void test_depth_span_equivalence(void) {
    enum { TOTAL = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                   PXA_RASTER_TEXTURED_QUAD_BYTES };
    uint8_t bytes[TOTAL], texels[16];
    uint16_t palette[512], pixels[64], depth[64], expected[64], expected_depth[64];
    pxa_raster_resources_t resources = {0};
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    const int16_t xy[8] = {-16, 0, 144, 0, 144, 128, -16, 128};
    for (unsigned i = 0; i < 256; ++i) palette[i] = palette[256 + i] = (uint16_t)(i * 233);
    for (unsigned i = 0; i < 16; ++i) texels[i] = i % 3 ? (uint8_t)i : 0;
    resources.palette = palette;
    resources.palette_light_levels = 2;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD | PXA_RASTER_CAP_AFFINE_UV |
        PXA_RASTER_CAP_PAINTER_POLYGON | PXA_RASTER_CAP_LIT_PALETTE_DEPTH |
        PXA_RASTER_CAP_PAINTER_DEPTH;
    resources.textures[0].pixels = texels;
    resources.textures[0].width = resources.textures[0].height = 4;
    target.width = target.height = target.stride_pixels = target.depth_stride_pixels = 8;
    target.pixels = pixels;
    target.depth_pixels = depth;
    for (unsigned sample = 0; sample < 32; ++sample) {
        const uint32_t offset = begin_list(bytes, resources.capabilities, 2, 61, TOTAL);
        bytes[offset] = PXA_RASTER_RECORD_CLEAR_RGB565;
        put_u16(bytes + offset + 2, PXA_RASTER_CLEAR_BYTES);
        uint8_t *record = bytes + offset + PXA_RASTER_CLEAR_BYTES;
        record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
        record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_LIT_PALETTE;
        if (sample & 1) record[1] |= PXA_RASTER_QUAD_AFFINE_UV;
        if (sample & 2) record[1] |= PXA_RASTER_QUAD_TRANSPARENT_INDEX0;
        put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
        for (unsigned i = 0; i < 4; ++i) {
            const int left = i == 0 || i == 3;
            put_vertex_depth(record + 8 + i * PXA_RASTER_VERTEX_BYTES,
                xy[i * 2], xy[i * 2 + 1], left ? -32 : 144,
                i < 2 ? -16 : 128, 0,
                left ? (uint16_t)(64 + sample * 9) : (uint16_t)(256 + sample * 67));
        }
        assert(pxa_raster_validate_draw_list(bytes, TOTAL, &target, &resources, &list) == PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        memcpy(expected, pixels, sizeof(pixels));
        memcpy(expected_depth, depth, sizeof(depth));
        // Varying lighting selects the generic fallback. Identical palette
        // rows make its color/depth result an independent reference for the
        // specialized opaque/cutout kernels, including wrapped/clipped UVs.
        record[8 + PXA_RASTER_VERTEX_BYTES + 8] = 1;
        record[8 + 3 * PXA_RASTER_VERTEX_BYTES + 8] = 1;
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        assert(memcmp(expected, pixels, sizeof(pixels)) == 0);
        assert(memcmp(expected_depth, depth, sizeof(depth)) == 0);
    }
}

static void test_perspective_depth_span_occlusion(void) {
    enum {
        WIDTH = 160, HEIGHT = 4, LEFT = 47, RIGHT = 101,
        CLEAR = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES,
        QUAD = PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    const uint8_t painter = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_LIT_PALETTE;
    const uint16_t occluder = UINT16_C(0x18c3);
    uint8_t bytes[CLEAR + 3 * QUAD], reference[CLEAR + QUAD];
    uint8_t texels[16];
    uint16_t palette[512], pixels[WIDTH * HEIGHT], depth[WIDTH * HEIGHT];
    uint16_t expected[WIDTH * HEIGHT], expected_depth[WIDTH * HEIGHT];
    pxa_raster_resources_t resources = {
        .palette = palette, .palette_light_levels = 2,
        .capabilities = PXA_RASTER_CAP_KNOWN_MASK,
    };
    pxa_raster_target_t target = {
        .pixels = pixels, .depth_pixels = depth, .width = WIDTH, .height = HEIGHT,
        .stride_pixels = WIDTH, .depth_stride_pixels = WIDTH,
    };
    pxa_raster_draw_list_view_t list;
    const uint32_t caps = PXA_RASTER_CAP_TEXTURED_QUAD | PXA_RASTER_CAP_PAINTER_POLYGON |
        PXA_RASTER_CAP_LIT_PALETTE_DEPTH | PXA_RASTER_CAP_PAINTER_DEPTH |
        PXA_RASTER_CAP_FIXED_ALPHA_BLEND;
    resources.textures[0].pixels = texels;
    resources.textures[0].height = 1;
    for (unsigned i = 0; i < sizeof(texels); ++i) texels[i] = i % 3 ? (uint8_t)i : 0;
    for (unsigned i = 0; i < 512; ++i) palette[i] = (uint16_t)(0x4000u | (i * 233u));

    begin_list(bytes, caps, 4, 65, sizeof(bytes));
    bytes[PXA_RASTER_DRAW_HEADER_BYTES] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(bytes + PXA_RASTER_DRAW_HEADER_BYTES + 2, PXA_RASTER_CLEAR_BYTES);
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t *record = bytes + CLEAR + i * QUAD;
        record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
        record[1] = painter | PXA_RASTER_QUAD_SOLID_COLOR;
        put_u16(record + 2, QUAD);
        put_u16(record + 6, occluder);
        for (unsigned v = 0; v < 4; ++v) {
            const int x = (v == 0 || v == 3) ? (i == 0 ? 0 : RIGHT) :
                                               (i == 0 ? LEFT : WIDTH);
            put_vertex_depth(record + 8 + v * PXA_RASTER_VERTEX_BYTES,
                             x * 16, v < 2 ? 0 : HEIGHT * 16, 0, 0, 0, 128);
        }
    }
    uint8_t *far_face = bytes + CLEAR + 2 * QUAD;
    far_face[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    put_u16(far_face + 2, QUAD);
    begin_list(reference, caps, 2, 66, sizeof(reference));
    memcpy(reference + PXA_RASTER_DRAW_HEADER_BYTES,
           bytes + PXA_RASTER_DRAW_HEADER_BYTES, PXA_RASTER_CLEAR_BYTES);
    for (unsigned sample = 0; sample < 8; ++sample) {
        resources.textures[0].width = sample & 2 ? 13 : 16;
        far_face[1] = painter | PXA_RASTER_QUAD_TRANSPARENT_INDEX0;
        if (sample & 4) far_face[1] |= PXA_RASTER_QUAD_BLEND_75;
        for (unsigned v = 0; v < 4; ++v) {
            const int left = v == 0 || v == 3;
            const int shallow = left != (int)(sample & 1);
            put_vertex_depth(far_face + 8 + v * PXA_RASTER_VERTEX_BYTES,
                             (left ? -8 : WIDTH + 8) * 16, v < 2 ? 0 : HEIGHT * 16,
                             left ? -12 : 65 * 16, 0, (sample & 2) && left,
                             shallow ? 256 : 1024);
        }
        memcpy(reference + CLEAR, far_face, QUAD);
        assert(pxa_raster_validate_draw_list(reference, sizeof(reference), &target,
                                             &resources, &list) == PXA_STATUS_OK);
        pxa_raster_execute_draw_list(reference, &list, &target, &resources, NULL);
        memcpy(expected, pixels, sizeof(pixels));
        memcpy(expected_depth, depth, sizeof(depth));
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                             &resources, &list) == PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        for (unsigned y = 0; y < HEIGHT; ++y) {
            for (unsigned x = 0; x < WIDTH; ++x) {
                const unsigned i = y * WIDTH + x;
                const int hidden = x < LEFT || x >= RIGHT;
                assert(pixels[i] == (hidden ? occluder : expected[i]));
                assert(depth[i] == (hidden ? 4096u : expected_depth[i]));
            }
        }
    }
}

/* Regression: the Guest's voxel terrain submits painter quads over a 16x16
 * index8 texture with a 16 level lit palette, UVs that span several blocks and
 * the real camera depth. Reproduces the "painter quads render nothing" report
 * without the Guest in the loop. */
static void test_painter_depth_lit_terrain(void) {
    enum {
        COMMANDS = 2,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    static const int16_t xy[8] = {-16, -16, 144, -16, 144, 56, -16, 56};
    static uint8_t texels[16 * 16];
    uint16_t palette[16 * 256];
    uint16_t pixels[64];
    uint16_t depth[64];
    uint8_t bytes[TOTAL_BYTES];
    pxa_raster_resources_t resources = {0};
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    for (unsigned i = 0; i < sizeof(texels); ++i)
        texels[i] = (uint8_t)(1 + (i % 7));
    for (unsigned level = 0; level < 16; ++level)
        for (unsigned index = 0; index < 256; ++index)
            palette[level * 256 + index] =
                (uint16_t)(level == 0 ? 0x07e0 : 0x0400);
    resources.palette = palette;
    resources.palette_light_levels = 16;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_PAINTER_POLYGON |
                             PXA_RASTER_CAP_LIT_PALETTE_DEPTH |
                             PXA_RASTER_CAP_PAINTER_DEPTH |
                             PXA_RASTER_CAP_TEXTURE_SLOTS_48;
    resources.textures[0].pixels = texels;
    resources.textures[0].width = 16;
    resources.textures[0].height = 16;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.width = target.height = 8;
    target.stride_pixels = target.depth_stride_pixels = 8;
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes, resources.capabilities, COMMANDS, 31,
                        sizeof(bytes));
    bytes[offset] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(bytes + offset + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    uint8_t *record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_LIT_PALETTE;
    record[4] = 0;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    /* UVs span four blocks worth of texels, exactly like merged terrain. */
    const int16_t uv[8] = {0, 0, 64 * 16, 0, 64 * 16, 32 * 16, 0, 32 * 16};
    for (uint8_t vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         xy[vertex * 2], xy[vertex * 2 + 1], uv[vertex * 2],
                         uv[vertex * 2 + 1], 0, 8000);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    /* The list must validate and must actually cover pixels. */
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    unsigned lit = 0;
    for (offset = 0; offset < 64; ++offset)
        if (pixels[offset] != 0) ++lit;
    assert(lit > 0);
}

/* Mixing painter polygons with depth-tested primitives in one list: the host
 * marks the whole list as depth using, which decides whether the painter
 * polygons survive. The Guest's HUD does exactly this. */
static void test_painter_mixed_with_depth(void) {
    enum {
        COMMANDS = 3,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      2 * PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    static const int16_t xy[8] = {0, 0, 128, 0, 128, 128, 0, 128};
    uint8_t texels[4] = {1, 1, 1, 1};
    uint16_t palette[16 * 256];
    uint16_t pixels[64];
    uint16_t depth[64];
    uint8_t bytes[TOTAL_BYTES];
    pxa_raster_resources_t resources = {0};
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    for (unsigned level = 0; level < 16; ++level)
        for (unsigned index = 0; index < 256; ++index)
            palette[level * 256 + index] = (uint16_t)(level == 0 ? 0x07e0 : 0x0400);
    resources.palette = palette;
    resources.palette_light_levels = 16;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_PAINTER_POLYGON |
                             PXA_RASTER_CAP_LIT_PALETTE_DEPTH |
                             PXA_RASTER_CAP_PAINTER_DEPTH;
    resources.textures[0].pixels = texels;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.width = target.height = 8;
    target.stride_pixels = target.depth_stride_pixels = 8;
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes, resources.capabilities, COMMANDS, 33,
                        sizeof(bytes));
    bytes[offset] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(bytes + offset + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    /* Painter quad first, then a depth-tested quad covering the same area. */
    uint8_t *record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_LIT_PALETTE;
    record[4] = 0;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    for (uint8_t vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         xy[vertex * 2], xy[vertex * 2 + 1], 0, 0, 0, 8000);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_LIT_PALETTE;
    record[4] = 0;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    for (uint8_t vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         xy[vertex * 2], xy[vertex * 2 + 1], 0, 0, 0, 4000);
    offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    unsigned lit = 0;
    for (offset = 0; offset < 64; ++offset)
        if (pixels[offset] != 0) ++lit;
    assert(lit > 0);
}

static void test_coverage_mask(void) {
    enum {
        COMMANDS = 4,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      3 * PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    static const int16_t xy[8] = {0, 0, 128, 0, 128, 128, 0, 128};
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture = 7;
    uint16_t palette[2 * 256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    uint8_t *record;
    palette[7] = UINT16_C(0xf800);
    palette[256 + 7] = UINT16_C(0x07e0);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.palette_light_levels = 2;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_AFFINE_UV |
                             PXA_RASTER_CAP_LIT_PALETTE_DEPTH;
    resources.textures[0].pixels = &texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* The depth buffer is only reset by a clear record when the list
     * declares depth cut-out, so start it from a known state instead
     * of whatever the stack held. */
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes,
                        resources.capabilities |
                            PXA_RASTER_CAP_PAINTER_POLYGON |
                            PXA_RASTER_CAP_FIXED_ALPHA_BLEND |
                            PXA_RASTER_CAP_COVERAGE_MASK,
                        COMMANDS, 16, sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    for (uint8_t quad = 0; quad < 3; ++quad) {
        record = bytes + offset;
        record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
        record[1] = PXA_RASTER_QUAD_AFFINE_UV |
                    PXA_RASTER_QUAD_PAINTER |
                    PXA_RASTER_QUAD_COVERAGE_MASK;
        if (quad != 1) record[1] |= PXA_RASTER_QUAD_BLEND_75;
        if (quad == 2) record[1] |= PXA_RASTER_QUAD_COVERAGE_RESOLVE;
        put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
        for (uint8_t vertex = 0; vertex < 4; ++vertex)
            put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                             xy[vertex * 2], xy[vertex * 2 + 1], 0, 0,
                             quad == 1 ? 0 : 1, 0);
        offset += PXA_RASTER_TEXTURED_QUAD_BYTES;
    }
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    resources.capabilities |= PXA_RASTER_CAP_PAINTER_POLYGON |
                              PXA_RASTER_CAP_FIXED_ALPHA_BLEND |
                              PXA_RASTER_CAP_COVERAGE_MASK;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (offset = 0; offset < 8u * 8u; ++offset) {
        const uint16_t expected =
            (uint16_t)(((UINT16_C(0xf800) & UINT16_C(0xe79c)) >> 2) +
                       ((UINT16_C(0x07e0) & UINT16_C(0xf7de)) >> 1) +
                       ((UINT16_C(0x07e0) & UINT16_C(0xe79c)) >> 2));
        assert(pixels[offset] == expected);
    }
}

static void test_solid_coverage_occlusion(void) {
    enum {
        WIDTH = 8,
        HEIGHT = 8,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES +
                      2 * PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture = 1;
    uint16_t palette[256] = {0};
    uint16_t pixels[WIDTH * HEIGHT] = {0};
    uint16_t masks[WIDTH * HEIGHT] = {0};
    pxa_raster_resources_t resources = {0};
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint8_t *record;
    uint8_t vertex;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_PAINTER_POLYGON |
                             PXA_RASTER_CAP_AFFINE_UV |
                             PXA_RASTER_CAP_COVERAGE_MASK;
    resources.palette = palette;
    resources.palette_light_levels = 1;
    resources.textures[0].pixels = &texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    palette[1] = UINT16_C(0x07e0);
    target.width = WIDTH;
    target.height = HEIGHT;
    target.stride_pixels = WIDTH;
    target.depth_stride_pixels = WIDTH;
    target.pixels = pixels;
    target.depth_pixels = masks;
    record = bytes + begin_list(bytes, resources.capabilities, 2, 27,
                                sizeof(bytes));
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_SOLID_COLOR | PXA_RASTER_QUAD_PAINTER |
                PXA_RASTER_QUAD_AFFINE_UV | PXA_RASTER_QUAD_COVERAGE_MASK;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    put_u16(record + 6, UINT16_C(0xf800));
    for (vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         (vertex == 1 || vertex == 2) ? 4 * 16 : 0,
                         vertex >= 2 ? HEIGHT * 16 : 0, 0, 0, 255, 256);
    record += PXA_RASTER_TEXTURED_QUAD_BYTES;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_AFFINE_UV |
                PXA_RASTER_QUAD_COVERAGE_MASK;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    for (vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         (vertex == 1 || vertex == 2) ? WIDTH * 16 : 0,
                         vertex >= 2 ? HEIGHT * 16 : 0, 0, 0, 0, 256);
    put_u32(bytes + 12, resources.capabilities & ~PXA_RASTER_CAP_COVERAGE_MASK);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_PROTOCOL_ERROR);
    put_u32(bytes + 12, resources.capabilities);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    put_u16(bytes + 6, 6);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    put_u16(bytes + 6, PXA_RASTER_ABI_MINOR);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (uint32_t index = 0; index < WIDTH * HEIGHT; ++index)
        assert(pixels[index] == (index % WIDTH < 4u
                                    ? UINT16_C(0xf800) : UINT16_C(0x07e0)));
    {
        uint8_t first[PXA_RASTER_TEXTURED_QUAD_BYTES];
        uint8_t *quads = bytes + PXA_RASTER_DRAW_HEADER_BYTES;
        memcpy(first, quads, sizeof(first));
        memcpy(quads, quads + sizeof(first), sizeof(first));
        memcpy(quads + sizeof(first), first, sizeof(first));
        memset(pixels, 0, sizeof(pixels));
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                             &resources, &list) ==
               PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        for (uint32_t index = 0; index < WIDTH * HEIGHT; ++index)
            assert(pixels[index] == UINT16_C(0x07e0));
    }
}

static void test_depth_cutout(void) {
    enum {
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture[2] = {0, 1};
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    uint8_t *record;
    static const int16_t xy[8] = {0, 0, 128, 0, 128, 128, 0, 128};
    static const int16_t uv[8] = {0, 0, 32, 0, 32, 0, 0, 0};
    palette[1] = UINT16_C(0x07e0);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 2;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* The depth buffer is only reset by a clear record when the list
     * declares depth cut-out, so start it from a known state instead
     * of whatever the stack held. */
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes,
                        PXA_RASTER_CAP_TEXTURED_QUAD |
                            PXA_RASTER_CAP_DEPTH_CUTOUT,
                        2, 14, sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    put_u16(record + 4, UINT16_C(0x1234));
    offset += PXA_RASTER_CLEAR_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_TRANSPARENT_INDEX0;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    for (uint8_t vertex = 0; vertex < 4; ++vertex)
        put_vertex_depth(record + 8 + vertex * PXA_RASTER_VERTEX_BYTES,
                         xy[vertex * 2], xy[vertex * 2 + 1],
                         uv[vertex * 2], uv[vertex * 2 + 1], 255, 256);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    resources.capabilities |= PXA_RASTER_CAP_DEPTH_CUTOUT;
    put_u16(bytes + 6, 4);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    put_u16(bytes + 6, PXA_RASTER_ABI_MINOR);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[4 * 8 + 1] == UINT16_C(0x1234));
    assert(depth[4 * 8 + 1] == 0);
    assert(pixels[4 * 8 + 6] == UINT16_C(0x07e0));
    assert(depth[4 * 8 + 6] != 0);
}

static void test_fixed_alpha_blend(void) {
    enum {
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture = 1;
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint32_t offset;
    uint8_t *record;
    palette[1] = UINT16_C(0x001f);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD;
    resources.textures[0].pixels = &texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* The depth buffer is only reset by a clear record when the list
     * declares depth cut-out, so start it from a known state instead
     * of whatever the stack held. */
    memset(depth, 0, sizeof(depth));
    offset = begin_list(bytes,
                        PXA_RASTER_CAP_TEXTURED_QUAD |
                            PXA_RASTER_CAP_FIXED_ALPHA_BLEND,
                        2, 15, sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    put_u16(record + 4, UINT16_C(0xf800));
    offset += PXA_RASTER_CLEAR_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_BLEND_75;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    put_vertex_depth(record + 8, 0, 0, 0, 0, 255, 256);
    put_vertex_depth(record + 20, 128, 0, 0, 0, 255, 256);
    put_vertex_depth(record + 32, 128, 128, 0, 0, 255, 256);
    put_vertex_depth(record + 44, 0, 128, 0, 0, 255, 256);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    resources.capabilities |= PXA_RASTER_CAP_FIXED_ALPHA_BLEND;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    for (offset = 0; offset < 8u * 8u; ++offset) {
        assert(pixels[offset] == UINT16_C(0x3816));
        assert(depth[offset] == 0);
    }
}

static void test_painter_perspective_uv(void) {
    enum {
        WIDTH = 96,
        HEIGHT = 8,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES +
                      PXA_RASTER_TEXTURED_QUAD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture[16];
    uint16_t palette[256] = {0};
    uint16_t pixels[WIDTH * HEIGHT];
    uint16_t affine_pixels[WIDTH * HEIGHT];
    uint16_t coverage[WIDTH * HEIGHT];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    uint8_t *record;
    uint32_t index;
    for (index = 0; index < 16u; ++index) {
        texture[index] = (uint8_t)index;
        palette[index] = (uint16_t)(0x100u + index);
    }
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.palette_light_levels = 1;
    resources.capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                             PXA_RASTER_CAP_PAINTER_POLYGON |
                             PXA_RASTER_CAP_AFFINE_UV |
                             PXA_RASTER_CAP_PAINTER_PERSPECTIVE;
    resources.textures[0].pixels = texture;
    resources.textures[0].width = 16;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.stride_pixels = WIDTH;
    target.width = WIDTH;
    target.height = HEIGHT;
    /* A floor-like face: the left edge is one unit away and the right edge
     * eight, with the texture running across it. Perspective-correct UV has
     * to compress the far half towards the horizon; screen-linear UV spreads
     * the texels evenly instead. */
    record = bytes + begin_list(bytes, resources.capabilities, 1, 21,
                                sizeof(bytes));
    record[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
    record[1] = PXA_RASTER_QUAD_PAINTER;
    put_u16(record + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
    record[4] = 0;
    put_vertex_depth(record + 8, 0, 0, 0, 0, 0, 256);
    put_vertex_depth(record + 20, WIDTH * 16, 0, 16 * 16, 0, 0, 2048);
    put_vertex_depth(record + 32, WIDTH * 16, HEIGHT * 16, 16 * 16, 0, 0,
                     2048);
    put_vertex_depth(record + 44, 0, HEIGHT * 16, 0, 0, 0, 256);
    memset(pixels, 0, sizeof(pixels));
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    memcpy(affine_pixels, pixels, sizeof(pixels));
    /* Halfway across the face the two mappings must disagree: 1/z averages to
     * 0.5625, so the perspective sample sits below texel 2 while the linear
     * one is already at texel 8. */
    assert(pixels[WIDTH / 2u] == palette[1]);
    record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_AFFINE_UV;
    memset(pixels, 0, sizeof(pixels));
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[WIDTH / 2u] == palette[8]);
    assert(memcmp(affine_pixels, pixels, sizeof(pixels)) != 0);
    /* A face whose vertices all share one depth maps the same either way. */
    put_vertex_depth(record + 20, WIDTH * 16, 0, 16 * 16, 0, 0, 256);
    put_vertex_depth(record + 32, WIDTH * 16, HEIGHT * 16, 16 * 16, 0, 0, 256);
    memset(pixels, 0, sizeof(pixels));
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    memcpy(affine_pixels, pixels, sizeof(pixels));
    record[1] = PXA_RASTER_QUAD_PAINTER;
    memset(pixels, 0, sizeof(pixels));
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(memcmp(affine_pixels, pixels, sizeof(pixels)) == 0);
    put_vertex_depth(record + 20, WIDTH * 16, 0, 16 * 16, 0, 0, 2048);
    put_vertex_depth(record + 32, WIDTH * 16, HEIGHT * 16, 16 * 16, 0, 0,
                     2048);
    target.depth_pixels = coverage;
    target.depth_stride_pixels = WIDTH;
    resources.capabilities |= PXA_RASTER_CAP_COVERAGE_MASK;
    put_u32(bytes + 12, resources.capabilities);
    record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_COVERAGE_MASK;
    memset(coverage, 0, sizeof(coverage));
    memset(pixels, 0, sizeof(pixels));
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[WIDTH / 2u] == palette[1]);
    record[1] |= PXA_RASTER_QUAD_AFFINE_UV;
    memset(coverage, 0, sizeof(coverage));
    memset(pixels, 0, sizeof(pixels));
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
    assert(pixels[WIDTH / 2u] == palette[8]);
    record[1] &= (uint8_t)~PXA_RASTER_QUAD_AFFINE_UV;
    resources.capabilities &= ~PXA_RASTER_CAP_PAINTER_PERSPECTIVE;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) ==
           PXA_STATUS_UNSUPPORTED);
    /* Painter depth must honor affine UVs without losing inverse depth. The
     * texture samples differ, but the depth field must be exactly identical
     * at every pixel of this slanted face. */
    {
        uint16_t perspective_depth[WIDTH * HEIGHT];
        resources.capabilities = PXA_RASTER_CAP_KNOWN_MASK;
        put_u32(bytes + 12, PXA_RASTER_CAP_TEXTURED_QUAD |
                PXA_RASTER_CAP_PAINTER_POLYGON | PXA_RASTER_CAP_AFFINE_UV |
                PXA_RASTER_CAP_LIT_PALETTE_DEPTH | PXA_RASTER_CAP_PAINTER_DEPTH);
        target.scratch_mode = PXA_RASTER_SCRATCH_DEPTH16;
        record[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_LIT_PALETTE;
        memset(pixels, 0, sizeof(pixels));
        memset(coverage, 0, sizeof(coverage));
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                             &resources, &list) == PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        assert(pixels[WIDTH / 2u] == palette[1]);
        memcpy(perspective_depth, coverage, sizeof(coverage));
        record[1] |= PXA_RASTER_QUAD_AFFINE_UV;
        memset(pixels, 0, sizeof(pixels));
        memset(coverage, 0, sizeof(coverage));
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                             &resources, &list) == PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        assert(pixels[WIDTH / 2u] == palette[8]);
        assert(memcmp(perspective_depth, coverage, sizeof(coverage)) == 0);
        assert(coverage[0] > coverage[WIDTH - 1u] && coverage[WIDTH - 1u] > 0);
        /* A transparent affine texel must preserve the existing depth and
         * color; nonzero texels still use the same reciprocal depth field. */
        record[1] |= PXA_RASTER_QUAD_TRANSPARENT_INDEX0;
        for (index = 0; index < WIDTH * HEIGHT; ++index) {
            coverage[index] = 1;
            pixels[index] = 0xbeef;
        }
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                             &resources, &list) == PXA_STATUS_OK);
        pxa_raster_execute_draw_list(bytes, &list, &target, &resources, NULL);
        // execute_draw_list clears frame depth before this first primitive.
        assert(pixels[0] == 0xbeef && coverage[0] == 0);
        assert(pixels[WIDTH / 2u] == palette[8]);
        assert(coverage[WIDTH / 2u] == perspective_depth[WIDTH / 2u]);
    }
}

static void test_truncated_batch_headers(void) {
    uint16_t pixel;
    const pxa_raster_target_t target = {
        .pixels = &pixel, .width = 1, .height = 1, .stride_pixels = 1,
    };
    const pxa_raster_resources_t resources = {
        .capabilities = PXA_RASTER_CAP_SPRITE_BATCH | PXA_RASTER_CAP_TRIANGLE_BATCH,
    };
    const uint8_t types[] = {
        PXA_RASTER_RECORD_SPRITE, PXA_RASTER_RECORD_SPRITE_BATCH,
        PXA_RASTER_RECORD_TRIANGLE_BATCH,
    };
    for (size_t i = 0; i < sizeof(types); ++i) {
        uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_RECORD_HEADER_BYTES];
        pxa_raster_draw_list_view_t view;
        const uint32_t offset = begin_list(bytes, resources.capabilities, 1, 1, sizeof(bytes));
        bytes[offset] = types[i];
        put_u16(bytes + offset + 2, PXA_RASTER_RECORD_HEADER_BYTES);
        assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                            &resources, &view) == PXA_STATUS_PROTOCOL_ERROR);
    }
}

static void test_sprite_and_triangle_batches(void) {
    enum {
        SPRITE_RECORD_BYTES = PXA_RASTER_SPRITE_BATCH_HEADER_BYTES +
                              2 * PXA_RASTER_SPRITE_INSTANCE_BYTES,
        TRIANGLE_RECORD_BYTES = PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES +
                                3 * PXA_RASTER_VERTEX_BYTES,
        TOTAL_BYTES = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES +
                      SPRITE_RECORD_BYTES + TRIANGLE_RECORD_BYTES,
    };
    uint8_t bytes[TOTAL_BYTES];
    uint8_t texture = 1;
    uint16_t palette[256] = {0};
    uint16_t pixels[8 * 8];
    uint16_t depth[8 * 8];
    uint16_t split_pixels[8 * 8];
    uint16_t split_depth[8 * 8];
    pxa_raster_resources_t resources;
    pxa_raster_target_t target = {0};
    pxa_raster_draw_list_view_t list;
    pxa_raster_telemetry_t telemetry = {0};
    uint32_t offset;
    uint8_t *record;
    uint8_t *instance;
    palette[1] = UINT16_C(0x07e0);
    memset(&resources, 0, sizeof(resources));
    memset(&target, 0, sizeof(target));
    resources.palette = palette;
    resources.capabilities = PXA_RASTER_CAP_SPRITE_BATCH |
                             PXA_RASTER_CAP_TRIANGLE_BATCH;
    resources.textures[0].pixels = &texture;
    resources.textures[0].width = 1;
    resources.textures[0].height = 1;
    target.pixels = pixels;
    target.depth_pixels = depth;
    target.stride_pixels = 8;
    target.depth_stride_pixels = 8;
    target.width = 8;
    target.height = 8;
    /* An ordinary triangle must reset stale depth even without cut-out. */
    memset(depth, 0xff, sizeof(depth));
    offset = begin_list(bytes, resources.capabilities, 3, 10, sizeof(bytes));
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(record + 2, PXA_RASTER_CLEAR_BYTES);
    offset += PXA_RASTER_CLEAR_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_SPRITE_BATCH;
    put_u16(record + 2, SPRITE_RECORD_BYTES);
    put_u16(record + 8, 2);
    instance = record + PXA_RASTER_SPRITE_BATCH_HEADER_BYTES;
    put_u16(instance + 4, 2);
    put_u16(instance + 6, 2);
    put_u16(instance + 12, 1);
    put_u16(instance + 14, 1);
    instance += PXA_RASTER_SPRITE_INSTANCE_BYTES;
    put_u16(instance, 32);
    put_u16(instance + 4, 2);
    put_u16(instance + 6, 2);
    put_u16(instance + 12, 1);
    put_u16(instance + 14, 1);
    offset += SPRITE_RECORD_BYTES;
    record = bytes + offset;
    record[0] = PXA_RASTER_RECORD_TRIANGLE_BATCH;
    record[1] = PXA_RASTER_QUAD_SOLID_COLOR;
    put_u16(record + 2, TRIANGLE_RECORD_BYTES);
    put_u16(record + 6, UINT16_C(0xf800));
    put_u16(record + 8, 1);
    put_vertex_depth(record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES,
                     0, 64, 0, 0, 255, 256);
    put_vertex_depth(record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES + 12,
                     64, 64, 0, 0, 255, 256);
    put_vertex_depth(record + PXA_RASTER_TRIANGLE_BATCH_HEADER_BYTES + 24,
                     64, 0, 0, 0, 255, 256);
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target,
                                         &resources, &list) == PXA_STATUS_OK);
    pxa_raster_execute_draw_list(bytes, &list, &target, &resources,
                                 &telemetry);
    assert(telemetry.sprite_commands == 2 &&
           telemetry.textured_quad_commands == 1 &&
           telemetry.last_draw_list_bytes == sizeof(bytes));
    assert(pixels[0] == palette[1] && pixels[3 * 8 + 3] == UINT16_C(0xf800));
    memset(split_pixels, 0xff, sizeof(split_pixels));
    memset(split_depth, 0xff, sizeof(split_depth));
    target.pixels = split_pixels;
    target.depth_pixels = split_depth;
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 0, 3,
                                      NULL);
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 3, 8,
                                      NULL);
    assert(memcmp(split_pixels, pixels, sizeof(pixels)) == 0);
    assert(memcmp(split_depth, depth, sizeof(depth)) == 0);
}

/* A hardware color clear must preserve depth reset and accounting when the
 * remaining commands are split between two CPU workers. */
static void test_prefilled_clear(void) {
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_CLEAR_BYTES];
    uint32_t offset = begin_list(bytes, 0, 1, 27, sizeof(bytes));
    bytes[offset] = PXA_RASTER_RECORD_CLEAR_RGB565;
    put_u16(bytes + offset + 2, PXA_RASTER_CLEAR_BYTES);
    put_u16(bytes + offset + 4, 0x17bc);
    uint16_t cpu[10 * 8], accelerated[10 * 8], depth_cpu[10 * 8], depth_hw[10 * 8];
    for (unsigned i = 0; i < 80; ++i) {
        cpu[i] = accelerated[i] = 0xa55a;
        depth_cpu[i] = depth_hw[i] = 0xbeef;
    }
    pxa_raster_target_t target = {0};
    target.pixels = cpu; target.depth_pixels = depth_cpu;
    target.width = 8; target.height = 8; target.stride_pixels = 10; target.depth_stride_pixels = 10;
    pxa_raster_resources_t resources = {0};
    pxa_raster_draw_list_view_t list;
    assert(pxa_raster_validate_draw_list(bytes, sizeof(bytes), &target, &resources, &list) == PXA_STATUS_OK);
    list.uses_depth = 1;
    pxa_raster_telemetry_t a = {0}, b = {0};
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 0, 3, &a);
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 3, 8, &a);
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 0; x < 8; ++x) accelerated[y*10+x] = 0x17bc;
    target.pixels = accelerated; target.depth_pixels = depth_hw; target.prefilled_commands = 1;
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 0, 3, &b);
    pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, 3, 8, &b);
    assert(memcmp(cpu, accelerated, sizeof(cpu)) == 0);
    assert(memcmp(depth_cpu, depth_hw, sizeof(depth_cpu)) == 0);
    assert(a.covered_pixels == b.covered_pixels && a.clear_commands == b.clear_commands);
}

static void test_transient_depth_rows(void) {
    enum { width = 64, height = 101, first = 3, last = 98, sprites = 255 };
    uint8_t bytes[PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_TEXTURED_QUAD_BYTES +
                  sprites * PXA_RASTER_SPRITE_BYTES + PXA_RASTER_SPRITE_BATCH_HEADER_BYTES +
                  2 * PXA_RASTER_SPRITE_INSTANCE_BYTES + PXA_RASTER_TEXTURED_QUAD_BYTES +
                  PXA_RASTER_CLEAR_BYTES + PXA_RASTER_FLAT_QUAD_BYTES];
    uint16_t pixels[width * height], expected[width * height], depth[width * height];
    uint8_t texel = 1;
    uint16_t palette[256] = {0, 0xf800};
    pxa_raster_resources_t resources = {.palette = palette, .palette_light_levels = 1,
        .capabilities = PXA_RASTER_CAP_TEXTURED_QUAD | PXA_RASTER_CAP_PAINTER_POLYGON |
                        PXA_RASTER_CAP_LIT_PALETTE_DEPTH | PXA_RASTER_CAP_PAINTER_DEPTH |
                        PXA_RASTER_CAP_SPRITE_BATCH};
    resources.textures[0] = (pxa_raster_texture_t){&texel, 1, 1};
    pxa_raster_target_t target = {.pixels = pixels, .depth_pixels = depth,
        .stride_pixels = width, .depth_stride_pixels = width, .width = width, .height = height};
    const size_t body = PXA_RASTER_DRAW_HEADER_BYTES + PXA_RASTER_TEXTURED_QUAD_BYTES +
                        sprites * PXA_RASTER_SPRITE_BYTES + PXA_RASTER_SPRITE_BATCH_HEADER_BYTES +
                        2 * PXA_RASTER_SPRITE_INSTANCE_BYTES;
    for (int variant = 0; variant < 5; ++variant) {
        const int clear_last = variant == 1, triangle_fallback = variant == 2;
        const int prefilled = variant == 3;
        const uint32_t size = (uint32_t)body + clear_last * PXA_RASTER_CLEAR_BYTES +
            triangle_fallback * PXA_RASTER_TEXTURED_QUAD_BYTES +
            prefilled * (PXA_RASTER_CLEAR_BYTES + PXA_RASTER_FLAT_QUAD_BYTES);
        target.prefilled_commands = prefilled ? 2 : variant == 4 ? 1 : 0;
        resources.capabilities |= PXA_RASTER_CAP_FLAT_QUAD;
        uint8_t *r = bytes + begin_list(bytes, resources.capabilities,
            sprites + 2 + clear_last + triangle_fallback + 2 * prefilled, 1, size);
        if (prefilled) {
            r[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
            put_u16(r + 2, PXA_RASTER_CLEAR_BYTES);
            put_u16(r + 4, 0x7f7f);
            r += PXA_RASTER_CLEAR_BYTES;
            r[0] = PXA_RASTER_RECORD_FLAT_QUAD;
            put_u16(r + 2, PXA_RASTER_FLAT_QUAD_BYTES);
            put_u16(r + 4, 0x7f7f);
            for (unsigned i = 0; i < 4; ++i) {
                put_u16(r + 8 + i * 4, i == 1 || i == 2 ? width * 16 : 0);
                put_u16(r + 10 + i * 4, i >= 2 ? 48 * 16 : 0);
            }
            r += PXA_RASTER_FLAT_QUAD_BYTES;
        }
        uint8_t *first_quad = r;
        r[0] = PXA_RASTER_RECORD_TEXTURED_QUAD;
        r[1] = PXA_RASTER_QUAD_PAINTER | PXA_RASTER_QUAD_LIT_PALETTE | PXA_RASTER_QUAD_SOLID_COLOR;
        put_u16(r + 2, PXA_RASTER_TEXTURED_QUAD_BYTES);
        put_u16(r + 6, 0x07e0);
        for (unsigned i = 0; i < 4; ++i)
            put_vertex_depth(r + 8 + i * PXA_RASTER_VERTEX_BYTES,
                             i == 1 || i == 2 ? width * 16 : 0,
                             i >= 2 ? height * 16 : 0, 0, 0, 0, 256);
        r += PXA_RASTER_TEXTURED_QUAD_BYTES;
        for (unsigned i = 0; i < sprites; ++i, r += PXA_RASTER_SPRITE_BYTES) {
            r[0] = PXA_RASTER_RECORD_SPRITE;
            put_u16(r + 2, PXA_RASTER_SPRITE_BYTES);
            put_u16(r + 8, i % width);
            put_u16(r + 10, (uint16_t)((int)(i % 107) - 4));
            put_u16(r + 12, 2);
            put_u16(r + 14, 9);
            put_u16(r + 20, 1);
            put_u16(r + 22, 1);
        }
        r[0] = PXA_RASTER_RECORD_SPRITE_BATCH;
        put_u16(r + 2, PXA_RASTER_SPRITE_BATCH_HEADER_BYTES + 2 * PXA_RASTER_SPRITE_INSTANCE_BYTES);
        put_u16(r + 8, 2);
        r += PXA_RASTER_SPRITE_BATCH_HEADER_BYTES;
        for (unsigned i = 0; i < 2; ++i, r += PXA_RASTER_SPRITE_INSTANCE_BYTES) {
            put_u16(r, i * 4);
            put_u16(r + 2, 32);
            put_u16(r + 4, 4);
            put_u16(r + 6, 44);
            put_u16(r + 12, 1);
            put_u16(r + 14, 1);
        }
        if (clear_last) {
            r[0] = PXA_RASTER_RECORD_CLEAR_RGB565;
            put_u16(r + 2, PXA_RASTER_CLEAR_BYTES);
            put_u16(r + 4, 0x001f);
        }
        if (triangle_fallback) {
            memcpy(r, first_quad, PXA_RASTER_TEXTURED_QUAD_BYTES);
            r[1] = 0; /* Conventional depth triangles at the end of the indexed prefix. */
            put_u16(r + 6, 0);
        }
        pxa_raster_draw_list_view_t list;
        assert(pxa_raster_validate_draw_list(bytes, size, &target, &resources, &list) == PXA_STATUS_OK);
        pxa_raster_telemetry_t a = {0}, b = {0};
        memset(pixels, 0x7f, sizeof pixels);
        pxa_raster_execute_draw_list_rows(bytes, &list, &target, &resources, first, last, &a);
        memcpy(expected, pixels, sizeof pixels);
        memset(pixels, 0x7f, sizeof pixels);
        memset(depth, 0x5a, sizeof depth);
        pxa_raster_execute_transient_depth_rows(bytes, &list, &target, &resources, first, last, &b);
        assert(memcmp(pixels, expected, sizeof pixels) == 0);
        assert(a.covered_pixels == b.covered_pixels && a.clear_commands == b.clear_commands &&
               a.textured_quad_commands == b.textured_quad_commands && a.sprite_commands == b.sprite_commands &&
               a.flat_quad_commands == b.flat_quad_commands && a.last_covered_pixels == b.last_covered_pixels);
        for (unsigned i = 0; i < width * height; ++i)
            if (i < first * width || i >= last * width) assert(depth[i] == 0x5a5a);
    }
}

int main(void) {
    test_transient_depth_rows();
    test_prefilled_clear();
    test_upload_validation();
    test_painter_lit_palette_and_transparency();
    test_painter_triangle();
    test_quads_clipping_uv_and_telemetry();
    test_additive_capability_fallback();
    test_sprite_scaling_and_clipping();
    test_sprite_texel_alpha();
    test_sprite_scaling_ratios();
    test_perspective_uv_and_solid_depth();
    test_affine_uv_flag_and_depth();
    test_lit_palette_depth();
    test_painter_depth();
    test_depth_span_equivalence();
    test_perspective_depth_span_occlusion();
    test_painter_depth_lit_terrain();
    test_painter_mixed_with_depth();
    test_coverage_mask();
    test_solid_coverage_occlusion();
    test_depth_cutout();
    test_fixed_alpha_blend();
    test_painter_perspective_uv();
    test_truncated_batch_headers();
    test_sprite_and_triangle_batches();
    return 0;
}

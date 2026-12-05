#include "pxsys/theme.h"

#include <string.h>

#define PXSYS_THEME_MAGIC UINT32_C(0x50585448)

typedef struct {
    void* context;
    pxsys_theme_changed_fn callback;
} theme_observer_t;

struct pxsys_theme_service {
    uint32_t magic;
    size_t observer_capacity;
    size_t observer_count;
    uint8_t notifying;
    pxsys_allocator_t allocator;
    pxsys_theme_snapshot_t current;
    theme_observer_t* observers;
};

static int service_valid(const pxsys_theme_service_t* service) {
    return service != NULL && service->magic == PXSYS_THEME_MAGIC;
}

pxsys_status_t pxsys_theme_snapshot_validate(
    const pxsys_theme_snapshot_t* snapshot) {
    size_t role;
    if (snapshot == NULL || snapshot->struct_size < sizeof(*snapshot) ||
        snapshot->configured_mode > PXSYS_THEME_MODE_CUSTOM ||
        snapshot->effective_scheme > PXSYS_COLOR_SCHEME_DARK ||
        snapshot->contrast > PXSYS_CONTRAST_HIGH || snapshot->base_font_px == 0 ||
        snapshot->base_spacing_px == 0 || snapshot->motion_scale_per_mille > 1000 ||
        snapshot->theme_id_size > PXSYS_THEME_ID_MAX_BYTES ||
        snapshot->theme_id[snapshot->theme_id_size] != '\0' ||
        (snapshot->configured_mode == PXSYS_THEME_MODE_CUSTOM &&
         snapshot->theme_id_size == 0))
        return PXSYS_STATUS_INVALID_ARGUMENT;
    for (role = 0; role < PXSYS_TYPOGRAPHY_ROLE_COUNT; ++role) {
        if (snapshot->typography_px[role] == 0)
            return PXSYS_STATUS_INVALID_ARGUMENT;
    }
    return PXSYS_STATUS_OK;
}

static int snapshot_valid(const pxsys_theme_snapshot_t* snapshot) {
    return pxsys_theme_snapshot_validate(snapshot) == PXSYS_STATUS_OK;
}

typedef struct {
    uint32_t primary, on_primary, primary_container, on_primary_container;
    uint32_t secondary, on_secondary, secondary_container, on_secondary_container;
    uint32_t tertiary, on_tertiary, tertiary_container, on_tertiary_container;
    uint32_t inverse_primary;
} palette_colors_t;

/* The default blue uses tuned shell colors. Teal, violet and amber use
 * precomputed SchemeTonalSpot colors, with no device-side HCT calculation. */
static const palette_colors_t palettes[2][PXSYS_THEME_PALETTE_COUNT] = {
    {
        {0xff355a9f, 0xffffffff, 0xffdae7ff, 0xff203c70,
         0xff575e71, 0xffffffff, 0xffdbe2f9, 0xff3f4759,
         0xff725573, 0xffffffff, 0xfffcd7fb, 0xff583e5a, 0xffadc8ff},
        {0xff006a62, 0xffffffff, 0xff9df2e6, 0xff005049,
         0xff4a635f, 0xffffffff, 0xffcce8e3, 0xff324b48,
         0xff46617a, 0xffffffff, 0xffcde5ff, 0xff2e4961, 0xff81d5ca},
        {0xff6a548d, 0xffffffff, 0xffecdcff, 0xff513c73,
         0xff645a70, 0xffffffff, 0xffeadef7, 0xff4c4357,
         0xff7f525c, 0xffffffff, 0xffffd9e0, 0xff643b44, 0xffd5bbfc},
        {0xff845316, 0xffffffff, 0xffffdcbc, 0xff683d00,
         0xff725a42, 0xffffffff, 0xfffeddbe, 0xff58432c,
         0xff57633b, 0xffffffff, 0xffdae9b6, 0xff3f4b25, 0xfffbba73},
        {0xffb62500, 0xffffffff, 0xffffdad2, 0xff8b1a00,
         0xff7f543b, 0xffffffff, 0xffffdbc9, 0xff643d25,
         0xff815521, 0xffffffff, 0xffffdcbc, 0xff653e0a, 0xffffb4a3},
        {0xff36693e, 0xffffffff, 0xffb7f1ba, 0xff1d5128,
         0xff516351, 0xffffffff, 0xffd4e8d1, 0xff3a4b3a,
         0xff39656c, 0xffffffff, 0xffbdeaf3, 0xff1f4d54, 0xff9cd49f},
        {0xff963461, 0xffffffff, 0xfff5dce7, 0xff702647,
         0xff7f525d, 0xffffffff, 0xffffd9e0, 0xff643b45,
         0xff5e5a7d, 0xffffffff, 0xffe4dfff, 0xff1a1836, 0xffffafd4},
        {0xff575f6b, 0xffffffff, 0xffdbe3f1, 0xff3f4753,
         0xff5a5f66, 0xffffffff, 0xffdfe2eb, 0xff42474e,
         0xff535f70, 0xffffffff, 0xffd6e3f7, 0xff3b4858, 0xffbfc7d5},
    },
    {
        {0xffadc8ff, 0xff112b56, 0xff293f68, 0xffdfebff,
         0xffbfc6dc, 0xff293042, 0xff3f4759, 0xffdbe2f9,
         0xffdfbbde, 0xff402743, 0xff583e5a, 0xfffcd7fb, 0xff355a9f},
        {0xff81d5ca, 0xff003732, 0xff005049, 0xff9df2e6,
         0xffb1ccc7, 0xff1c3531, 0xff324b48, 0xffcce8e3,
         0xffaec9e6, 0xff163349, 0xff2e4961, 0xffcde5ff, 0xff006a62},
        {0xffd5bbfc, 0xff3a255b, 0xff513c73, 0xffecdcff,
         0xffcec2db, 0xff352d40, 0xff4c4357, 0xffeadef7,
         0xfff1b7c3, 0xff4b252e, 0xff643b44, 0xffffd9e0, 0xff6a548d},
        {0xfffbba73, 0xff492900, 0xff683d00, 0xffffdcbc,
         0xffe0c1a3, 0xff402d18, 0xff58432c, 0xfffeddbe,
         0xffbecc9b, 0xff293411, 0xff3f4b25, 0xffdae9b6, 0xff845316},
        {0xffffb4a3, 0xff630f00, 0xff8b1a00, 0xffffdad2,
         0xfff3ba9b, 0xff4a2811, 0xff643d25, 0xffffdbc9,
         0xfff6bb7d, 0xff492900, 0xff653e0a, 0xffffdcbc, 0xffb62500},
        {0xff9cd49f, 0xff003914, 0xff1d5128, 0xffb7f1ba,
         0xffb8ccb6, 0xff243425, 0xff3a4b3a, 0xffd4e8d1,
         0xffa1ced7, 0xff00363d, 0xff1f4d54, 0xffbdeaf3, 0xff36693e},
        {0xffffafd4, 0xff620041, 0xff8a005d, 0xffffd8e7,
         0xfff1b7c4, 0xff4a252f, 0xff643b45, 0xffffd9e0,
         0xffc7c2ea, 0xff2f2d4c, 0xff464364, 0xffe4dfff, 0xffb5007b},
        {0xffbfc7d5, 0xff29313c, 0xff3f4753, 0xffdbe3f1,
         0xffc3c7cf, 0xff2c3137, 0xff42474e, 0xffdfe2eb,
         0xffbbc7db, 0xff253140, 0xff3b4858, 0xffd6e3f7, 0xff575f6b},
    },
};

typedef struct {
    uint32_t surface, on_surface, on_surface_variant, outline, surface_variant;
    uint32_t lowest, low, container, high, highest, outline_variant;
    uint32_t inverse_surface, inverse_on_surface, background, muted;
} palette_neutrals_t;

/* In light mode, settings cards (low) sit above the page background.
 * Reserve the stronger palette tints for actions and selected controls. */
static const palette_neutrals_t base_neutrals[2][PXSYS_THEME_PALETTE_CORAL] = {
    {
        {0xfff9faff, 0xff151922, 0xff515b6e, 0xff6c778b, 0xffe1e7f1,
         0xffffffff, 0xfffcfdff, 0xffeef2f8, 0xffe7ecf5, 0xffdfe6f1,
         0xffd5ddea, 0xff2b3443, 0xffeff3fa, 0xfff2f5fa, 0xff515b6e},
        {0xfffafcfb, 0xff1c2422, 0xff475450, 0xff76817d, 0xffe1e8e5,
         0xffffffff, 0xfffbfefc, 0xffecefee, 0xffe3e9e6, 0xffdbe3df,
         0xffd1d9d5, 0xff2b3230, 0xffecf2f0, 0xfff0f4f2, 0xff475450},
        {0xfffcfafc, 0xff242129, 0xff544f59, 0xff807a85, 0xffe6e2e9,
         0xffffffff, 0xfffefcfe, 0xfff0edf2, 0xffe8e4eb, 0xffe0dce4,
         0xffd7d1da, 0xff322f35, 0xfff6eef7, 0xfff4f1f5, 0xff544f59},
        {0xfffcfbf8, 0xff28241e, 0xff58534a, 0xff837c70, 0xffe9e5de,
         0xffffffff, 0xfffffdf9, 0xfff1efe9, 0xffeae6df, 0xffe2ddd4,
         0xffdad5ca, 0xff372f28, 0xfffdeee3, 0xfff5f3ee, 0xff58534a},
    },
    {
        {0xff141922, 0xffe8ecf5, 0xffb7c1d3, 0xff8795ab, 0xff394658,
         0xff0d1016, 0xff191f2a, 0xff1f2734, 0xff273141, 0xff303c4e,
         0xff303b4c, 0xffe8ecf5, 0xff2b3443, 0xff10131a, 0xffb7c1d3},
        {0xff0e1514, 0xffdde4e2, 0xffbec9c6, 0xff899390, 0xff3f4947,
         0xff090f0e, 0xff161d1c, 0xff1a2120, 0xff252b2a, 0xff303635,
         0xff3f4947, 0xffdde4e2, 0xff2b3230, 0xff0e1514, 0xffbec9c6},
        {0xff151218, 0xffe7e0e8, 0xffcbc4cf, 0xff958e99, 0xff49454e,
         0xff0f0d12, 0xff1d1a20, 0xff211e24, 0xff2c292f, 0xff37333a,
         0xff49454e, 0xffe7e0e8, 0xff322f35, 0xff151218, 0xffcbc4cf},
        {0xff19120c, 0xffeee0d5, 0xffd5c3b5, 0xff9d8e81, 0xff50453a,
         0xff130d07, 0xff211a14, 0xff251e17, 0xff302921, 0xff3b332c,
         0xff50453a, 0xffeee0d5, 0xff372f28, 0xff19120c, 0xffd5c3b5},
    },
};

static const palette_neutrals_t neutrals[2][PXSYS_THEME_PALETTE_COUNT - PXSYS_THEME_PALETTE_CORAL] = {
    {
        {0xfffcfaf9, 0xff282220, 0xff594e4b, 0xff837975, 0xffeae3e0,
         0xffffffff, 0xfffffcfb, 0xfff2edeb, 0xffeae4e1, 0xffe3dcd8,
         0xffdad2ce, 0xff3d2c28, 0xffffede9, 0xfff5f1ef, 0xff594e4b},
        {0xfffafcf8, 0xff21251e, 0xff4d564b, 0xff798274, 0xffe2e8df,
         0xffffffff, 0xfffcfefa, 0xffedf0eb, 0xffe5eae1, 0xffdde3d9,
         0xffd3dbce, 0xff2d322c, 0xffeef2e9, 0xfff1f4ee, 0xff4d564b},
        {0xfffcfafb, 0xff282226, 0xff574d54, 0xff837980, 0xffeae2e6,
         0xffffffff, 0xfffffbfd, 0xfff2edef, 0xffeae4e7, 0xffe3dce0,
         0xffdad2d6, 0xff3b2c32, 0xffffecf2, 0xfff5f1f3, 0xff574d54},
        {0xfffafbfc, 0xff232529, 0xff50555b, 0xff7a7f85, 0xffe2e5e8,
         0xffffffff, 0xfffcfdfe, 0xffedeff1, 0xffe5e8eb, 0xffdde1e5,
         0xffd2d6db, 0xff303031, 0xfff2f0f1, 0xfff1f3f5, 0xff50555b},
    },
    {
        {0xff1e100d, 0xfff9dcd6, 0xffe0bfb8, 0xffa78a84, 0xff58413c,
         0xff180b08, 0xff271814, 0xff2b1c18, 0xff372622, 0xff42312d,
         0xff58413c, 0xfff9dcd6, 0xff3d2c28, 0xff1e100d, 0xffe0bfb8},
        {0xff101510, 0xffe0e4db, 0xffc1c9be, 0xff8b9389, 0xff424940,
         0xff0b0f0b, 0xff181d18, 0xff1c211c, 0xff272b26, 0xff313630,
         0xff424940, 0xffe0e4db, 0xff2d322c, 0xff101510, 0xffc1c9be},
        {0xff1c1015, 0xfff4dde4, 0xffdac0c9, 0xffa28a94, 0xff544249,
         0xff160b10, 0xff25181e, 0xff291c22, 0xff34262c, 0xff3f3137,
         0xff544249, 0xfff4dde4, 0xff3b2c32, 0xff1c1015, 0xffdac0c9},
        {0xff131314, 0xffe4e2e3, 0xffc8c6c7, 0xff919092, 0xff474748,
         0xff0e0e0f, 0xff1b1b1d, 0xff1f1f21, 0xff2a2a2b, 0xff353536,
         0xff474748, 0xffe4e2e3, 0xff303031, 0xff131314, 0xffc8c6c7},
    },
};

static uint32_t mix_neutrals(uint32_t first, uint32_t second) {
    /* Average each channel without carrying into the next one. */
    return (first & second) + (((first ^ second) & UINT32_C(0xfefefefe)) >> 1);
}

static void apply_neutrals(pxsys_theme_snapshot_t* snapshot,
                           const palette_neutrals_t* neutral) {
    snapshot->colors[PXSYS_COLOR_BACKGROUND] = neutral->background;
    snapshot->colors[PXSYS_COLOR_ON_BACKGROUND] = neutral->on_surface;
    snapshot->colors[PXSYS_COLOR_SURFACE] = neutral->surface;
    snapshot->colors[PXSYS_COLOR_TEXT_PRIMARY] = neutral->on_surface;
    snapshot->colors[PXSYS_COLOR_TEXT_SECONDARY] = neutral->muted;
    snapshot->colors[PXSYS_COLOR_BORDER] = neutral->outline;
    snapshot->colors[PXSYS_COLOR_SURFACE_VARIANT] = neutral->surface_variant;
    snapshot->colors[PXSYS_COLOR_ON_SURFACE_VARIANT] = neutral->on_surface_variant;
    snapshot->colors[PXSYS_COLOR_SURFACE_CONTAINER_LOWEST] = neutral->lowest;
    snapshot->colors[PXSYS_COLOR_SURFACE_CONTAINER_LOW] = neutral->low;
    snapshot->colors[PXSYS_COLOR_SURFACE_CONTAINER] = neutral->container;
    snapshot->colors[PXSYS_COLOR_SURFACE_CONTAINER_HIGH] = neutral->high;
    snapshot->colors[PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST] = neutral->highest;
    snapshot->colors[PXSYS_COLOR_OUTLINE_VARIANT] = neutral->outline_variant;
    snapshot->colors[PXSYS_COLOR_INVERSE_SURFACE] = neutral->inverse_surface;
    snapshot->colors[PXSYS_COLOR_INVERSE_ON_SURFACE] = neutral->inverse_on_surface;
    if (snapshot->contrast == PXSYS_CONTRAST_HIGH) {
        const uint32_t endpoint = snapshot->effective_scheme == PXSYS_COLOR_SCHEME_DARK
            ? UINT32_C(0xffffffff) : UINT32_C(0xff000000);
        const uint32_t foreground = mix_neutrals(neutral->on_surface, endpoint);
        snapshot->colors[PXSYS_COLOR_ON_BACKGROUND] = foreground;
        snapshot->colors[PXSYS_COLOR_TEXT_PRIMARY] = foreground;
        snapshot->colors[PXSYS_COLOR_TEXT_SECONDARY] =
            mix_neutrals(neutral->muted, foreground);
        snapshot->colors[PXSYS_COLOR_ON_SURFACE_VARIANT] =
            mix_neutrals(neutral->on_surface, foreground);
        snapshot->colors[PXSYS_COLOR_BORDER] =
            mix_neutrals(neutral->outline, neutral->on_surface);
        snapshot->colors[PXSYS_COLOR_OUTLINE_VARIANT] =
            mix_neutrals(neutral->outline_variant, neutral->on_surface);
    }
}

const char* pxsys_theme_palette_name(pxsys_theme_palette_t palette) {
    static const char* const names[PXSYS_THEME_PALETTE_COUNT] = {
        "blue", "teal", "violet", "amber", "coral", "sage", "rose", "graphite",
    };
    return (unsigned)palette < PXSYS_THEME_PALETTE_COUNT ? names[palette] : NULL;
}

pxsys_status_t pxsys_theme_snapshot_apply_palette(pxsys_theme_snapshot_t* snapshot,
                                                  pxsys_theme_palette_t palette) {
    const palette_colors_t* colors;
    const palette_neutrals_t* neutral;
    const char* name = pxsys_theme_palette_name(palette);
    size_t name_size;
    if (!snapshot_valid(snapshot) || name == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    colors = &palettes[snapshot->effective_scheme][palette];
    snapshot->colors[PXSYS_COLOR_ACCENT] = colors->primary;
    snapshot->colors[PXSYS_COLOR_ON_ACCENT] = colors->on_primary;
    snapshot->colors[PXSYS_COLOR_PRIMARY_CONTAINER] = colors->primary_container;
    snapshot->colors[PXSYS_COLOR_ON_PRIMARY_CONTAINER] = colors->on_primary_container;
    snapshot->colors[PXSYS_COLOR_SECONDARY] = colors->secondary;
    snapshot->colors[PXSYS_COLOR_ON_SECONDARY] = colors->on_secondary;
    snapshot->colors[PXSYS_COLOR_SECONDARY_CONTAINER] = colors->secondary_container;
    snapshot->colors[PXSYS_COLOR_ON_SECONDARY_CONTAINER] = colors->on_secondary_container;
    snapshot->colors[PXSYS_COLOR_TERTIARY] = colors->tertiary;
    snapshot->colors[PXSYS_COLOR_ON_TERTIARY] = colors->on_tertiary;
    snapshot->colors[PXSYS_COLOR_TERTIARY_CONTAINER] = colors->tertiary_container;
    snapshot->colors[PXSYS_COLOR_ON_TERTIARY_CONTAINER] = colors->on_tertiary_container;
    snapshot->colors[PXSYS_COLOR_INVERSE_PRIMARY] = colors->inverse_primary;
    snapshot->colors[PXSYS_COLOR_SURFACE_TINT] = colors->primary;
    neutral = palette >= PXSYS_THEME_PALETTE_CORAL
                  ? &neutrals[snapshot->effective_scheme][palette - PXSYS_THEME_PALETTE_CORAL]
                  : &base_neutrals[snapshot->effective_scheme][palette];
    apply_neutrals(snapshot, neutral);
    if (palette == PXSYS_THEME_PALETTE_BLUE) {
        snapshot->configured_mode = snapshot->effective_scheme == PXSYS_COLOR_SCHEME_DARK
                                        ? PXSYS_THEME_MODE_DARK : PXSYS_THEME_MODE_LIGHT;
        snapshot->theme_id_size = 0;
        snapshot->theme_id[0] = '\0';
    } else {
        name_size = strlen(name);
        snapshot->configured_mode = PXSYS_THEME_MODE_CUSTOM;
        snapshot->theme_id_size = (uint16_t)name_size;
        memcpy(snapshot->theme_id, name, name_size + 1u);
    }
    return PXSYS_STATUS_OK;
}

void pxsys_theme_snapshot_init(pxsys_theme_snapshot_t* snapshot, pxsys_color_scheme_t scheme) {
    static const uint32_t light[PXSYS_COLOR_TOKEN_COUNT] = {
        UINT32_C(0xfff7f7f8), UINT32_C(0xffffffff), UINT32_C(0xff171719), UINT32_C(0xff626269),
        UINT32_C(0xffd8d8dc), UINT32_C(0xff1769e0), UINT32_C(0xffffffff), UINT32_C(0xffb42318),
        UINT32_C(0xffa15c00), UINT32_C(0xff18794e), UINT32_C(0x66000000),
    };
    static const uint32_t dark[PXSYS_COLOR_TOKEN_COUNT] = {
        UINT32_C(0xff111214), UINT32_C(0xff1c1d20), UINT32_C(0xfff1f1f2), UINT32_C(0xffaaaab0),
        UINT32_C(0xff3a3b40), UINT32_C(0xff69a7ff), UINT32_C(0xff0d203d), UINT32_C(0xffff7b72),
        UINT32_C(0xffffb454), UINT32_C(0xff5bd69a), UINT32_C(0x99000000),
    };
    if (snapshot == NULL)
        return;
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->struct_size = sizeof(*snapshot);
    snapshot->configured_mode = PXSYS_THEME_MODE_SYSTEM;
    snapshot->effective_scheme =
        scheme <= PXSYS_COLOR_SCHEME_DARK ? scheme : PXSYS_COLOR_SCHEME_LIGHT;
    snapshot->contrast = PXSYS_CONTRAST_NORMAL;
    memcpy(snapshot->colors, snapshot->effective_scheme == PXSYS_COLOR_SCHEME_DARK ? dark : light,
           sizeof(light));
    if (snapshot->effective_scheme == PXSYS_COLOR_SCHEME_DARK) {
        snapshot->colors[PXSYS_COLOR_ON_ERROR] = UINT32_C(0xff690005);
        snapshot->colors[PXSYS_COLOR_ERROR_CONTAINER] = UINT32_C(0xff93000a);
        snapshot->colors[PXSYS_COLOR_ON_ERROR_CONTAINER] = UINT32_C(0xffffdad6);
    } else {
        snapshot->colors[PXSYS_COLOR_ON_ERROR] = UINT32_C(0xffffffff);
        snapshot->colors[PXSYS_COLOR_ERROR_CONTAINER] = UINT32_C(0xffffdad6);
        snapshot->colors[PXSYS_COLOR_ON_ERROR_CONTAINER] = UINT32_C(0xff410002);
    }
    snapshot->base_font_px = 16;
    snapshot->base_spacing_px = 4;
    snapshot->base_radius_px = 4;
    snapshot->motion_scale_per_mille = 1000;
    snapshot->typography_px[PXSYS_TYPOGRAPHY_DISPLAY] = 28;
    snapshot->typography_px[PXSYS_TYPOGRAPHY_HEADLINE] = 24;
    snapshot->typography_px[PXSYS_TYPOGRAPHY_TITLE] = 20;
    snapshot->typography_px[PXSYS_TYPOGRAPHY_BODY] = 16;
    snapshot->typography_px[PXSYS_TYPOGRAPHY_LABEL] = 14;
    snapshot->typography_px[PXSYS_TYPOGRAPHY_CAPTION] = 12;
    (void)pxsys_theme_snapshot_apply_palette(snapshot, PXSYS_THEME_PALETTE_BLUE);
    snapshot->configured_mode = PXSYS_THEME_MODE_SYSTEM;
}

uint16_t pxsys_theme_typography_px(const pxsys_theme_snapshot_t* snapshot,
                                   pxsys_typography_role_t role) {
    if (pxsys_theme_snapshot_validate(snapshot) != PXSYS_STATUS_OK ||
        role >= PXSYS_TYPOGRAPHY_ROLE_COUNT)
        return 0;
    return snapshot->typography_px[role];
}

pxsys_status_t pxsys_theme_snapshot_init_custom(pxsys_theme_snapshot_t* snapshot,
                                                pxsys_string_t theme_id,
                                                pxsys_color_scheme_t base_scheme) {
    if (snapshot == NULL || theme_id.data == NULL || theme_id.size == 0 ||
        theme_id.size > PXSYS_THEME_ID_MAX_BYTES ||
        base_scheme > PXSYS_COLOR_SCHEME_DARK) {
        return PXSYS_STATUS_INVALID_ARGUMENT;
    }
    pxsys_theme_snapshot_init(snapshot, base_scheme);
    snapshot->configured_mode = PXSYS_THEME_MODE_CUSTOM;
    snapshot->theme_id_size = (uint16_t)theme_id.size;
    memcpy(snapshot->theme_id, theme_id.data, theme_id.size);
    snapshot->theme_id[theme_id.size] = '\0';
    return PXSYS_STATUS_OK;
}

void pxsys_theme_service_config_init(pxsys_theme_service_config_t* config) {
    if (config == NULL)
        return;
    memset(config, 0, sizeof(*config));
    config->struct_size = sizeof(*config);
    config->max_observers = 16;
    config->allocator.struct_size = sizeof(config->allocator);
}

pxsys_status_t pxsys_theme_service_create(const pxsys_theme_service_config_t* config,
                                          const pxsys_theme_snapshot_t* initial,
                                          pxsys_theme_service_t** output) {
    pxsys_theme_service_t* service;
    if (output == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    *output = NULL;
    if (config == NULL || config->struct_size < sizeof(*config) || config->max_observers == 0 ||
        config->max_observers > SIZE_MAX / sizeof(theme_observer_t) ||
        config->allocator.struct_size < sizeof(config->allocator) ||
        config->allocator.allocate == NULL || config->allocator.release == NULL ||
        !snapshot_valid(initial)) {
        return PXSYS_STATUS_INVALID_ARGUMENT;
    }
    service = (pxsys_theme_service_t*)config->allocator.allocate(config->allocator.context,
                                                                 sizeof(*service));
    if (service == NULL)
        return PXSYS_STATUS_NO_MEMORY;
    memset(service, 0, sizeof(*service));
    service->observers = (theme_observer_t*)config->allocator.allocate(
        config->allocator.context, config->max_observers * sizeof(*service->observers));
    if (service->observers == NULL) {
        config->allocator.release(config->allocator.context, service);
        return PXSYS_STATUS_NO_MEMORY;
    }
    memset(service->observers, 0, config->max_observers * sizeof(*service->observers));
    service->observer_capacity = config->max_observers;
    service->allocator = config->allocator;
    service->current = *initial;
    service->current.struct_size = sizeof(service->current);
    service->current.generation = 1;
    service->magic = PXSYS_THEME_MAGIC;
    *output = service;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_theme_service_destroy(pxsys_theme_service_t* service) {
    pxsys_allocator_t allocator;
    if (!service_valid(service))
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (service->notifying)
        return PXSYS_STATUS_BUSY;
    allocator = service->allocator;
    service->magic = 0;
    allocator.release(allocator.context, service->observers);
    allocator.release(allocator.context, service);
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_theme_service_update(pxsys_theme_service_t* service,
                                          const pxsys_theme_snapshot_t* snapshot) {
    size_t index;
    uint64_t generation;
    if (!service_valid(service) || !snapshot_valid(snapshot))
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (service->notifying)
        return PXSYS_STATUS_BUSY;
    generation = service->current.generation == UINT64_MAX ? 1 : service->current.generation + 1u;
    service->current = *snapshot;
    service->current.struct_size = sizeof(service->current);
    service->current.generation = generation;
    service->notifying = 1;
    for (index = 0; index < service->observer_capacity; ++index) {
        if (service->observers[index].callback != NULL) {
            service->observers[index].callback(service->observers[index].context,
                                               &service->current);
        }
    }
    service->notifying = 0;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_theme_service_get(const pxsys_theme_service_t* service,
                                       pxsys_theme_snapshot_t* snapshot) {
    if (!service_valid(service) || snapshot == NULL || snapshot->struct_size < sizeof(*snapshot))
        return PXSYS_STATUS_INVALID_ARGUMENT;
    *snapshot = service->current;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_theme_service_subscribe(pxsys_theme_service_t* service, void* context,
                                             pxsys_theme_changed_fn callback) {
    size_t index;
    if (!service_valid(service) || callback == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (service->notifying)
        return PXSYS_STATUS_BUSY;
    for (index = 0; index < service->observer_capacity; ++index) {
        if (service->observers[index].callback == callback &&
            service->observers[index].context == context) {
            return PXSYS_STATUS_ALREADY_EXISTS;
        }
    }
    if (service->observer_count == service->observer_capacity)
        return PXSYS_STATUS_RESOURCE_LIMIT;
    for (index = 0; index < service->observer_capacity; ++index) {
        if (service->observers[index].callback == NULL)
            break;
    }
    service->observers[index].context = context;
    service->observers[index].callback = callback;
    service->observer_count++;
    service->notifying = 1;
    callback(context, &service->current);
    service->notifying = 0;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_theme_service_unsubscribe(pxsys_theme_service_t* service, void* context,
                                               pxsys_theme_changed_fn callback) {
    size_t index;
    if (!service_valid(service) || callback == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (service->notifying)
        return PXSYS_STATUS_BUSY;
    for (index = 0; index < service->observer_capacity; ++index) {
        if (service->observers[index].callback == callback &&
            service->observers[index].context == context) {
            memset(&service->observers[index], 0, sizeof(service->observers[index]));
            service->observer_count--;
            return PXSYS_STATUS_OK;
        }
    }
    return PXSYS_STATUS_NOT_FOUND;
}

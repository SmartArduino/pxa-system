#ifndef PXA_LVGL_UI_H
#define PXA_LVGL_UI_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "pxa/ui.h"
#include "pxa/asset_object.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*pxa_lvgl_ui_execute_callback_fn)(void *data);
typedef pxa_status_t (*pxa_lvgl_ui_execute_fn)(
    pxa_lvgl_ui_execute_callback_fn callback, void *callback_data,
    void *user_data);

typedef const void *(*pxa_lvgl_ui_resolve_asset_fn)(
    const uint8_t *path, size_t path_size, void *user_data);
/* Runtime-thread lookup only; success returns one retained IMAGE reference.
 * No file I/O, loading, decode or waiting is allowed in this callback. */
typedef pxa_status_t (*pxa_lvgl_ui_acquire_image_fn)(
    pxa_component_t component, pxa_handle64_t handle, pxa_asset_object_t **output, void *user_data);
typedef void (*pxa_lvgl_ui_release_asset_fn)(
    const void *source, void *user_data);
typedef void (*pxa_lvgl_ui_event_fn)(
    uint32_t surface, uint32_t node, pxa_ui_event_kind_t kind,
    uint16_t flags, const void *value, size_t value_size, void *user_data);
typedef uint64_t (*pxa_lvgl_ui_now_us_fn)(void *user_data);

typedef struct {
    uint32_t rgba[PXA_UI_THEME_ROLE_COUNT];
    const void *caption_font;
    const void *label_font;
    const void *body_font;
    const void *title_font;
    const void *headline_font;
    const void *display_font;
    const void *icon_font;
} pxa_lvgl_ui_theme_t;

typedef struct {
    uint32_t struct_size;
    void *allocator_context;
    pxa_ui_allocate_fn allocate;
    pxa_ui_release_fn release;
    void *execute_user_data;
    pxa_lvgl_ui_execute_fn execute;
    pxa_lvgl_ui_theme_t theme;
    /* A successful resolve returns one retained reference. Canvas preparation
     * calls resolve outside execute; providers synchronize shared cache state.
     * Release can run inside execute when objects or frames are replaced. */
    pxa_lvgl_ui_resolve_asset_fn resolve_asset;
    pxa_lvgl_ui_acquire_image_fn acquire_image;
    pxa_lvgl_ui_release_asset_fn release_asset;
    void *asset_user_data;
    pxa_lvgl_ui_event_fn event_callback;
    pxa_lvgl_ui_now_us_fn now_us;
    void *callback_user_data;
    pxa_ui_environment_t primary_environment;
    void *parent_object;
    /* Per-adapter bounds. Zero derives a full-display bound from the primary
     * environment. Snapshot limit includes alignment padding; alpha limit is
     * for one RGB565+A8 plane. Multiple overlays retain two planes for
     * transactional reuse, releasing the spare when returning to one/none.
     * Snapshot growth can hold old and candidate storage; these per-buffer
     * limits are not a global native-heap cap. */
    size_t snapshot_limit_bytes;
    size_t alpha_limit_bytes;
    /* Optional sized Canvas text. Borrowed path, alive until deinit. Fonts are
     * created only when requested; at most 16 pixel sizes per adapter lifetime.
     * No whole-page bitmap or default font atlas cache is allocated. */
    const char *sized_text_font_path;
    /* Trusted Host focus observer, called inside execute. A service provider
     * never receives these native objects. NULL leaves native polling intact. */
    void (*text_input_focus)(void *context, void *textarea, bool focused);
    void *text_input_context;
    /* Optional platform font resolver (e.g. browser system fonts). Returned
     * fonts are borrowed and must remain alive until adapter deinitialization. */
    const void *(*sized_text_font)(void *context, uint16_t pixels);
    void *sized_text_font_context;
    /* Optional executor for the final Canvas swap. WOULD_BLOCK leaves the
     * current frame installed and lets the Guest retry its submission. */
    pxa_lvgl_ui_execute_fn execute_canvas;
    /* The Canvas executor requests a compositor refresh after alpha updates.
     * Repeated alpha Canvas draws can leave the base display clean. */
    bool alpha_canvas_compositor_refresh;
    /* Optional synchronous glyph executor for Hosts whose regular executor
     * schedules presentation. NULL uses execute. */
    pxa_lvgl_ui_execute_fn execute_font_glyph;
} pxa_lvgl_ui_config_t;

typedef struct pxa_lvgl_ui pxa_lvgl_ui_t;

typedef struct {
    const uint16_t *pixels;
    const uint8_t *alpha;
    uint32_t pixel_stride_bytes;
    uint32_t alpha_stride_bytes;
    int32_t x;
    int32_t y;
    uint16_t width;
    uint16_t height;
    uint64_t revision;
} pxa_lvgl_ui_alpha_plane_t;

void pxa_lvgl_ui_theme_init(pxa_lvgl_ui_theme_t *theme);
/* Built-in Font Awesome symbols at the nearest raster size for 18 dp.
 * Borrowed, immutable, allocation-free; never delete the returned font.
 * Graphics use density only, independently of accessibility text scaling. */
const void *pxa_lvgl_ui_icon_font(uint32_t density_q16);

size_t pxa_lvgl_ui_workspace_size(void);
pxa_status_t pxa_lvgl_ui_init(void *workspace, size_t workspace_size,
                                 const pxa_lvgl_ui_config_t *config,
                                 pxa_lvgl_ui_t **output,
                                 pxa_ui_backend_t *backend);
pxa_status_t pxa_lvgl_ui_set_theme(
    pxa_lvgl_ui_t *ui, const pxa_lvgl_ui_theme_t *theme);
/* Full-width opaque shell coverage from the top of the active display.
 * Call under the LVGL lock. The shell also invalidates rows it uncovers. */
void pxa_lvgl_ui_set_canvas_covered_top(pxa_lvgl_ui_t *ui, int32_t height);
void pxa_lvgl_ui_reset(pxa_lvgl_ui_t *ui);
void pxa_lvgl_ui_deinit(pxa_lvgl_ui_t *ui);
bool pxa_lvgl_ui_alpha_plane(const pxa_lvgl_ui_t *ui,
                              pxa_lvgl_ui_alpha_plane_t *output);
typedef struct {
    size_t current_bytes, peak_bytes;
    uint64_t builds, reuses, allocation_fallbacks;
    uint64_t indexed_draws, streaming_draws, candidate_commands, skipped_commands;
} pxa_lvgl_ui_canvas_index_stats_t;

/* Host diagnostics sampled on the UI executor. Cumulative since init.
 * Candidate and skipped counts cover the vertical-band filter only. */
pxa_status_t pxa_lvgl_ui_canvas_index_stats(pxa_lvgl_ui_t *ui,
    pxa_lvgl_ui_canvas_index_stats_t *output);
/* Valid only while event_callback is running. Pointer events preserve the
 * LVGL input sample time instead of replacing it at the Host boundary. */
uint64_t pxa_lvgl_ui_event_timestamp_us(const pxa_lvgl_ui_t *ui);
/* Trusted text-input bridge: configured UTF-8 byte budget for a native editor. */
uint32_t pxa_lvgl_ui_text_input_max_bytes(const pxa_lvgl_ui_t *ui, const void *textarea);

/* Trusted Host diagnostics, not a Guest service. Runs through execute to read
 * the committed tree and resolved Surface-pixel geometry. Uses the caller's
 * buffer without a retained inspection cache; (NULL, 0) queries the required
 * byte count excluding the final NUL. Standard layout resolution still runs.
 * Password values are redacted. Strings are bounded and mark truncation; more
 * than 4096 nodes or 1 MiB of JSON fails explicitly. Rectangular clipping does not prove that a
 * node is unobscured by other windows or physical display masks. */
pxa_status_t pxa_lvgl_ui_inspect_json(pxa_lvgl_ui_t *ui, char *output,
    size_t capacity, size_t *size);

#ifdef __cplusplus
}
#endif

#endif

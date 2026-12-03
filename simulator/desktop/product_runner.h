#ifndef PXSYS_PRODUCT_RUNNER_H
#define PXSYS_PRODUCT_RUNNER_H

#include <stdint.h>
#include <stdbool.h>

#include "lvgl.h"
#include "pxa/window.h"
#include "pxa/bluetooth.h"
#include "pxa/lvgl/pxa_lvgl_dialog_style.h"
#include "pxsys/display.h"
#include "pxsys/theme.h"
#include "pxsys/locale.h"

typedef void (*pxsys_product_simulator_pump_fn)(void *context);
typedef void (*pxsys_product_simulator_window_fn)(
    void *context, const pxa_window_configuration_t *configuration);
typedef void (*pxsys_product_simulator_control_bind_fn)(
    void *context, void (*set_focus)(void *runner, bool focused),
    void (*request_exit)(void *runner), void *runner);

/* Queue Back for a live, focused runner supplied by control_bind. The Guest
 * decides whether to consume it or close; delivery happens on the next turn. */
bool pxsys_product_simulator_request_back(void *runner);

/* Main/LVGL thread only. True means the focused Guest captures volume keys;
 * false leaves the key to the system volume control. key is PXA_UI_KEY_*. */
bool pxsys_product_simulator_volume_key(void *runner, uint32_t key);
int pxsys_product_simulator_inspect_ui(void *runner, char *output,
    size_t capacity, size_t *size);
int pxsys_product_simulator_runtime_info(void *runner, char *output,
    size_t capacity, size_t *size);

/* Deliver the standard System configuration-changed notification to the live
 * Guest. The event owns its payload; no locale cache or allocation is added. */
bool pxsys_product_simulator_update_locale(void *runner,
    const pxsys_locale_snapshot_t *locale);

/* Runs a package against an already-initialized LVGL display. The call returns
 * when the package exits, leaving the caller's display and input devices live.
 * The Guest UI is parented to the supplied application surface. */
int pxsys_product_simulator_run_embedded(const char *package_path,
                                         const char *publisher_key,
                                         const char *state_root,
                                         const char *locale,
                                         uint32_t width, uint32_t height,
                                         lv_display_t *display, lv_obj_t *parent,
                                         pxsys_product_simulator_pump_fn pump,
                                         void *pump_context,
                                         pxsys_product_simulator_window_fn window_changed,
                                         void *window_context,
                                         pxsys_product_simulator_control_bind_fn control_bind,
                                         const pxsys_display_profile_t *host_display,
                                         const pxsys_insets_t *host_bar_insets,
                                         const pxsys_theme_snapshot_t *host_theme,
                                         const pxa_lvgl_dialog_fonts_t *dialog_fonts,
                                         const char *ime_package,
                                         const pxa_bluetooth_backend_t *bluetooth);
bool pxsys_product_simulator_update_input_method(void *runner, const char *directory);

#endif

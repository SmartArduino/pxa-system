#ifndef PXSYS_DESKTOP_SIMULATOR_RUNTIME_H
#define PXSYS_DESKTOP_SIMULATOR_RUNTIME_H

#include "pxa/bluetooth.h"
#include "pxa/lvgl/pxa_lvgl_dialog_style.h"
#include "pxsys/lvgl_renderer.h"
#include "pxsys/pxa_runtime.h"
#include "pxsys/standard_system.h"

typedef struct pxsys_desktop_runtime pxsys_desktop_runtime_t;

typedef struct {
    const pxa_bluetooth_backend_t* bluetooth;
    uint8_t permission_allowed;
    uint32_t storage_bytes;
    const char *installed_packages_root;
    const char *publisher_key;
    const char *state_root;
    uint8_t navigation_gestures;
    uint8_t navigation_bar_enabled;
    void *pump_context;
    void (*pump)(void *context);
    pxa_lvgl_dialog_fonts_t dialog_fonts;
} pxsys_desktop_runtime_fixture_t;

pxsys_status_t pxsys_desktop_runtime_create(
    pxsys_standard_system_t* system, pxsys_lvgl_renderer_t* renderer,
    const pxsys_desktop_runtime_fixture_t* fixture,
    pxsys_allocator_t allocator, pxsys_desktop_runtime_t** output);
pxsys_status_t pxsys_desktop_runtime_provider(
    pxsys_desktop_runtime_t* runtime, pxsys_runtime_provider_t* output);
void pxsys_desktop_runtime_update_input_method(pxsys_desktop_runtime_t *runtime, const char *directory);
/* True when an activation or shutdown advanced and needs a new shell frame. */
bool pxsys_desktop_runtime_poll(pxsys_desktop_runtime_t* runtime);
/* Sticky failure state for command-driven --launch runs. */
bool pxsys_desktop_runtime_product_failed(const pxsys_desktop_runtime_t* runtime);
void pxsys_desktop_runtime_request_exit(pxsys_desktop_runtime_t* runtime);
bool pxsys_desktop_runtime_volume_key(pxsys_desktop_runtime_t* runtime, uint32_t key);
int pxsys_desktop_runtime_inspect_ui(void *runtime, char *output,
    size_t capacity, size_t *size);
int pxsys_desktop_runtime_runtime_info(void *runtime, char *output,
    size_t capacity, size_t *size);
pxsys_status_t pxsys_desktop_runtime_destroy(pxsys_desktop_runtime_t* runtime);

#endif

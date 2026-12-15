#include "ui/ui_internal.h"
#include "core/request_internal.h"
#include "common/checked_math.h"
#include "common/bytes_internal.h"

#include <limits.h>
#include <string.h>

#include "pxa/wire.h"

static int service_valid(const pxa_ui_service_t *service);

static void encode_theme(uint8_t payload[PXA_UI_THEME_WIRE_BYTES],
                         const pxa_ui_theme_snapshot_t *theme) {
    pxa_write_u32(payload, theme->generation);
    payload[4] = theme->color_scheme;
    memset(payload + 5, 0, 3);
    for (size_t index = 0; index < PXA_UI_THEME_COLOR_COUNT; ++index)
        pxa_write_u32(payload + 8u + 4u * index, theme->rgba[index]);
    for (size_t index = 0; index < PXA_UI_THEME_FONT_COUNT; ++index)
        pxa_write_u16(payload + 48u + 2u * index, theme->typography_px[index]);
}

pxa_status_t pxa_ui_get_theme(const pxa_ui_service_t *service,
                              pxa_ui_theme_snapshot_t *output) {
    if (!service_valid(service) || output == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    *output = service->theme;
    return PXA_STATUS_OK;
}

pxa_status_t pxa_ui_update_theme(pxa_ui_service_t *service,
                                 const pxa_ui_theme_snapshot_t *theme) {
    pxa_ui_entry_t *entry;
    uint8_t payload[PXA_UI_THEME_WIRE_BYTES];
    if (!service_valid(service) || theme == NULL || theme->generation == 0u ||
        theme->color_scheme > PXA_UI_COLOR_SCHEME_DARK)
        return PXA_STATUS_INVALID_ARGUMENT;
    for (size_t index = 0; index < PXA_UI_THEME_FONT_COUNT; ++index)
        if (theme->typography_px[index] == 0u)
            return PXA_STATUS_INVALID_ARGUMENT;
    service->theme = *theme;
    encode_theme(payload, theme);
    for (entry = service->entries; entry != NULL; entry = entry->next) {
        pxa_status_t status = pxa_event_post_message(
            service->runtime, entry->component, PXA_UI_SERVICE_ID,
            PXA_UI_THEME_CHANGED, 0,
            (pxa_bytes_t){payload, sizeof(payload)}, 1, 0);
        if (status != PXA_STATUS_OK) return status;
    }
    return PXA_STATUS_OK;
}

static int service_valid(const pxa_ui_service_t *service) {
    return service != NULL && service->magic == PXA_UI_MAGIC;
}

static int config_valid(const pxa_ui_config_t *config) {
    return config != NULL && config->struct_size >= sizeof(*config) &&
           config->allocate != NULL && config->release != NULL &&
           config->max_dynamic_bytes > sizeof(pxa_ui_entry_t) &&
           config->max_transaction_bytes != 0 &&
           config->max_transaction_bytes <= config->max_dynamic_bytes &&
           config->max_canvas_bytes != 0 &&
           config->max_canvas_bytes <= config->max_dynamic_bytes &&
           config->density_q16 != 0 && config->font_scale_q16 != 0 &&
           config->color_scheme <= PXA_UI_COLOR_SCHEME_DARK;
}

size_t pxa_ui_service_workspace_size(void) {
    return sizeof(pxa_ui_service_t) + PXA_INTERNAL_WORKSPACE_ALIGNMENT - 1u;
}

pxa_status_t pxa_ui_service_init(void *workspace, size_t workspace_size,
                                    pxa_runtime_t *runtime,
                                    const pxa_ui_config_t *config,
                                    pxa_ui_service_t **output) {
    uintptr_t address;
    uintptr_t aligned;
    pxa_ui_service_t *service;
    if (output == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    *output = NULL;
    if (workspace == NULL || runtime == NULL || !config_valid(config) ||
        workspace_size < pxa_ui_service_workspace_size())
        return PXA_STATUS_INVALID_ARGUMENT;
    address = (uintptr_t)workspace;
    aligned = pxa_internal_align_pointer(
        address, PXA_INTERNAL_WORKSPACE_ALIGNMENT);
    if (aligned == UINTPTR_MAX || aligned - address > workspace_size ||
        sizeof(*service) > workspace_size - (size_t)(aligned - address))
        return PXA_STATUS_INVALID_ARGUMENT;
    service = (pxa_ui_service_t *)aligned;
    memset(service, 0, sizeof(*service));
    service->runtime = runtime;
    service->config = *config;
    service->theme.generation = 1u;
    service->theme.color_scheme = config->color_scheme;
    {
        static const uint32_t colors[PXA_UI_THEME_COLOR_COUNT] = {
            UINT32_C(0x0b1018ff), UINT32_C(0x17212cff),
            UINT32_C(0x23a7d9ff), UINT32_C(0xffffffff),
            UINT32_C(0xf1f5f9ff), UINT32_C(0x91a4b7ff),
            UINT32_C(0x34475aff), UINT32_C(0x34c785ff),
            UINT32_C(0xf5bd4fff), UINT32_C(0xef5d67ff)
        };
        static const uint16_t sizes[PXA_UI_THEME_FONT_COUNT] = {
            12u, 14u, 16u, 20u, 24u, 28u
        };
        memcpy(service->theme.rgba, colors, sizeof(colors));
        memcpy(service->theme.typography_px, sizes, sizeof(sizes));
    }
    service->magic = PXA_UI_MAGIC;
    *output = service;
    return PXA_STATUS_OK;
}

static void clear_entry(pxa_ui_service_t *service,
                        pxa_ui_entry_t *entry) {
    pxa_ui_surface_t *surface;
    pxa_ui_surface_t *next;
    for (surface = entry->surfaces; surface != NULL; surface = next) {
        next = surface->next;
        if (surface == &entry->primary) continue;
        if (entry->backend.surface_close != NULL)
            entry->backend.surface_close(entry->backend.context, surface->id);
        pxa_ui_free(service, surface);
    }
    entry->primary.next = NULL;
    entry->surfaces = &entry->primary;
    entry->surface_count = 1;
    if (entry->backend.reset != NULL)
        entry->backend.reset(entry->backend.context);
    pxa_ui_transaction_reset(service, &entry->transaction);
    pxa_ui_canvas_clear(service, entry);
    pxa_ui_registry_clear(service, entry);
}

void pxa_ui_service_deinit(pxa_ui_service_t *service) {
    pxa_ui_entry_t *entry;
    pxa_ui_entry_t *next;
    if (!service_valid(service)) return;
    for (entry = service->entries; entry != NULL; entry = next) {
        next = entry->next;
        clear_entry(service, entry);
        pxa_ui_free(service, entry);
    }
    service->entries = NULL;
    service->magic = 0;
}

static pxa_status_t begin_transaction(pxa_ui_service_t *service,
                                      pxa_ui_entry_t *entry,
                                      const pxa_message_view_t *message) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    uint32_t surface;
    uint32_t id;
    uint32_t generation;
    uint32_t target;
    uint8_t kind;
    uint8_t flags;
    pxa_ui_surface_t *surface_state;
    (void)service;
    if (message->request_token != 0 || message->payload.size != 20 ||
        message->payload.data[18] != 0 || message->payload.data[19] != 0 ||
        transaction->active)
        return PXA_STATUS_BAD_STATE;
    surface = pxa_read_u32(message->payload.data);
    id = pxa_read_u32(message->payload.data + 4);
    generation = pxa_read_u32(message->payload.data + 8);
    target = pxa_read_u32(message->payload.data + 12);
    kind = message->payload.data[16];
    flags = message->payload.data[17];
    surface_state = pxa_ui_find_surface(entry, surface);
    if (surface_state == NULL || id == 0 || generation == 0 ||
        generation <= surface_state->generation ||
        kind < PXA_UI_PATCH || kind > PXA_UI_REPLACE_SURFACE ||
        flags != PXA_UI_PRESERVE_ON_FAILURE ||
        (kind == PXA_UI_REPLACE_SUBTREE && target == 0) ||
        (kind != PXA_UI_REPLACE_SUBTREE && target != 0))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (kind == PXA_UI_PATCH && entry->node_count == 0)
        return PXA_STATUS_BAD_STATE;
    if (kind == PXA_UI_REPLACE_SUBTREE &&
        pxa_ui_registry_find(entry, surface, target) == NULL)
        return PXA_STATUS_NOT_FOUND;
    /* Binding and transaction reset leave all inactive fields clear. */
    transaction->id = id;
    transaction->surface = surface;
    transaction->node = target;
    transaction->generation = generation;
    transaction->kind = kind;
    transaction->flags = flags;
    transaction->active = 1;
    return PXA_STATUS_OK;
}

static pxa_status_t write_transaction(pxa_ui_service_t *service,
                                      pxa_ui_entry_t *entry,
                                      const pxa_message_view_t *message) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    size_t fragment;
    size_t required;
    uint8_t *buffer;
    if (message->request_token != 0 || message->payload.size <= 4 ||
        !transaction->active || transaction->edits != NULL ||
        pxa_read_u32(message->payload.data) != transaction->id)
        return PXA_STATUS_BAD_STATE;
    fragment = message->payload.size - 4u;
    if (fragment > SIZE_MAX - transaction->size)
        return PXA_STATUS_RESOURCE_LIMIT;
    required = transaction->size + fragment;
    if (required > service->config.max_transaction_bytes)
        return PXA_STATUS_RESOURCE_LIMIT;
    if (required <= sizeof(transaction->inline_bytes)) {
        buffer = transaction->inline_bytes;
    } else {
        buffer = transaction->bytes;
        if (required > transaction->capacity) {
            int spill = buffer == NULL;
            buffer = pxa_ui_grow(service, buffer, spill ? 0 : transaction->size,
                                 &transaction->capacity, required,
                                 service->config.max_transaction_bytes);
            if (buffer == NULL) return PXA_STATUS_RESOURCE_LIMIT;
            if (spill && transaction->size != 0)
                memcpy(buffer, transaction->inline_bytes, transaction->size);
            transaction->bytes = buffer;
        }
    }
    memcpy(buffer + transaction->size, message->payload.data + 4, fragment);
    transaction->size = required;
    return PXA_STATUS_OK;
}

static pxa_status_t finish_transaction(pxa_ui_service_t *service,
                                       pxa_ui_entry_t *entry,
                                       const pxa_message_view_t *message,
                                       int commit) {
    pxa_status_t status;
    if (message->request_token != 0 || message->payload.size != 4 ||
        !entry->transaction.active || entry->transaction.edits != NULL ||
        pxa_read_u32(message->payload.data) != entry->transaction.id)
        return PXA_STATUS_BAD_STATE;
    status = commit ? pxa_ui_transaction_commit(service, entry)
                    : PXA_STATUS_OK;
    pxa_ui_transaction_reset(service, &entry->transaction);
    return status;
}

static pxa_status_t ui_control(void *context, pxa_runtime_t *runtime,
                               pxa_component_t component,
                               const pxa_message_view_t *message) {
    pxa_ui_service_t *service = (pxa_ui_service_t *)context;
    pxa_ui_entry_t *entry = pxa_ui_find_entry(service, component);
    (void)runtime;
    if (entry == NULL) return PXA_STATUS_DENIED;
    switch (message->opcode) {
        case PXA_UI_TX_BEGIN:
            return begin_transaction(service, entry, message);
        case PXA_UI_TX_WRITE:
            return write_transaction(service, entry, message);
        case PXA_UI_TX_COMMIT:
            return finish_transaction(service, entry, message, 1);
        case PXA_UI_TX_CANCEL:
            return finish_transaction(service, entry, message, 0);
        case PXA_UI_CANVAS_BEGIN:
            return pxa_ui_canvas_begin_frame(service, entry, message);
        case PXA_UI_CANVAS_WRITE:
            return pxa_ui_canvas_write_frame(service, entry, message);
        case PXA_UI_CANVAS_PRESENT:
            return pxa_ui_canvas_present_frame(service, entry, message);
        case PXA_UI_CANVAS_STREAM_OPEN:
            return pxa_ui_canvas_open_stream(service, entry, message);
        case PXA_UI_SURFACE_OPEN:
            return pxa_ui_surface_open(service, entry, message);
        case PXA_UI_SURFACE_CLOSE:
            return pxa_ui_surface_close(service, entry, message);
        case PXA_UI_TEXT_INPUT_FOCUS: {
            const uint8_t *data = message->payload.data;
            const pxa_ui_node_t *node;
            if (message->request_token != 0 || message->payload.size != 12 ||
                data[8] > 1 || data[9] || data[10] || data[11])
                return PXA_STATUS_INVALID_ARGUMENT;
            if (!(service->config.features & PXA_UI_FEATURE_TEXT_INPUT_CONTROL) ||
                entry->backend.text_input_focus == NULL)
                return PXA_STATUS_UNSUPPORTED;
            node = pxa_ui_registry_find_const(entry, pxa_read_u32(data),
                                               pxa_read_u32(data + 4));
            if (node == NULL) return PXA_STATUS_NOT_FOUND;
            if (node->type != PXA_UI_NODE_CONTROL ||
                node->subtype != PXA_UI_CONTROL_TEXT_INPUT)
                return PXA_STATUS_INVALID_ARGUMENT;
            return entry->backend.text_input_focus(entry->backend.context,
                                                    node->backend_handle,
                                                    data[8] != 0);
        }
        case PXA_UI_FONT_GLYPH: {
            const uint8_t *data = message->payload.data;
            uint32_t codepoint;
            uint16_t pixels;
            pxa_ui_font_glyph_t glyph = {0};
            pxa_status_t status;
            uint8_t *out;
            size_t bytes = 0;
            if (!message->request_token || message->payload.size != 8)
                return PXA_STATUS_INVALID_ARGUMENT;
            codepoint = pxa_read_u32(data); pixels = pxa_read_u16(data + 4);
            if (codepoint > 0x10ffff || (codepoint >= 0xd800 && codepoint <= 0xdfff) ||
                pixels < 8 || pixels > 48 || pxa_read_u16(data + 6))
                return PXA_STATUS_INVALID_ARGUMENT;
            if (!(service->config.features & PXA_UI_FEATURE_FONT_GLYPH) || !entry->backend.font_glyph)
                return PXA_STATUS_UNSUPPORTED;
            status = pxa_request_begin_reserved(runtime, component, message->request_token,
                PXA_UI_SERVICE_ID, PXA_UI_FONT_GLYPH, 0, 16 + PXA_UI_FONT_GLYPH_MAX_BYTES);
            if (status != PXA_STATUS_OK) return status;
            status = pxa_request_commit(runtime, component, message->request_token);
            if (status != PXA_STATUS_OK) return status;
            /* Render directly into the reserved reply when its blocks are adjacent. */
            out = pxa_request_borrow_completion(runtime, component, message->request_token,
                                                16 + PXA_UI_FONT_GLYPH_MAX_BYTES);
            const int borrowed = out != NULL;
            if (!borrowed) out = pxa_ui_alloc(service, 16 + PXA_UI_FONT_GLYPH_MAX_BYTES);
            if (!out) return pxa_request_complete(runtime, component, message->request_token,
                PXA_STATUS_RESOURCE_LIMIT, NULL, 0);
            status = entry->backend.font_glyph(entry->backend.context, codepoint, pixels,
                &glyph, out + 16, PXA_UI_FONT_GLYPH_MAX_BYTES);
            if (!pxa_status_is_known(status)) status = PXA_STATUS_IO_ERROR;
            if (status == PXA_STATUS_OK) {
                bytes = (size_t)glyph.width * glyph.height;
                if (!glyph.line_height || glyph.line_height > 128 || glyph.baseline > glyph.line_height ||
                    glyph.advance > 128 || glyph.width > 64 || glyph.height > 64 ||
                    bytes > PXA_UI_FONT_GLYPH_MAX_BYTES || glyph.offset_x < -128 || glyph.offset_x > 128 ||
                    glyph.offset_y < -128 || glyph.offset_y > 128 || (glyph.flags & ~1u))
                    status = PXA_STATUS_PROTOCOL_ERROR;
            }
            if (status == PXA_STATUS_OK) {
                pxa_write_u16(out, glyph.line_height); pxa_write_u16(out + 2, glyph.baseline);
                pxa_write_u16(out + 4, glyph.advance); pxa_write_u16(out + 6, glyph.width);
                pxa_write_u16(out + 8, glyph.height); pxa_write_u16(out + 10, (uint16_t)glyph.offset_x);
                pxa_write_u16(out + 12, (uint16_t)glyph.offset_y); pxa_write_u16(out + 14, glyph.flags);
            }
            pxa_status_t completed = pxa_request_complete(runtime, component, message->request_token,
                status, status == PXA_STATUS_OK ? out : NULL, status == PXA_STATUS_OK ? 16 + bytes : 0);
            if (!borrowed) pxa_ui_free(service, out);
            return completed;
        }
        case PXA_UI_THEME_GET: {
            uint8_t payload[PXA_UI_THEME_WIRE_BYTES];
            pxa_status_t status;
            if (message->request_token == 0 || message->payload.size != 0)
                return PXA_STATUS_INVALID_ARGUMENT;
            encode_theme(payload, &service->theme);
            status = pxa_request_begin_reserved(
                runtime, component, message->request_token, PXA_UI_SERVICE_ID,
                PXA_UI_THEME_GET, 0, sizeof(payload));
            if (status != PXA_STATUS_OK) return status;
            status = pxa_request_commit(runtime, component,
                                        message->request_token);
            if (status != PXA_STATUS_OK) return status;
            return pxa_request_complete(runtime, component, message->request_token,
                                        PXA_STATUS_OK, payload, sizeof(payload));
        }
        default:
            return PXA_STATUS_UNSUPPORTED;
    }
}

static void component_stopped(void *context, pxa_runtime_t *runtime,
                              pxa_component_t component) {
    (void)runtime;
    (void)pxa_ui_unbind((pxa_ui_service_t *)context, component);
}

pxa_status_t pxa_ui_service_register(pxa_ui_service_t *service) {
    pxa_service_ops_t operations;
    pxa_status_t status;
    if (!service_valid(service)) return PXA_STATUS_INVALID_ARGUMENT;
    if (service->registered) return PXA_STATUS_BAD_STATE;
    memset(&operations, 0, sizeof(operations));
    operations.struct_size = sizeof(operations);
    operations.service_id = PXA_UI_SERVICE_ID;
    operations.major = PXA_UI_SERVICE_MAJOR;
    operations.minor = PXA_UI_SERVICE_MINOR;
    operations.features = service->config.features;
    operations.context = service;
    operations.control = ui_control;
    operations.component_stopped = component_stopped;
    status = pxa_service_register(service->runtime, &operations);
    if (status == PXA_STATUS_OK) service->registered = 1;
    return status;
}

pxa_status_t pxa_ui_bind(pxa_ui_service_t *service,
                            pxa_component_t component,
                            const pxa_ui_backend_t *backend) {
    pxa_ui_entry_t *entry;
    pxa_status_t status;
    if (!service_valid(service) || component == PXA_COMPONENT_INVALID ||
        backend == NULL ||
        backend->struct_size < offsetof(pxa_ui_backend_t, text_input_focus) ||
        backend->begin == NULL || backend->apply == NULL ||
        backend->commit == NULL || backend->cancel == NULL ||
        ((service->config.features & PXA_UI_FEATURE_CANVAS) != 0 &&
         backend->present_canvas == NULL))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (pxa_ui_find_entry(service, component) != NULL)
        return PXA_STATUS_BAD_STATE;
    entry = (pxa_ui_entry_t *)pxa_ui_alloc(service, sizeof(*entry));
    if (entry == NULL) return PXA_STATUS_RESOURCE_LIMIT;
    memset(entry, 0, sizeof(*entry));
    entry->component = component;
    /* Accept the pre-0.7 backend prefix; the new hook remains null. */
    memcpy(&entry->backend, backend, offsetof(pxa_ui_backend_t, text_input_focus));
    if (backend->struct_size >= offsetof(pxa_ui_backend_t, font_glyph))
        entry->backend.text_input_focus = backend->text_input_focus;
    if (backend->struct_size >= sizeof(*backend))
        entry->backend.font_glyph = backend->font_glyph;
    entry->primary.id = PXA_UI_PRIMARY_SURFACE;
    entry->primary.occupied = 1;
    entry->primary.environment.surface = PXA_UI_PRIMARY_SURFACE;
    entry->primary.environment.width = service->config.primary_width;
    entry->primary.environment.height = service->config.primary_height;
    entry->primary.environment.density_q16 = service->config.density_q16;
    entry->primary.environment.font_scale_q16 = service->config.font_scale_q16;
    entry->primary.environment.features = service->config.features;
    entry->primary.environment.recommended_write_bytes = 1024;
    entry->primary.environment.color_scheme = service->config.color_scheme;
    for (uint8_t index = 0; index < 4; ++index)
        entry->primary.environment.safe_insets[index] =
            service->config.safe_insets[index];
    entry->primary.environment.display_shape = service->config.display_shape;
    for (uint8_t index = 0; index < 4; ++index)
        entry->primary.environment.corner_radii[index] =
            service->config.corner_radii[index];
    for (uint8_t index = 0; index < 4; ++index)
        entry->primary.environment.system_bar_insets[index] =
            service->config.system_bar_insets[index];
    for (uint8_t index = 0; index < 4; ++index)
        entry->primary.environment.system_gesture_insets[index] =
            service->config.system_gesture_insets[index];
    entry->surfaces = &entry->primary;
    entry->next_surface = PXA_UI_PRIMARY_SURFACE;
    entry->surface_count = 1;
    status = pxa_ui_registry_init(service, entry);
    if (status != PXA_STATUS_OK) {
        pxa_ui_free(service, entry);
        return status;
    }
    entry->next = service->entries;
    service->entries = entry;
    return PXA_STATUS_OK;
}

pxa_status_t pxa_ui_unbind(pxa_ui_service_t *service,
                              pxa_component_t component) {
    pxa_ui_entry_t **cursor;
    pxa_ui_entry_t *entry;
    if (!service_valid(service)) return PXA_STATUS_INVALID_ARGUMENT;
    for (cursor = &service->entries; *cursor != NULL;
         cursor = &(*cursor)->next) {
        if ((*cursor)->component != component) continue;
        entry = *cursor;
        *cursor = entry->next;
        clear_entry(service, entry);
        pxa_ui_free(service, entry);
        return PXA_STATUS_OK;
    }
    return PXA_STATUS_NOT_FOUND;
}

pxa_status_t pxa_ui_find_node(const pxa_ui_service_t *service,
                                 pxa_component_t component, uint32_t surface,
                                 uint32_t node,
                                 pxa_ui_node_snapshot_t *output) {
    const pxa_ui_entry_t *entry;
    const pxa_ui_node_t *value;
    if (!service_valid(service) || output == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    entry = pxa_ui_find_entry_const(service, component);
    value = pxa_ui_registry_find_const(entry, surface, node);
    if (value == NULL) return PXA_STATUS_NOT_FOUND;
    memset(output, 0, sizeof(*output));
    output->id = value->id;
    output->surface = value->surface;
    output->parent = value->parent;
    output->event_mask = value->event_mask;
    output->type = value->type;
    output->subtype = value->subtype;
    output->backend_handle = value->backend_handle;
    return PXA_STATUS_OK;
}

pxa_status_t pxa_ui_memory_snapshot(
    const pxa_ui_service_t *service, pxa_component_t component,
    pxa_ui_memory_snapshot_t *output) {
    const pxa_ui_entry_t *entry;
    const pxa_ui_canvas_t *canvas;
    if (!service_valid(service) || output == NULL)
        return PXA_STATUS_INVALID_ARGUMENT;
    entry = pxa_ui_find_entry_const(service, component);
    if (entry == NULL) return PXA_STATUS_NOT_FOUND;
    memset(output, 0, sizeof(*output));
    output->current_bytes = service->current_bytes;
    output->peak_bytes = service->peak_bytes;
    output->transaction_bytes = entry->transaction.capacity;
    output->node_count = entry->node_count;
    output->surface_count = entry->surface_count;
    output->commit_count = entry->commit_count;
    output->last_commit_us = entry->last_commit_us;
    output->max_commit_us = entry->max_commit_us;
    for (canvas = entry->canvases; canvas != NULL; canvas = canvas->next) {
        ++output->canvas_count;
        output->canvas_bytes += canvas->capacity + canvas->spare_capacity;
    }
    return PXA_STATUS_OK;
}

pxa_status_t pxa_ui_set_pressure(pxa_ui_service_t *service,
                                    pxa_component_t component,
                                    pxa_ui_pressure_t pressure) {
    pxa_ui_entry_t *entry;
    pxa_status_t status;
    uint8_t payload[4] = {0, 0, 0, 0};
    if (!service_valid(service) || pressure > PXA_UI_PRESSURE_CRITICAL)
        return PXA_STATUS_INVALID_ARGUMENT;
    entry = pxa_ui_find_entry(service, component);
    if (entry == NULL) return PXA_STATUS_NOT_FOUND;
    if (entry->pressure == pressure) return PXA_STATUS_OK;
    payload[0] = pressure;
    status = pxa_event_post_message(
        service->runtime, component, PXA_UI_SERVICE_ID,
        PXA_UI_RESOURCE_PRESSURE, 0,
        (pxa_bytes_t){payload, sizeof(payload)}, 0,
        (UINT64_C(3) << 48) | component);
    if (status == PXA_STATUS_OK) entry->pressure = pressure;
    return status;
}

pxa_status_t pxa_ui_queue_event(pxa_ui_service_t *service,
                                   pxa_component_t component,
                                   uint32_t surface, uint32_t node,
                                   uint16_t kind, uint16_t flags,
                                   uint64_t timestamp_us,
                                   const void *value, size_t value_size) {
    pxa_ui_entry_t *entry;
    const pxa_ui_node_t *target;
    uint8_t payload[24];
    uint8_t reliable;
    uint64_t key;
    if (!service_valid(service) || kind < PXA_UI_EVENT_ACTION ||
        kind > PXA_UI_EVENT_CONTROLLER_AXES ||
        (value == NULL && value_size != 0) ||
        value_size > PXA_MAX_CONTROL_MESSAGE - PXA_ENVELOPE_SIZE - 24u)
        return PXA_STATUS_INVALID_ARGUMENT;
    if (kind == PXA_UI_EVENT_TEXT) {
        size_t maximum = (service->config.features & PXA_UI_FEATURE_DYNAMIC_TEXT)
                         ? PXA_UI_EVENT_TEXT_MAX_BYTES : PXA_UI_EVENT_TEXT_LEGACY_BYTES;
        if (value_size > maximum ||
            !pxa_utf8_validate(value, value_size,
                PXA_UTF8_REJECT_C0 | PXA_UTF8_ALLOW_TEXT_WHITESPACE))
            return PXA_STATUS_INVALID_ARGUMENT;
    }
    if (kind == PXA_UI_EVENT_CONTROLLER_STATE &&
        ((service->config.features & PXA_UI_FEATURE_CONTROLLER_INPUT) == 0 ||
         value_size != 8 || ((const uint8_t *)value)[1] > 1 ||
         ((const uint8_t *)value)[2] != 0 ||
         ((const uint8_t *)value)[3] != 0 ||
         (pxa_read_u32((const uint8_t *)value + 4) &
          ~PXA_UI_CONTROLLER_BUTTON_MASK) != 0 ||
         (((const uint8_t *)value)[1] == 0 &&
          pxa_read_u32((const uint8_t *)value + 4) != 0)))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (kind == PXA_UI_EVENT_CONTROLLER_AXES) {
        const uint8_t *axes = value;
        if (!(service->config.features & PXA_UI_FEATURE_CONTROLLER_AXES) ||
            value_size != 12 || axes[1] > 3 || axes[2] || axes[3] ||
            (!(axes[1] & 1) && pxa_read_u32(axes + 4)) ||
            (!(axes[1] & 2) && pxa_read_u32(axes + 8)))
            return PXA_STATUS_INVALID_ARGUMENT;
        flags = PXA_UI_EVENT_FLAG_COALESCIBLE;
    }
    entry = pxa_ui_find_entry(service, component);
    target = pxa_ui_registry_find_const(entry, surface, node);
    if (target == NULL || (target->event_mask & (UINT64_C(1) << (kind - 1u))) == 0)
        return PXA_STATUS_DENIED;
    /* A full digital state still carries press/release edges. Coalescing a
     * release over its pending press loses the action during a busy frame.
     * Normalize here so every Host, including older adapters, preserves it. */
    if (kind == PXA_UI_EVENT_CONTROLLER_STATE)
        flags = (uint16_t)((flags | PXA_UI_EVENT_FLAG_RELIABLE) &
                          ~PXA_UI_EVENT_FLAG_COALESCIBLE);
    pxa_write_u32(payload, surface);
    pxa_write_u32(payload + 4, node);
    {
        const pxa_ui_surface_t *surface_state =
            pxa_ui_find_surface_const(entry, surface);
        if (surface_state == NULL) return PXA_STATUS_NOT_FOUND;
        pxa_write_u32(payload + 8, surface_state->generation);
    }
    pxa_write_u16(payload + 12, kind);
    pxa_write_u16(payload + 14, flags);
    pxa_write_u64(payload + 16, timestamp_us);
    reliable = (flags & PXA_UI_EVENT_FLAG_RELIABLE) != 0;
    key = reliable ? 0 : ((uint64_t)kind << 48) | node;
    /* Coalescible events keep one pending instance per source. Pointer events
     * must key on the pointer id too, otherwise one finger's move overwrites
     * another finger's move aimed at the same node. */
    if (!reliable && (kind == PXA_UI_EVENT_POINTER || kind == PXA_UI_EVENT_CONTROLLER_AXES))
        key |= (uint64_t)((const uint8_t *)value)[0] << 32;
    /* Copy directly into the existing bounded Core event pool. Avoid one
     * temporary heap allocation and a second value copy for every input. */
    const pxa_bytes_t parts[] = {
        {payload, sizeof(payload)}, {value, value_size}
    };
    return pxa_event_post_messagev(
        service->runtime, component, PXA_UI_SERVICE_ID, PXA_UI_EVENT, 0,
        parts, 2, reliable, key);
}

static uint64_t supported_events(const pxa_ui_service_t *service) {
    uint64_t mask = (UINT64_C(1) << PXA_UI_EVENT_CONTROLLER_AXES) - 1u;
    if (!(service->config.features & PXA_UI_FEATURE_CONTROLLER_AXES))
        mask &= ~PXA_UI_EVENT_MASK_CONTROLLER_AXES;
    if (!(service->config.features & PXA_UI_FEATURE_CONTROLLER_INPUT))
        mask &= ~PXA_UI_EVENT_MASK_CONTROLLER_STATE;
    return mask;
}

static uint64_t event_bit(uint16_t kind) {
    return kind >= PXA_UI_EVENT_ACTION && kind <= PXA_UI_EVENT_CONTROLLER_AXES
               ? UINT64_C(1) << (kind - 1u) : 0;
}

uint64_t pxa_ui_subscribed_events(const pxa_ui_service_t *service,
                                  pxa_component_t component,
                                  uint32_t surface, uint32_t node) {
    if (!service_valid(service)) return 0;
    const pxa_ui_entry_t *entry = pxa_ui_find_entry_const(service, component);
    const pxa_ui_node_t *target = pxa_ui_registry_find_const(entry, surface, node);
    return target ? target->event_mask & supported_events(service) : 0;
}

bool pxa_ui_accepts_event(pxa_ui_service_t *service,
                          pxa_component_t component,
                          uint32_t surface, uint32_t node,
                          uint16_t kind) {
    const uint64_t bit = event_bit(kind);
    return bit && (pxa_ui_subscribed_events(service, component, surface, node) & bit);
}

uint32_t pxa_ui_event_target_generation(pxa_ui_service_t *service,
    pxa_component_t component, uint32_t surface, uint32_t node, uint16_t kind) {
    if (!service_valid(service)) return 0;
    const uint64_t bit = event_bit(kind) & supported_events(service);
    if (!bit) return 0;
    const pxa_ui_entry_t *entry = pxa_ui_find_entry_const(service, component);
    const pxa_ui_node_t *target = pxa_ui_registry_find_const(entry, surface, node);
    if (!target || !(target->event_mask & bit)) return 0;
    const pxa_ui_surface_t *state = pxa_ui_find_surface_const(entry, surface);
    return state ? state->generation : 0;
}

uint32_t pxa_ui_event_root(pxa_ui_service_t *service,
    pxa_component_t component, uint32_t surface, uint16_t kind) {
    if (!service_valid(service)) return 0;
    const uint64_t bit = event_bit(kind) & supported_events(service);
    if (!bit) return 0;
    const pxa_ui_entry_t *entry = pxa_ui_find_entry_const(service, component);
    if (!entry) return 0;
    uint32_t result = 0;
    for (const pxa_ui_node_chunk_t *chunk = entry->chunks; chunk; chunk = chunk->next) {
        for (size_t i = 0; i < PXA_UI_NODE_CHUNK_COUNT; ++i) {
            const pxa_ui_node_t *node = &chunk->nodes[i];
            if (node->occupied && !node->parent && node->surface == surface &&
                (node->event_mask & bit) && (!result || node->id < result))
                result = node->id;
        }
    }
    return result;
}

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pxa/game_render.h"
#include "pxa/service.h"
#include "core/runtime_internal.h"

typedef struct {
    unsigned creates;
    unsigned uploads;
    unsigned submits;
    unsigned queries;
    unsigned closes;
    uint16_t last_width;
    uint16_t last_height;
    uint64_t clock;
} backend_t;

static uint64_t test_clock(void *context) {
    backend_t *backend = context;
    return backend->clock += 17;
}

static pxa_status_t backend_create(
    void *context, const pxa_game_render_desc_t *desc,
    uint64_t *provider_context, uint32_t *capabilities) {
    backend_t *backend = context;
    assert((desc->width == 800 && desc->height == 480) ||
           (desc->width == 800 && desc->height == 600) ||
           (desc->width == 400 && desc->height == 300));
    assert(desc->buffer_count == 3);
    assert(desc->flags == PXA_GAME_RENDER_FLAG_PREFER_DIRECT_SCANOUT);
    assert(desc->scratch_mode == (backend->creates == 0
               ? PXA_GAME_RENDER_SCRATCH_NONE
               : PXA_GAME_RENDER_SCRATCH_DEPTH16));
    assert(desc->max_draw_bytes == (backend->creates == 0 ? 8192u : 0u));
    ++backend->creates;
    backend->last_width = desc->width;
    backend->last_height = desc->height;
    *provider_context = UINT64_C(0x1234);
    *capabilities = PXA_RASTER_CAP_TEXTURED_QUAD |
                    PXA_RASTER_CAP_SPRITE_BATCH |
                    PXA_RASTER_CAP_TRIANGLE_BATCH;
    return PXA_STATUS_OK;
}

static pxa_status_t backend_upload(void *context, uint64_t provider_context,
                                   const uint8_t *bytes, size_t size) {
    backend_t *backend = context;
    assert(provider_context == UINT64_C(0x1234));
    assert(bytes != NULL && (size == 4 || size == 21));
    ++backend->uploads;
    if (size == 21 && bytes[9] == 2) return PXA_STATUS_RESOURCE_LIMIT;
    return PXA_STATUS_OK;
}

static pxa_status_t backend_submit(void *context, uint64_t provider_context,
                                   const uint8_t *bytes, size_t size) {
    backend_t *backend = context;
    assert(provider_context == UINT64_C(0x1234));
    assert(bytes != NULL && (size == 4 || size == 32));
    ++backend->submits;
    if (size == 32 && pxa_read_u64(bytes + 20) == 10) return PXA_STATUS_WOULD_BLOCK;
    return PXA_STATUS_OK;
}

static pxa_status_t backend_query(void *context, uint64_t provider_context,
                                  pxa_raster_telemetry_t *telemetry) {
    backend_t *backend = context;
    assert(provider_context == UINT64_C(0x1234));
    memset(telemetry, 0, sizeof(*telemetry));
    telemetry->submitted_frames = UINT64_C(0x0123456789abcdef);
    telemetry->draw_list_bytes = 4096;
    telemetry->last_host_raster_us = 321;
    telemetry->rendered_frames = 10;
    telemetry->visible_frames = 9;
    telemetry->last_rejection = (pxa_raster_rejection_t){.frame_id = 51,
        .byte_offset = 27540, .reason = PXA_RASTER_REJECT_DEGENERATE};
    ++backend->queries;
    return PXA_STATUS_OK;
}

static void backend_close(void *context, uint64_t provider_context) {
    backend_t *backend = context;
    assert(provider_context == UINT64_C(0x1234));
    ++backend->closes;
}

static size_t make_create(uint8_t *packet, size_t capacity) {
    uint8_t payload[12] = {
        0x20, 0x03, 0xe0, 0x01, 3,
        PXA_GAME_RENDER_FLAG_PREFER_DIRECT_SCANOUT, 0,
        PXA_GAME_RENDER_SCRATCH_NONE, 0, 0, 0, 0};
    pxa_writer_t writer;
    pxa_write_u32(payload + 8, 8192u);
    pxa_writer_init(&writer, packet, capacity);
    assert(pxa_writer_message(&writer, PXA_GAME_RENDER_SERVICE_ID,
                              PXA_GAME_RENDER_CREATE_CONTEXT, 7, payload,
                              sizeof(payload)) == PXA_STATUS_OK);
    return writer.size;
}

static size_t make_auto_create(uint8_t *packet, size_t capacity,
                               uint8_t requested_scale) {
    uint8_t payload[8] = {0, 0, 0, 0, 3,
                          PXA_GAME_RENDER_FLAG_PREFER_DIRECT_SCANOUT, 0, 0};
    pxa_writer_t writer;
    payload[6] = requested_scale;
    pxa_writer_init(&writer, packet, capacity);
    assert(pxa_writer_message(&writer, PXA_GAME_RENDER_SERVICE_ID,
                              PXA_GAME_RENDER_CREATE_AUTO_CONTEXT, 8, payload,
                              sizeof(payload)) == PXA_STATUS_OK);
    return writer.size;
}

int main(void) {
    pxa_runtime_limits_t limits;
    pxa_runtime_t *runtime = NULL;
    pxa_component_t component = PXA_COMPONENT_INVALID;
    pxa_game_render_config_t config = {0};
    pxa_game_render_service_t *service = NULL;
    backend_t backend = {0};
    void *runtime_workspace;
    void *service_workspace;
    uint8_t packet[64];
    uint8_t event_bytes[64];
    uint8_t io[PXA_GAME_RENDER_TELEMETRY_BYTES] = {0};
    pxa_event_view_t view;
    pxa_message_view_t event;
    pxa_handle_t handle;
    size_t event_size = 0;

    pxa_runtime_limits_init(&limits);
    limits.max_components = 1;
    limits.max_requests = 2;
    limits.max_requests_per_component = 2;
    limits.max_handles = 2;
    limits.max_events = 2;
    limits.mailbox_capacity = 2;
    limits.reliable_event_reserve = 1;
    limits.max_services = 2;
    limits.event_block_size = 64;
    limits.event_block_count = 4;
    runtime_workspace = malloc(pxa_runtime_workspace_size(&limits));
    assert(runtime_workspace != NULL);
    assert(pxa_runtime_init(runtime_workspace,
                            pxa_runtime_workspace_size(&limits), &limits,
                            &runtime) == PXA_STATUS_OK);

    config.struct_size = sizeof(config);
    config.now_us = test_clock;
    config.clock_context = &backend;
    config.max_contexts = 1;
    config.max_contexts_per_component = 1;
    config.min_buffer_count = 2;
    config.max_buffer_count = 3;
    config.auto_target_profile.display_width = 800;
    config.auto_target_profile.display_height = 600;
    config.auto_target_profile.supported_scale_mask =
        PXA_GAME_RENDER_SCALE_MASK_1X | PXA_GAME_RENDER_SCALE_MASK_2X;
    config.auto_target_profile.default_scale = 2;
    config.backend.struct_size = sizeof(config.backend);
    config.backend.context = &backend;
    config.backend.create = backend_create;
    config.backend.upload = backend_upload;
    config.backend.submit = backend_submit;
    config.backend.query = backend_query;
    config.backend.close = backend_close;
    service_workspace = malloc(pxa_game_render_service_workspace_size(&config));
    assert(service_workspace != NULL);
    assert(pxa_game_render_service_init(
               service_workspace,
               pxa_game_render_service_workspace_size(&config), runtime,
               &config, &service) == PXA_STATUS_OK);
    assert(pxa_game_render_service_register(service) == PXA_STATUS_OK);
    assert(pxa_component_create(runtime, 1, &component) == PXA_STATUS_OK);
    assert(pxa_component_begin_start(runtime, component) == PXA_STATUS_OK);
    assert(pxa_component_finish_start(runtime, component, PXA_STATUS_OK) ==
           PXA_STATUS_OK);

    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_control(runtime, component, packet,
                               make_create(packet, sizeof(packet))) ==
           PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);
    assert(pxa_event_peek(runtime, component, &view) == PXA_STATUS_OK);
    assert(pxa_event_read(runtime, view.token, 0, event_bytes,
                          sizeof(event_bytes), &event_size) == PXA_STATUS_OK);
    assert(pxa_message_decode(event_bytes, event_size, PXA_MAX_CONTROL_MESSAGE,
                              &event) == PXA_STATUS_OK);
    assert((int32_t)pxa_read_u32(event.payload.data) == PXA_STATUS_OK);
    handle = pxa_read_u32(event.payload.data + 4);
    assert(pxa_read_u32(event.payload.data + 8) ==
           (PXA_RASTER_CAP_TEXTURED_QUAD | PXA_RASTER_CAP_SPRITE_BATCH |
            PXA_RASTER_CAP_TRIANGLE_BATCH));
    assert(pxa_read_u32(event.payload.data + 12) == 8192u);
    assert(pxa_event_consume(runtime, component, view.token) == PXA_STATUS_OK);

    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_io(runtime, component, handle,
                          PXA_GAME_RENDER_IO_UPLOAD, io, 4) == 4);
    assert(pxa_runtime_io(runtime, component, handle,
                          PXA_GAME_RENDER_IO_SUBMIT, io, 4) == 4);
    assert(pxa_runtime_io(runtime, component, handle,
                          PXA_GAME_RENDER_IO_TELEMETRY, io, sizeof(io)) ==
           (int32_t)sizeof(io));
    assert(pxa_read_u64(io) == UINT64_C(0x0123456789abcdef) &&
           pxa_read_u64(io + 8) == 4096 &&
           pxa_read_u32(io + 84) == 321 && pxa_read_u64(io + 88) == 10 &&
           pxa_read_u64(io + 96) == 9);
    uint8_t trace[PXA_GAME_RENDER_TRACE_BYTES] = {1};
    uint8_t draw[32] = {0};
    uint8_t report[PXA_GAME_RENDER_DIAGNOSTICS_BYTES];
    uint8_t patch[21] = {0};
    pxa_write_u32(patch, PXA_RASTER_UPLOAD_MAGIC);
    pxa_write_u16(patch + 4, 1);
    patch[8] = PXA_RASTER_UPLOAD_TEXTURE_INDEX8;
    patch[9] = 1;
    pxa_write_u16(patch + 12, 1);
    pxa_write_u16(patch + 14, 1);
    pxa_write_u32(patch + 16, 1);
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_UPLOAD, patch, 21) == 21);
    patch[9] = 2;
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_UPLOAD, patch, 21) == PXA_STATUS_RESOURCE_LIMIT);
    assert(!backend.clock);
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_SUBMIT_TRACE,
                          trace, sizeof(trace)) == sizeof(trace));
    for (unsigned frame = 1; frame <= 10; ++frame) {
        pxa_write_u64(draw + 20, frame);
        assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_SUBMIT,
                              draw, 32) == (frame == 10 ? PXA_STATUS_WOULD_BLOCK : 32));
    }
    pxa_write_u32(trace, 2);
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_SUBMIT_TRACE,
                          trace, sizeof(trace)) == sizeof(trace));
    assert(!pxa_read_u32(trace) && pxa_read_u32(trace + 4) == 8);
    assert(pxa_read_u64(trace + 8) == 3 && pxa_read_u32(trace + 24) == 17);
    assert(pxa_read_u64(trace + 176) == 10 && (int32_t)pxa_read_u32(trace + 196) == PXA_STATUS_WOULD_BLOCK);
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_DIAGNOSTICS,
                          report, sizeof(report)-1) == PXA_STATUS_INVALID_ARGUMENT);
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_DIAGNOSTICS,
                          report, sizeof(report)) == sizeof(report));
    assert(pxa_read_u64(report) == 2 && pxa_read_u64(report + 8) == 25);
    assert(pxa_read_u64(report + 16) == 10 && pxa_read_u64(report + 24) == 51);
    assert(pxa_read_u32(report + 32) == 27540 && report[42] == PXA_RASTER_REJECT_DEGENERATE);
    assert((int32_t)pxa_read_u32(report + 48) == PXA_STATUS_RESOURCE_LIMIT);
    assert(pxa_read_u32(report + 56) == 1 && pxa_read_u32(report + 60) == 1);
    assert(report[65] == 2 && pxa_read_u32(report + 68) == 1);
    assert(pxa_handle_close(runtime, component, handle) == PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);

    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_control(runtime, component, packet,
                               make_auto_create(packet, sizeof(packet), 0)) ==
           PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);
    assert(pxa_event_peek(runtime, component, &view) == PXA_STATUS_OK);
    assert(pxa_event_read(runtime, view.token, 0, event_bytes,
                          sizeof(event_bytes), &event_size) == PXA_STATUS_OK);
    assert(pxa_message_decode(event_bytes, event_size, PXA_MAX_CONTROL_MESSAGE,
                              &event) == PXA_STATUS_OK);
    assert(event.opcode == PXA_GAME_RENDER_CREATE_AUTO_CONTEXT);
    assert((int32_t)pxa_read_u32(event.payload.data) == PXA_STATUS_OK);
    assert(event.payload.size == 32 && pxa_read_u16(event.payload.data + 20) == 800 &&
           pxa_read_u16(event.payload.data + 22) == 600 &&
           pxa_read_u16(event.payload.data + 24) == 400 &&
           pxa_read_u16(event.payload.data + 26) == 300 &&
           event.payload.data[28] == 2 &&
           event.payload.data[29] ==
               (PXA_GAME_RENDER_SCALE_MASK_1X |
                PXA_GAME_RENDER_SCALE_MASK_2X));
    handle = pxa_read_u32(event.payload.data + 4);
    assert(backend.last_width == 400 && backend.last_height == 300);
    assert(pxa_event_consume(runtime, component, view.token) == PXA_STATUS_OK);
    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_io(runtime, component, handle, PXA_GAME_RENDER_IO_DIAGNOSTICS,
                          report, sizeof(report)) == sizeof(report));
    assert(!pxa_read_u64(report) && !pxa_read_u64(report + 8) && !pxa_read_u32(report + 68));
    assert(pxa_handle_close(runtime, component, handle) == PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);

    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_control(runtime, component, packet,
                               make_auto_create(packet, sizeof(packet), 1)) ==
           PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);
    assert(pxa_event_peek(runtime, component, &view) == PXA_STATUS_OK);
    assert(pxa_event_read(runtime, view.token, 0, event_bytes,
                          sizeof(event_bytes), &event_size) == PXA_STATUS_OK);
    assert(pxa_message_decode(event_bytes, event_size, PXA_MAX_CONTROL_MESSAGE,
                              &event) == PXA_STATUS_OK);
    assert((int32_t)pxa_read_u32(event.payload.data) == PXA_STATUS_OK);
    assert(pxa_read_u16(event.payload.data + 24) == 800 &&
           pxa_read_u16(event.payload.data + 26) == 600 &&
           event.payload.data[28] == 1);
    assert(backend.last_width == 800 && backend.last_height == 600);
    handle = pxa_read_u32(event.payload.data + 4);
    assert(pxa_handle_close(runtime, component, handle) == PXA_STATUS_OK);
    assert(pxa_event_consume(runtime, component, view.token) == PXA_STATUS_OK);

    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_control(runtime, component, packet,
                               make_auto_create(packet, sizeof(packet), 3)) ==
           PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);
    assert(pxa_event_peek(runtime, component, &view) == PXA_STATUS_OK);
    assert(pxa_event_read(runtime, view.token, 0, event_bytes,
                          sizeof(event_bytes), &event_size) == PXA_STATUS_OK);
    assert(pxa_message_decode(event_bytes, event_size, PXA_MAX_CONTROL_MESSAGE,
                              &event) == PXA_STATUS_OK);
    assert((int32_t)pxa_read_u32(event.payload.data) ==
           PXA_STATUS_UNSUPPORTED);
    assert(pxa_event_consume(runtime, component, view.token) == PXA_STATUS_OK);
    assert(backend.creates == 3 && backend.uploads == 3 &&
           backend.submits == 11 && backend.queries == 3 && backend.closes == 3);

    /* Core v1 creates the native resource directly, even after every free
     * slot has passed the legacy 16-bit generation range. */
    assert(pxa_component_abort(runtime, component, PXA_STOP_NORMAL) ==
           PXA_STATUS_OK);
    assert(pxa_component_remove(runtime, component) == PXA_STATUS_OK);
    assert(pxa_component_create(runtime, 2, &component) == PXA_STATUS_OK);
    assert(pxa_component_set_wire_profile(runtime, component, 1) ==
           PXA_STATUS_OK);
    assert(pxa_component_begin_start(runtime, component) == PXA_STATUS_OK);
    assert(pxa_component_finish_start(runtime, component, PXA_STATUS_OK) ==
           PXA_STATUS_OK);
    for (uint16_t i = 0; i < limits.max_handles; ++i)
        runtime->resources.slots[i].generation = UINT16_MAX + UINT32_C(1);
    assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
    assert(pxa_runtime_control(runtime, component, packet,
                               make_auto_create(packet, sizeof(packet), 0)) ==
           PXA_STATUS_OK);
    assert(pxa_component_finish_event(runtime, component, 1) == PXA_STATUS_OK);
    assert(pxa_event_peek(runtime, component, &view) == PXA_STATUS_OK);
    assert(pxa_event_read(runtime, view.token, 0, event_bytes,
                          sizeof(event_bytes), &event_size) == PXA_STATUS_OK);
    assert(pxa_message_decode(event_bytes, event_size, PXA_MAX_CONTROL_MESSAGE,
                              &event) == PXA_STATUS_OK);
    assert(event.payload.size == 36);
    assert((int32_t)pxa_read_u32(event.payload.data) == PXA_STATUS_OK);
    {
        pxa_handle64_t wide = pxa_read_u64(event.payload.data + 4);
        union {
            uint64_t alignment;
            uint8_t bytes[PXA_GAME_RENDER_TELEMETRY_BYTES + 2];
        } unaligned;
        memset(unaligned.bytes, 0xa5, sizeof(unaligned.bytes));
        assert((uint32_t)(wide >> 32) == UINT16_MAX + UINT32_C(1));
        assert(pxa_read_u16(event.payload.data + 28) == 400);
        assert(pxa_event_consume(runtime, component, view.token) ==
               PXA_STATUS_OK);
        assert(pxa_component_begin_event(runtime, component) == PXA_STATUS_OK);
        assert(pxa_runtime_io64(runtime, component, wide,
                                PXA_GAME_RENDER_IO_TELEMETRY, unaligned.bytes + 1,
                                sizeof(io)) == (int32_t)sizeof(io));
        assert(unaligned.bytes[0] == 0xa5 &&
               unaligned.bytes[sizeof(unaligned.bytes) - 1] == 0xa5);
        assert(memcmp(unaligned.bytes + 1, io, sizeof(io)) == 0);
        assert(pxa_handle_close64(runtime, component, wide) == PXA_STATUS_OK);
        assert(pxa_runtime_io64(runtime, component, wide,
                                PXA_GAME_RENDER_IO_TELEMETRY, io,
                                sizeof(io)) == PXA_STATUS_NOT_FOUND);
        assert(pxa_component_finish_event(runtime, component, 1) ==
               PXA_STATUS_OK);
    }

    pxa_runtime_deinit(runtime);
    free(service_workspace);
    free(runtime_workspace);
    return 0;
}

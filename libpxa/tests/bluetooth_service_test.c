// SPDX-License-Identifier: Apache-2.0
#include <pxa/bluetooth.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static pxa_runtime_t *runtime;
static pxa_component_t component, other;
static pxa_permission_service_t *permissions;
static pxa_request_token_t token = 1;
static uint8_t response[2048];
static pxa_message_view_t reply;
static pxa_status_t load(void *ctx, pxa_bytes_t app, pxa_bytes_t name,
                         pxa_bytes_t scope, pxa_permission_decision_t *decision) {
    (void)ctx; (void)app; (void)name; (void)scope;
    *decision = PXA_PERMISSION_ALLOW; return PXA_STATUS_OK;
}
static pxa_status_t save(void *ctx, pxa_bytes_t app, pxa_bytes_t name,
                         pxa_bytes_t scope, pxa_permission_decision_t decision) {
    (void)ctx; (void)app; (void)name; (void)scope; (void)decision;
    return PXA_STATUS_OK;
}
static pxa_component_t create(uint64_t id) {
    pxa_component_t c;
    assert(pxa_component_create(runtime, id, &c) == PXA_STATUS_OK);
    assert(pxa_component_begin_start(runtime, c) == PXA_STATUS_OK);
    assert(pxa_component_set_wire_profile(runtime, c, 1) == PXA_STATUS_OK);
    assert(pxa_component_finish_start(runtime, c, PXA_STATUS_OK) == PXA_STATUS_OK);
    return c;
}
static void pop(pxa_component_t c) {
    size_t size;
    assert(pxa_event_pop(runtime, c, response, sizeof(response), &size) == PXA_STATUS_OK);
    assert(pxa_message_decode(response, size, sizeof(response), &reply) == PXA_STATUS_OK);
}
static pxa_status_t dispatch(pxa_component_t c, uint16_t sid, uint16_t op,
                             const void *data, size_t size) {
    pxa_status_t status;
    pxa_message_view_t message = {sid, op, token++, {data, size}};
    assert(pxa_component_begin_event(runtime, c) == PXA_STATUS_OK);
    status = pxa_runtime_control_view(runtime, c, &message);
    assert(pxa_component_finish_event(runtime, c, 1) == PXA_STATUS_OK);
    return status;
}
static pxa_status_t call(pxa_component_t c, uint16_t sid, uint16_t op,
                         const void *data, size_t size) {
    assert(dispatch(c, sid, op, data, size) == PXA_STATUS_OK);
    pop(c);
    assert(reply.service == sid && reply.opcode == op && reply.request_token == token-1);
    assert(reply.payload.size >= 4);
    return (pxa_status_t)pxa_read_u32(reply.payload.data);
}
static pxa_handle64_t acquire_named(pxa_component_t c, const char *name, const char *scope) {
    uint8_t packet[128];
    pxa_writer_t writer;
    pxa_writer_init(&writer, packet, sizeof(packet));
    assert(pxa_writer_record(&writer, 1, name, strlen(name)) == PXA_STATUS_OK);
    assert(pxa_writer_record(&writer, 2, scope, strlen(scope)) == PXA_STATUS_OK);
    assert(call(c, 11, PXA_PERMISSION_ACQUIRE, packet, writer.size) == PXA_STATUS_OK);
    assert(reply.payload.size == 12);
    return pxa_read_u64(reply.payload.data + 4);
}
static unsigned starts, stops, reads;
static uint32_t cache_session, next_session;
static pxa_status_t start(void* context, uint8_t transport, uint32_t* session) {
    (void)context;
    assert(transport == PXA_BLUETOOTH_LE);
    ++starts;
    cache_session = *session = ++next_session;
    return PXA_STATUS_OK;
}
static void stop(void* context, uint32_t session) {
    (void)context;
    ++stops;
    if (session == cache_session) cache_session = 0;
}
static pxa_status_t read_page(void* context, uint32_t session, uint32_t previous,
                              uint8_t first, pxa_bluetooth_scan_page_t* page) {
    (void)context;
    ++reads;
    if (session != cache_session) return PXA_STATUS_NOT_FOUND;
    page->generation = 8;
    page->count = 6;
    if (previous == page->generation) return PXA_STATUS_OK;
    for (unsigned i = first; i < page->count && page->returned < PXA_BLUETOOTH_PAGE_SIZE; ++i) {
        pxa_bluetooth_device_t* d = &page->devices[page->returned++];
        d->address[5] = (uint8_t)i;
        d->transport = PXA_BLUETOOTH_LE;
        d->rssi = -48;
        memset(d->name, 'X', sizeof(d->name));
        memcpy(d->name, "BLE", 4);
    }
    return PXA_STATUS_OK;
}

int main(void) {
    pxa_runtime_limits_t limits;
    pxa_runtime_limits_init(&limits);
    limits.max_services = 4;
    limits.max_components = 2;
    limits.max_requests = 8;
    limits.max_requests_per_component = 4;
    limits.max_handles = 12;
    limits.max_events = 10;
    limits.mailbox_capacity = 6;
    limits.event_block_count = 128;
    limits.event_block_size = 64;
    size_t size = pxa_runtime_workspace_size(&limits);
    void* workspace = malloc(size);
    assert(pxa_runtime_init(workspace, size, &limits, &runtime) == PXA_STATUS_OK);
    component = create(1);
    other = create(2);
    const pxa_permission_declaration_t declarations[] = {
        {{(const uint8_t *)PXA_BLUETOOTH_PERMISSION, sizeof(PXA_BLUETOOTH_PERMISSION)-1},
         {(const uint8_t *)PXA_BLUETOOTH_SCOPE, sizeof(PXA_BLUETOOTH_SCOPE)-1}, 0},
        {{(const uint8_t *)"wrong", 5}, {(const uint8_t *)"scope", 5}, 0}};
    const pxa_permission_config_t config = {.struct_size = sizeof(config),
        .app_identity = {(const uint8_t*)"test", 4}, .declarations = declarations,
        .declaration_count = 2, .max_authorities = 2,
        .store = {sizeof(config.store), NULL, load, save}};
    size = pxa_permission_service_workspace_size(&config);
    void* pw = malloc(size);
    assert(pxa_permission_service_init(pw, size, runtime, &config, &permissions) == PXA_STATUS_OK);
    assert(pxa_permission_policy_load(permissions) == PXA_STATUS_OK);
    assert(pxa_permission_service_register(permissions) == PXA_STATUS_OK);
    pxa_bluetooth_service_t* service = NULL;
    const pxa_bluetooth_backend_t backend = {NULL, PXA_BLUETOOTH_LE, start, read_page, stop};
    size = pxa_bluetooth_service_workspace_size();
    void* bw = malloc(size);
    assert(pxa_bluetooth_service_init(bw, size, runtime, permissions, &backend, &service) == PXA_STATUS_OK);
    assert(pxa_bluetooth_service_register(service) == PXA_STATUS_OK);
    assert(call(component, 25, 1, NULL, 0) == PXA_STATUS_OK);
    assert(reply.payload.size == 5 && reply.payload.data[4] == 1);
    pxa_handle64_t permission = acquire_named(component, PXA_BLUETOOTH_PERMISSION, PXA_BLUETOOTH_SCOPE);
    pxa_handle64_t wrong = acquire_named(component, "wrong", "scope");
    uint8_t args[13] = {0};
    pxa_write_u64(args, permission);
    args[8] = 2;
    assert(call(component, 25, 2, args, 9) == PXA_STATUS_UNSUPPORTED);
    args[8] = 1;
    assert(call(component, 25, 2, args, 9) == PXA_STATUS_DENIED && !starts);
    pxa_bluetooth_service_set_foreground(service, component);
    pxa_write_u64(args, wrong);
    assert(call(component, 25, 2, args, 9) == PXA_STATUS_DENIED && !starts);
    pxa_write_u64(args, permission);
    assert(call(component, 25, 2, args, 9) == PXA_STATUS_OK && starts == 1);
    const pxa_handle64_t first_handle = pxa_read_u64(reply.payload.data + 4);
    assert(call(component, 25, 2, args, 9) == PXA_STATUS_BUSY && starts == 1);
    pxa_write_u64(args, first_handle);
    pxa_write_u32(args + 8, 0);
    assert(call(other, 25, 3, args, 13) == PXA_STATUS_DENIED && !reads);
    assert(call(component, 25, 3, args, 13) == PXA_STATUS_OK && reads == 1);
    assert(reply.payload.size == 16 + 4*41 && reply.payload.data[14] == 4);
    assert(reply.payload.data[16 + 9 + 4] == 0); /* Tail of name stays private. */
    args[12] = 4;
    assert(call(component, 25, 3, args, 13) == PXA_STATUS_OK && reply.payload.size == 16 + 2*41);
    assert(reply.payload.data[16 + 5] == 4);
    pxa_write_u32(args + 8, 8);
    assert(call(component, 25, 3, args, 13) == PXA_STATUS_OK && reply.payload.size == 16);
    cache_session = ++next_session; /* Native client superseded this completed scan. */
    assert(call(component, 25, 3, args, 13) == PXA_STATUS_NOT_FOUND && reply.payload.size == 4);
    pxa_bluetooth_service_set_foreground(service, other);
    assert(stops == 1 && cache_session);
    pxa_bluetooth_service_set_foreground(service, component);
    assert(call(component, 25, 3, args, 13) == PXA_STATUS_NOT_FOUND);
    pxa_write_u64(args, permission);
    args[8] = 1;
    assert(call(component, 25, 2, args, 9) == PXA_STATUS_OK);
    assert(pxa_handle_close64(runtime, component, permission) == PXA_STATUS_OK && stops == 2 && !cache_session);
    pxa_bluetooth_service_deinit(service);
    pxa_runtime_deinit(runtime);
    free(bw);
    free(pw);
    free(workspace);
    puts("Bluetooth scan dispatch, permissions, foreground ownership, paging and revocation passed");
}

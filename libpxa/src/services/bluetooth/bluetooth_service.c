// SPDX-License-Identifier: Apache-2.0
#include "pxa/bluetooth.h"

#include <string.h>

#define DEVICE_BYTES 41u
#define PAGE_HEADER_BYTES 12u
#define PAGE_BYTES (PAGE_HEADER_BYTES + PXA_BLUETOOTH_PAGE_SIZE * DEVICE_BYTES)

/* The wire and native page intentionally share byte-oriented records. Keep the
 * layout checked so the caller's result buffer can hold both representations. */
typedef char bluetooth_page_layout_check[
    offsetof(pxa_bluetooth_scan_page_t, devices) == PAGE_HEADER_BYTES &&
    sizeof(pxa_bluetooth_device_t) == DEVICE_BYTES &&
    offsetof(pxa_bluetooth_device_t, name) == 9 ? 1 : -1];

struct pxa_bluetooth_service {
    pxa_runtime_t* runtime;
    pxa_permission_service_t* permissions;
    pxa_bluetooth_backend_t backend;
    pxa_handle64_t handle;
    pxa_component_t foreground, owner;
    uint32_t session;
};

size_t pxa_bluetooth_service_workspace_size(void) {
    return sizeof(pxa_bluetooth_service_t);
}

pxa_status_t pxa_bluetooth_service_init(void* workspace, size_t size, pxa_runtime_t* runtime,
    pxa_permission_service_t* permissions, const pxa_bluetooth_backend_t* backend,
    pxa_bluetooth_service_t** output) {
    if (!output) return PXA_STATUS_INVALID_ARGUMENT;
    *output = NULL;
    if (!workspace || size < sizeof(pxa_bluetooth_service_t) ||
        (uintptr_t)workspace % sizeof(uint64_t) || !runtime || !permissions ||
        !backend || !backend->capabilities ||
        (backend->capabilities & ~(PXA_BLUETOOTH_LE | PXA_BLUETOOTH_CLASSIC)) ||
        !backend->start || !backend->read || !backend->stop) return PXA_STATUS_INVALID_ARGUMENT;
#if defined(PXA_ENABLE_PERMISSIONS) && !PXA_ENABLE_PERMISSIONS
    return PXA_STATUS_UNSUPPORTED;
#endif
    pxa_bluetooth_service_t* s = workspace;
    *s = (pxa_bluetooth_service_t){.runtime = runtime, .permissions = permissions, .backend = *backend};
    *output = s;
    return PXA_STATUS_OK;
}

static void scan_closed(void* context) {
    pxa_bluetooth_service_t* s = context;
    if (s->session) s->backend.stop(s->backend.context, s->session);
    s->session = 0;
    s->handle = PXA_HANDLE64_INVALID;
    s->owner = PXA_COMPONENT_INVALID;
}

static pxa_status_t open_scan(pxa_bluetooth_service_t* s, pxa_component_t component,
                              pxa_bytes_t payload) {
    if (payload.size != 9) return PXA_STATUS_INVALID_ARGUMENT;
    const pxa_handle64_t permission = pxa_read_u64(payload.data);
    const uint8_t transport = payload.data[8];
    if (!(permission >> 32) || (transport != PXA_BLUETOOTH_LE && transport != PXA_BLUETOOTH_CLASSIC))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (!(s->backend.capabilities & transport)) return PXA_STATUS_UNSUPPORTED;
    if (!component || component != s->foreground) return PXA_STATUS_DENIED;
    pxa_authority_t authority;
    static const uint8_t name[] = PXA_BLUETOOTH_PERMISSION, scope[] = PXA_BLUETOOTH_SCOPE;
    pxa_status_t status = pxa_permission_resolve64(s->permissions, component, permission,
        (pxa_bytes_t){name, sizeof(name)-1}, (pxa_bytes_t){scope, sizeof(scope)-1}, &authority);
    if (status != PXA_STATUS_OK) return status;
    if (s->handle) return PXA_STATUS_BUSY;
    const pxa_resource_t resource = {.context = s, .close = scan_closed};
    status = pxa_handle_open64(s->runtime, component, PXA_RESOURCE_BLUETOOTH_SCAN,
                               authority, &resource, &s->handle);
    if (status != PXA_STATUS_OK) return status;
    s->owner = component;
    status = s->backend.start(s->backend.context, transport, &s->session);
    if (status == PXA_STATUS_OK && !s->session) status = PXA_STATUS_IO_ERROR;
    if (status != PXA_STATUS_OK)
        (void)pxa_handle_close64(s->runtime, component, s->handle);
    return status;
}

static pxa_status_t read_scan(pxa_bluetooth_service_t* s, pxa_component_t component,
                              pxa_bytes_t payload, pxa_bluetooth_scan_page_t* page, size_t* bytes) {
    if (payload.size != 13) return PXA_STATUS_INVALID_ARGUMENT;
    const pxa_handle64_t handle = pxa_read_u64(payload.data);
    if (!(handle >> 32)) return PXA_STATUS_INVALID_ARGUMENT;
    if (component != s->foreground) return PXA_STATUS_DENIED;
    pxa_resource_t resource;
    pxa_status_t status = pxa_handle_get64(s->runtime, component, handle, PXA_RESOURCE_BLUETOOTH_SCAN, &resource);
    if (status != PXA_STATUS_OK) return status;
    if (resource.context != s || s->handle != handle || s->owner != component) return PXA_STATUS_DENIED;
    const uint32_t previous = pxa_read_u32(payload.data + 8);
    const uint8_t first = payload.data[12];
    memset(page, 0, sizeof(*page));
    status = s->backend.read(s->backend.context, s->session, previous, first, page);
    if (status != PXA_STATUS_OK) return status;
    if (!page->generation || page->scanning > 1 || !pxa_status_is_known(page->last_error) ||
        page->returned > PXA_BLUETOOTH_PAGE_SIZE ||
        (page->returned && (page->generation == previous || first + page->returned > page->count)))
        return PXA_STATUS_IO_ERROR;
    for (unsigned i = 0; i < page->returned; ++i) {
        pxa_bluetooth_device_t* device = &page->devices[i];
        char* end = memchr(device->name, 0, sizeof(device->name));
        if (!end || (device->transport != PXA_BLUETOOTH_LE && device->transport != PXA_BLUETOOTH_CLASSIC))
            return PXA_STATUS_IO_ERROR;
        /* Drop bytes past the advertised name even for nonzero-filled providers. */
        memset(end, 0, sizeof(device->name) - (size_t)(end - device->name));
    }
    *bytes = PAGE_HEADER_BYTES + page->returned * DEVICE_BYTES;
    page->reserved = 0;
    pxa_write_u32((uint8_t*)page, page->generation);
    pxa_write_u32((uint8_t*)page + 4, (uint32_t)page->last_error);
    return PXA_STATUS_OK;
}

static pxa_status_t control(void* context, pxa_runtime_t* runtime, pxa_component_t component,
                            const pxa_message_view_t* message) {
    pxa_bluetooth_service_t* s = context;
    if (!message || !message->request_token) return PXA_STATUS_INVALID_ARGUMENT;
    const uint16_t opcode = message->opcode;
    if (opcode < PXA_BLUETOOTH_CAPABILITIES || opcode > PXA_BLUETOOTH_SCAN_READ) return PXA_STATUS_UNSUPPORTED;
    uint16_t wire;
    if (pxa_component_wire_profile(runtime, component, &wire) != PXA_STATUS_OK || wire != 1)
        return PXA_STATUS_UNSUPPORTED;
    const size_t reserved = opcode == PXA_BLUETOOTH_SCAN_READ ? PAGE_BYTES : 8;
    const pxa_request_token_t token = message->request_token;
    pxa_status_t status = pxa_request_begin_reserved(runtime, component, token,
        PXA_BLUETOOTH_SERVICE_ID, opcode, 0, reserved);
    if (status != PXA_STATUS_OK) return status;
    status = pxa_request_commit(runtime, component, token);
    if (status != PXA_STATUS_OK) {
        (void)pxa_request_cancel(runtime, component, token);
        return status;
    }
    pxa_bluetooth_scan_page_t buffer;
    uint8_t* result = (uint8_t*)&buffer;
    size_t bytes = 0;
    if (opcode == PXA_BLUETOOTH_CAPABILITIES) {
        status = message->payload.size ? PXA_STATUS_INVALID_ARGUMENT : PXA_STATUS_OK;
        result[0] = s->backend.capabilities;
        bytes = 1;
    } else if (opcode == PXA_BLUETOOTH_SCAN_OPEN) {
        status = open_scan(s, component, message->payload);
        if (status == PXA_STATUS_OK) {
            pxa_write_u64(result, s->handle);
            bytes = 8;
        }
    } else status = read_scan(s, component, message->payload, &buffer, &bytes);
    if (!pxa_status_is_known(status)) status = PXA_STATUS_IO_ERROR;
    if (pxa_request_complete(runtime, component, token, status, status == PXA_STATUS_OK ? result : NULL,
                             status == PXA_STATUS_OK ? bytes : 0) != PXA_STATUS_OK) {
        if (opcode == PXA_BLUETOOTH_SCAN_OPEN && status == PXA_STATUS_OK)
            (void)pxa_handle_close64(runtime, component, s->handle);
        (void)pxa_request_cancel(runtime, component, token);
    }
    return PXA_STATUS_OK;
}

pxa_status_t pxa_bluetooth_service_register(pxa_bluetooth_service_t* s) {
    if (!s) return PXA_STATUS_INVALID_ARGUMENT;
    const pxa_service_ops_t ops = {.struct_size = sizeof(ops), .service_id = PXA_BLUETOOTH_SERVICE_ID,
        .major = PXA_BLUETOOTH_SERVICE_MAJOR, .minor = PXA_BLUETOOTH_SERVICE_MINOR,
        .context = s, .control = control};
    return pxa_service_register(s->runtime, &ops);
}

void pxa_bluetooth_service_set_foreground(pxa_bluetooth_service_t* s, pxa_component_t component) {
    if (!s) return;
    if (s->handle && s->owner != component)
        (void)pxa_handle_close64(s->runtime, s->owner, s->handle);
    s->foreground = component;
}

void pxa_bluetooth_service_deinit(pxa_bluetooth_service_t* s) {
    pxa_bluetooth_service_set_foreground(s, PXA_COMPONENT_INVALID);
}

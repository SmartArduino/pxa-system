// SPDX-License-Identifier: Apache-2.0
#include "pxsys/bluetooth_guest.h"
#include "pxsys/pxa_binding.h"
#include <string.h>

static pxa_status_t start(void* context, uint8_t transport, uint32_t* token) {
    const pxsys_bt_provider_t* provider = context;
    return pxsys_status_to_pxa(provider->scan_start(provider->context, transport, token));
}
static void stop(void* context, uint32_t token) {
    const pxsys_bt_provider_t* provider = context;
    provider->scan_stop(provider->context, token);
}
static pxa_status_t read_page(void* context, uint32_t token, uint32_t previous, uint8_t first,
                              pxa_bluetooth_scan_page_t* page) {
    const pxsys_bt_provider_t* provider = context;
    pxsys_bt_snapshot_t snapshot;
    pxsys_bt_device_t devices[PXA_BLUETOOTH_PAGE_SIZE];
    const pxsys_status_t status = provider->read_session(provider->context, token, previous,
        &snapshot, first, devices, PXA_BLUETOOTH_PAGE_SIZE);
    if (status != PXSYS_STATUS_OK) return pxsys_status_to_pxa(status);
    page->generation = snapshot.generation;
    page->last_error = pxsys_status_to_pxa(snapshot.last_error);
    page->scanning = snapshot.scanning;
    page->count = snapshot.count;
    page->returned = snapshot.generation != previous && first < snapshot.count
        ? (uint8_t)(snapshot.count - first) : 0;
    if (page->returned > PXA_BLUETOOTH_PAGE_SIZE) page->returned = PXA_BLUETOOTH_PAGE_SIZE;
    for (unsigned i = 0; i < page->returned; ++i) {
        pxa_bluetooth_device_t* dst = &page->devices[i];
        memcpy(dst->address, devices[i].address, sizeof(dst->address));
        dst->address_type = devices[i].address_type;
        dst->transport = devices[i].transport;
        dst->rssi = devices[i].rssi;
        memcpy(dst->name, devices[i].name, sizeof(dst->name));
    }
    return PXA_STATUS_OK;
}

pxsys_status_t pxsys_bt_guest_backend_init(const pxsys_bt_provider_t* provider,
                                           pxa_bluetooth_backend_t* backend) {
    if (!backend) return PXSYS_STATUS_INVALID_ARGUMENT;
    *backend = (pxa_bluetooth_backend_t){0};
    if (!provider || !provider->read_session || !provider->scan_start ||
        !provider->scan_stop || !provider->read) return PXSYS_STATUS_UNSUPPORTED;
    pxsys_bt_snapshot_t state = {0};
    provider->read(provider->context, 0, &state, NULL, 0);
    if (!state.capabilities) return PXSYS_STATUS_UNSUPPORTED;
    *backend = (pxa_bluetooth_backend_t){(void*)provider, state.capabilities, start, read_page, stop};
    return PXSYS_STATUS_OK;
}

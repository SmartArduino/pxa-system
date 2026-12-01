// SPDX-License-Identifier: Apache-2.0
#ifndef PXA_GUEST_BLUETOOTH_H
#define PXA_GUEST_BLUETOOTH_H

#include "pxa_core.h"

#define PXA_BLUETOOTH_SERVICE 25u
#define PXA_BLUETOOTH_CAPABILITIES 1u
#define PXA_BLUETOOTH_SCAN_OPEN 2u
#define PXA_BLUETOOTH_SCAN_READ 3u
#define PXA_BLUETOOTH_LE 1u
#define PXA_BLUETOOTH_CLASSIC 2u
#define PXA_BLUETOOTH_PERMISSION "bluetooth.scan"
#define PXA_BLUETOOTH_SCOPE "nearby"
#define PXA_BLUETOOTH_PAGE_SIZE 4u

typedef struct {
    int32_t status, last_error;
    uint32_t generation;
    uint8_t count, scanning, returned;
    const uint8_t* records; /* Borrowed from the completion event. */
} pxa_bluetooth_page_t;

typedef struct {
    const uint8_t* address; /* Six octets, most significant first. */
    uint8_t address_type, transport;
    int8_t rssi;
    const char* name; /* Borrowed, NUL terminated UTF-8. */
} pxa_bluetooth_device_view_t;

static inline int32_t pxa_bluetooth_request(uint16_t opcode, uint64_t token,
                                             const uint8_t* body, uint32_t bytes) {
    if (!token) return -1;
    return pxa_control_call(PXA_BLUETOOTH_SERVICE, opcode, token, body, bytes);
}

static inline int32_t pxa_bluetooth_request_capabilities(uint64_t token) {
    return pxa_bluetooth_request(PXA_BLUETOOTH_CAPABILITIES, token, NULL, 0);
}

/* Close the returned handle with pxa_close_handle when done reading results. */
static inline int32_t pxa_bluetooth_request_scan_open(uint64_t token, uint64_t permission,
                                                       uint8_t transport) {
    if (!(permission >> 32) || (transport != PXA_BLUETOOTH_LE && transport != PXA_BLUETOOTH_CLASSIC))
        return -1;
    uint8_t body[9];
    pxa_store_u64(body, permission);
    body[8] = transport;
    return pxa_bluetooth_request(PXA_BLUETOOTH_SCAN_OPEN, token, body, sizeof(body));
}

/* Pass zero for previous_generation when actually fetching a page. For a
 * change probe pass the last displayed generation; unchanged replies carry no
 * rows. When assembling several pages restart at zero if generations differ. */
static inline int32_t pxa_bluetooth_request_scan_read(uint64_t token, uint64_t handle,
                                                       uint32_t previous_generation, uint8_t first) {
    if (!(handle >> 32)) return -1;
    uint8_t body[13];
    pxa_store_u64(body, handle);
    pxa_store_u32(body + 8, previous_generation);
    body[12] = first;
    return pxa_bluetooth_request(PXA_BLUETOOTH_SCAN_READ, token, body, sizeof(body));
}

static inline int pxa_bluetooth_completion(const pxa_event_t* event, uint64_t token,
                                            uint16_t opcode, int32_t* status) {
    if (!status || !event || !token || event->token != token ||
        event->service != PXA_BLUETOOTH_SERVICE || event->opcode != opcode ||
        !event->payload || event->payload_size < 4) return 0;
    *status = (int32_t)pxa_load_u32(event->payload);
    return !*status || event->payload_size == 4;
}

static inline int pxa_bluetooth_parse_capabilities(const pxa_event_t* event, uint64_t token,
                                                  int32_t* status, uint8_t* flags) {
    if (!flags || !pxa_bluetooth_completion(event, token, PXA_BLUETOOTH_CAPABILITIES, status))
        return 0;
    *flags = 0;
    if (*status) return 1;
    if (event->payload_size != 5) return 0;
    *flags = event->payload[4];
    return 1;
}

static inline int pxa_bluetooth_parse_scan_open(const pxa_event_t* event, uint64_t token,
                                                int32_t* status, uint64_t* handle) {
    if (!handle || !pxa_bluetooth_completion(event, token, PXA_BLUETOOTH_SCAN_OPEN, status))
        return 0;
    *handle = 0;
    if (*status) return 1;
    if (event->payload_size != 12) return 0;
    *handle = pxa_load_u64(event->payload + 4);
    return (*handle >> 32) != 0;
}

static inline int pxa_bluetooth_parse_scan_read(const pxa_event_t* event, uint64_t token,
                                                pxa_bluetooth_page_t* page) {
    if (!page) return 0;
    pxa_zero(page, sizeof(*page));
    if (!pxa_bluetooth_completion(event, token, PXA_BLUETOOTH_SCAN_READ, &page->status)) return 0;
    if (page->status) return 1;
    if (event->payload_size < 16) return 0;
    const uint8_t* p = event->payload + 4;
    if (!pxa_load_u32(p) || p[9] > 1 || p[10] > PXA_BLUETOOTH_PAGE_SIZE || p[10] > p[8] ||
        p[11] || event->payload_size != 16u + 41u * p[10]) return 0;
    for (unsigned i = 0; i < p[10]; ++i) {
        const uint8_t* record = p + 12u + i * 41u;
        if (record[40] || (record[7] != PXA_BLUETOOTH_LE && record[7] != PXA_BLUETOOTH_CLASSIC))
            return 0;
    }
    page->generation = pxa_load_u32(p);
    page->last_error = (int32_t)pxa_load_u32(p + 4);
    page->count = p[8];
    page->scanning = p[9];
    page->returned = p[10];
    page->records = p + 12;
    return 1;
}

static inline int pxa_bluetooth_device_at(const pxa_bluetooth_page_t* page, unsigned index,
                                          pxa_bluetooth_device_view_t* device) {
    if (!page || !device || !page->records || index >= page->returned) return 0;
    const uint8_t* record = page->records + 41u * index;
    device->address = record;
    device->address_type = record[6];
    device->transport = record[7];
    device->rssi = (int8_t)record[8];
    device->name = (const char*)record + 9;
    return 1;
}

#endif

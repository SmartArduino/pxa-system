// SPDX-License-Identifier: Apache-2.0
#include "../../testing/pxa_control_capture.h"
#include "pxa_bluetooth.h"
#include <assert.h>

static uint8_t request[64];
static uint32_t length;
int32_t pxa_test_control(const uint8_t* bytes, uint32_t size) {
    assert(size <= sizeof(request));
    memcpy(request, bytes, size);
    length = size;
    return 0;
}

int main(void) {
    const uint64_t handle = UINT64_C(0x100000001);
    assert(!pxa_bluetooth_request_capabilities(10) && length == PXA_HEADER_BYTES);
    assert(pxa_bluetooth_request_scan_open(12, handle, 3) < 0);
    assert(!pxa_bluetooth_request_scan_open(12, handle, PXA_BLUETOOTH_LE));
    pxa_event_t event;
    assert(pxa_parse_event(request, length, &event));
    assert(event.service == 25 && event.opcode == 2 && event.token == 12 && event.payload_size == 9);
    assert(pxa_load_u64(event.payload) == handle && event.payload[8] == PXA_BLUETOOTH_LE);
    assert(!pxa_bluetooth_request_scan_read(13, handle, 7, 4));
    assert(pxa_parse_event(request, length, &event) && event.payload_size == 13);
    assert(event.opcode == 3 && pxa_load_u32(event.payload + 8) == 7 && event.payload[12] == 4);

    uint8_t payload[16 + 41] = {0};
    event.payload = payload;
    event.payload_size = sizeof(payload);
    pxa_store_u32(payload + 4, 7);
    payload[12] = 6;
    payload[14] = 1;
    payload[16 + 7] = PXA_BLUETOOTH_LE;
    payload[16 + 8] = (uint8_t)-56;
    memcpy(payload + 16 + 9, "Sensor", 7);
    pxa_bluetooth_page_t page;
    pxa_bluetooth_device_view_t device;
    assert(pxa_bluetooth_parse_scan_read(&event, 13, &page));
    assert(page.count == 6 && page.returned == 1 && !page.status && !page.last_error);
    assert(pxa_bluetooth_device_at(&page, 0, &device));
    assert(device.rssi == -56 && !strcmp(device.name, "Sensor") && device.address == payload + 16);
    assert(!pxa_bluetooth_device_at(&page, 1, &device));
    assert(!pxa_bluetooth_parse_scan_read(&event, 14, &page));
    payload[sizeof(payload)-1] = '!';
    assert(!pxa_bluetooth_parse_scan_read(&event, 13, &page));
    event.payload_size = 16;
    payload[14] = 0;
    assert(pxa_bluetooth_parse_scan_read(&event, 13, &page) && page.returned == 0);
    event.payload_size = 4;
    pxa_store_u32(payload, (uint32_t)-4);
    assert(pxa_bluetooth_parse_scan_read(&event, 13, &page) && page.status == -4);
    return 0;
}

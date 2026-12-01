// SPDX-License-Identifier: Apache-2.0
#ifndef PXA_BLUETOOTH_H
#define PXA_BLUETOOTH_H

#include "pxa/permission.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PXA_BLUETOOTH_SERVICE_ID UINT16_C(25)
#define PXA_BLUETOOTH_SERVICE_MAJOR UINT16_C(0)
#define PXA_BLUETOOTH_SERVICE_MINOR UINT16_C(1)
#define PXA_BLUETOOTH_SERVICE_PATCH UINT16_C(0)
#define PXA_BLUETOOTH_CAPABILITIES UINT16_C(1)
#define PXA_BLUETOOTH_SCAN_OPEN UINT16_C(2)
#define PXA_BLUETOOTH_SCAN_READ UINT16_C(3)
#define PXA_BLUETOOTH_LE UINT8_C(1)
#define PXA_BLUETOOTH_CLASSIC UINT8_C(2)
#define PXA_BLUETOOTH_PAGE_SIZE 4u
#define PXA_BLUETOOTH_PERMISSION "bluetooth.scan"
#define PXA_BLUETOOTH_SCOPE "nearby"

typedef struct {
    uint8_t address[6], address_type, transport;
    int8_t rssi;
    char name[32];
} pxa_bluetooth_device_t;
typedef struct {
    uint32_t generation;
    pxa_status_t last_error;
    uint8_t count, scanning, returned, reserved; /* count is the total in this generation. */
    pxa_bluetooth_device_t devices[PXA_BLUETOOTH_PAGE_SIZE];
} pxa_bluetooth_scan_page_t;

/* read must validate the native token and copy at most four records atomically.
 * Return NOT_FOUND for a displaced session; a completed session remains readable
 * until stop or replacement. Unchanged generation returns metadata with no rows. */
typedef struct {
    void* context;
    uint8_t capabilities;
    pxa_status_t (*start)(void*, uint8_t transport, uint32_t* token);
    pxa_status_t (*read)(void*, uint32_t token, uint32_t previous_generation,
                         uint8_t first, pxa_bluetooth_scan_page_t* page);
    void (*stop)(void*, uint32_t token);
} pxa_bluetooth_backend_t;

typedef struct pxa_bluetooth_service pxa_bluetooth_service_t;
size_t pxa_bluetooth_service_workspace_size(void);
pxa_status_t pxa_bluetooth_service_init(void* workspace, size_t size, pxa_runtime_t* runtime,
    pxa_permission_service_t* permissions, const pxa_bluetooth_backend_t* backend,
    pxa_bluetooth_service_t** output);
pxa_status_t pxa_bluetooth_service_register(pxa_bluetooth_service_t*);
void pxa_bluetooth_service_set_foreground(pxa_bluetooth_service_t*, pxa_component_t);
void pxa_bluetooth_service_deinit(pxa_bluetooth_service_t*);

#ifdef __cplusplus
}
#endif
#endif

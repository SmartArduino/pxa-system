// SPDX-License-Identifier: Apache-2.0
#ifndef PXSYS_BLUETOOTH_GUEST_H
#define PXSYS_BLUETOOTH_GUEST_H

#include "pxa/bluetooth.h"
#include "pxsys/bluetooth.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds a Guest backend borrowing the system adapter. The provider must
 * outlive every service initialized with this backend. */
pxsys_status_t pxsys_bt_guest_backend_init(const pxsys_bt_provider_t* provider,
                                           pxa_bluetooth_backend_t* backend);
#ifdef __cplusplus
}
#endif
#endif

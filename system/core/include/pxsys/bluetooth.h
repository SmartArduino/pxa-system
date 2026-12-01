#ifndef PXSYS_BLUETOOTH_H
#define PXSYS_BLUETOOTH_H

#include <stddef.h>
#include <stdint.h>
#include "pxsys/status.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PXSYS_BT_LE = 1,
    PXSYS_BT_CLASSIC = 2,
    PXSYS_BT_DEVICE_MAX = 16,
};

typedef enum {
    PXSYS_BT_OFF = 0,
    PXSYS_BT_STARTING,
    PXSYS_BT_ON,
    PXSYS_BT_STOPPING,
} pxsys_bt_power_t;

typedef struct {
    uint32_t generation; /* Nonzero. Advance when any published field changes. */
    uint32_t session;    /* Active scan token, zero when idle. */
    uint8_t capabilities; /* Supported discovery transports. */
    uint8_t power;        /* pxsys_bt_power_t */
    uint8_t scanning;
    uint8_t count;
    pxsys_status_t last_error;
} pxsys_bt_snapshot_t;

typedef struct {
    uint8_t address[6]; /* Display order (most significant octet first). */
    uint8_t address_type;
    uint8_t transport; /* PXSYS_BT_LE or PXSYS_BT_CLASSIC */
    int8_t rssi;
    char name[32]; /* NUL-terminated UTF-8, empty when unknown. */
} pxsys_bt_device_t;

/* System-side discovery service. Callbacks return promptly on the UI thread.
 * read always returns metadata and copies up to capacity ordered devices only
 * when generation differs (previous_generation = 0 forces a copy). Both come
 * from the same snapshot. A NULL devices pointer requests metadata only.
 * scan_start accepts a single supported transport and returns a nonzero
 * session token on PXSYS_STATUS_OK. scan_stop releases that session, ignoring stale
 * tokens. Power changes go through PXSYS_TOGGLE_BLUETOOTH. */
typedef struct {
    void* context;
    void (*read)(void* context, uint32_t previous_generation,
                 pxsys_bt_snapshot_t* snapshot, pxsys_bt_device_t* devices,
                 size_t capacity);
    pxsys_status_t (*scan_start)(void* context, uint8_t transports,
                                 uint32_t* session);
    void (*scan_stop)(void* context, uint32_t session);
    /* Optional session-scoped read. Completion preserves the cache until
     * replaced or explicitly released. Validate ownership and copy atomically.
     * first is the starting device index; count in snapshot is the total. */
    pxsys_status_t (*read_session)(void* context, uint32_t session, uint32_t previous_generation,
                                   pxsys_bt_snapshot_t* snapshot, size_t first,
                                   pxsys_bt_device_t* devices, size_t capacity);
} pxsys_bt_provider_t;

#ifdef __cplusplus
}
#endif
#endif

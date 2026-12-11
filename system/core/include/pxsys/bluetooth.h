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
    PXSYS_BT_NAME_MAX = 30, /* 29 UTF-8 bytes and the terminating NUL. */
    PXSYS_BT_DISCOVERABLE_SECONDS = 120,
};

typedef enum {
    PXSYS_BT_OFF = 0,
    PXSYS_BT_STARTING,
    PXSYS_BT_ON,
    PXSYS_BT_STOPPING,
} pxsys_bt_power_t;

typedef enum {
    PXSYS_BT_LINK_IDLE = 0,
    PXSYS_BT_LINK_CONNECTING,
    PXSYS_BT_LINK_CONNECTED,
    PXSYS_BT_LINK_DISCONNECTING,
} pxsys_bt_link_state_t;

typedef enum {
    PXSYS_BT_INPUT_UNKNOWN = 0,
    PXSYS_BT_INPUT_CONFIGURING,
    PXSYS_BT_INPUT_READY,
    PXSYS_BT_INPUT_UNSUPPORTED,
    PXSYS_BT_INPUT_FAILED,
} pxsys_bt_input_state_t;

typedef struct {
    uint32_t generation; /* Nonzero. Advance when any published field changes. */
    uint32_t session;    /* Active scan token, zero when idle. */
    uint8_t capabilities; /* Supported discovery transports. */
    uint8_t power;        /* pxsys_bt_power_t */
    uint8_t scanning;
    uint8_t count;
    pxsys_status_t last_error;
    uint32_t identity_generation; /* Independent of generation, zero when unavailable. */
} pxsys_bt_snapshot_t;

typedef struct {
    uint32_t generation;
    uint16_t remaining_seconds;
    uint8_t discoverable_capabilities; /* Supported visibility transport mask. */
    uint8_t discoverable_transports;   /* Currently visible transport mask. */
    uint8_t pending;                   /* An accepted identity change is in flight. */
    pxsys_status_t last_error;
    char name[PXSYS_BT_NAME_MAX];
    uint8_t link_capabilities; /* Supported link transports. */
    uint8_t link_state;        /* pxsys_bt_link_state_t, reflects controller events. */
    uint8_t peer_type;
    uint8_t peer[6];           /* Display byte order, meaningful while a link exists. */
    uint8_t input_state;       /* pxsys_bt_input_state_t for the current BLE link. */
} pxsys_bt_identity_t;

typedef struct {
    uint8_t address[6]; /* Display order (most significant octet first). */
    uint8_t address_type;
    uint8_t transport; /* PXSYS_BT_LE or PXSYS_BT_CLASSIC */
    int8_t rssi;
    char name[32]; /* NUL-terminated UTF-8, empty when unknown. */
    uint8_t connectable; /* LE advertising reported that the peer accepts connections. */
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
    /* Optional privileged adapter settings. Read identity on identity_generation changes.
     * remaining_seconds is relative to read time. An enabled visibility window expires
     * independently of the Settings page. Pass (0, 0) to disable it early. */
    pxsys_status_t (*read_identity)(void* context, pxsys_bt_identity_t* identity);
    pxsys_status_t (*set_name)(void* context, const char* name);
    pxsys_status_t (*set_discoverable)(void* context, uint8_t transports, uint16_t seconds);
    /* One system-owned BLE link, independent of the Settings page lifetime. */
    pxsys_status_t (*connect)(void* context, const uint8_t address[6], uint8_t address_type);
    pxsys_status_t (*disconnect)(void* context);
} pxsys_bt_provider_t;

#ifdef __cplusplus
}
#endif
#endif

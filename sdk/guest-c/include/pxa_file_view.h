#ifndef PXA_GUEST_FILE_VIEW_H
#define PXA_GUEST_FILE_VIEW_H

#include "pxa_fs_roots.h"

#define PXA_SYSTEM_FILE_VIEW_EVENT UINT16_C(0x8006)

typedef struct {
    pxa_fs_at_result_t file;
    const char *name;
    size_t name_size;
} pxa_file_view_t;

/* Name is borrowed until the event callback returns. On success the app
 * owns a read-only file handle and closes it with pxa_fs_close(). */
static inline int pxa_file_view_parse(const pxa_event_t *event, pxa_file_view_t *out) {
    if (!event || !out || event->service != PXA_SERVICE_SYSTEM || event->token ||
        event->opcode != PXA_SYSTEM_FILE_VIEW_EVENT || !event->payload ||
        event->payload_size < 4u)
        return 0;
    pxa_zero(out, sizeof(*out));
    const uint8_t *payload = event->payload;
    out->file.status = (int32_t)pxa_load_u32(payload);
    if (out->file.status != PXA_STATUS_OK) return event->payload_size == 4u;
    if (event->payload_size <= 20u || event->payload_size > 212u) return 0;
    out->file.handle = pxa_load_u64(payload + 4u);
    out->file.size = pxa_load_u64(payload + 12u);
    out->file.kind = PXA_FS_KIND_REGULAR;
    out->file.features = PXA_FS_FILE_FEATURE_READ_AT;
    out->name = (const char *)payload + 20u;
    out->name_size = event->payload_size - 20u;
    return (out->file.handle >> 32) != 0;
}

#endif

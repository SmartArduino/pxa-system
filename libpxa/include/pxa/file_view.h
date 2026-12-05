#ifndef PXA_FILE_VIEW_H
#define PXA_FILE_VIEW_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define PXA_FILE_VIEW_PATH_BYTES 512u
#define PXA_FILE_VIEW_NAME_BYTES 192u
/* Host-internal VIEW arguments may pin a public path to its current mount.
 * Unscoped native browser messages retain the original raw path encoding. */
#define PXA_FILE_VIEW_SCOPED_PREFIX 9u
static inline int pxa_file_view_valid_source(const uint8_t *p,size_t size) {
    if (!p || !size) return 0;
    if (!p[0]) {
        if (size<=PXA_FILE_VIEW_SCOPED_PREFIX || !memcmp(p+1,"\0\0\0\0\0\0\0",8)) return 0;
        p+=PXA_FILE_VIEW_SCOPED_PREFIX;
        size-=PXA_FILE_VIEW_SCOPED_PREFIX;
    }
    return size>=2 && size<PXA_FILE_VIEW_PATH_BYTES && p[0]=='/' && !memchr(p,0,size);
}
#define PXA_SYSTEM_FILE_VIEW_EVENT UINT16_C(0x8006)
/* Little endian: status (i32), handle (u64), size (u64), UTF-8 display name.
 * A failed open includes only the status. No directory grant is transferred. */
#define PXA_FILE_VIEW_RESULT_BYTES 20u

#endif

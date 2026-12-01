#ifndef PXA_FILE_VIEW_H
#define PXA_FILE_VIEW_H

#include <stdint.h>

#define PXA_FILE_VIEW_PATH_BYTES 512u
#define PXA_FILE_VIEW_NAME_BYTES 192u
#define PXA_SYSTEM_FILE_VIEW_EVENT UINT16_C(0x8006)
/* Little endian: status (i32), handle (u64), size (u64), UTF-8 display name.
 * A failed open includes only the status. No directory grant is transferred. */
#define PXA_FILE_VIEW_RESULT_BYTES 20u

#endif

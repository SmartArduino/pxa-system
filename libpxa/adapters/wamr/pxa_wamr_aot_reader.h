#ifndef PXA_WAMR_AOT_READER_H
#define PXA_WAMR_AOT_READER_H

#include "pxa/wamr/pxa_wamr_engine.h"
#include "wasm_export.h"

/* Internal loader bridge. Ordinary six-section AOT needs no retained source
 * allocation. For custom sections, release partial loads and return buffered=1
 * so the caller can use the existing loader with an owned source buffer. */
pxa_status_t pxa_wamr_read_exact(pxa_wamr_artifact_reader_t *reader,
                                uint64_t offset, uint8_t *output, size_t size);
pxa_status_t pxa_wamr_read_aot(pxa_wamr_artifact_reader_t *reader,
                              const uint8_t file_header[8],
                              wasm_module_t *module, int *buffered,
                              int pinned, uint32_t host_heap_size, char *error, uint32_t error_size);
#endif

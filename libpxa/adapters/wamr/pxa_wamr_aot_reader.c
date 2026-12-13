#include "pxa_wamr_aot_reader.h"

#include <stdio.h>
#include <string.h>

/* WAMR's platform mapping contract, including the Xtensa I/D-bus aliases. */
#include "platform_api_vmcore.h"
#if (defined(ESP_PLATFORM) && defined(WASM_LINEAR_MEMORY_RESERVE_MAX) \
     && WASM_LINEAR_MEMORY_RESERVE_MAX != 0) || defined(PXA_WAMR_TEST_LOAD_MEMORY)
#include "pxa_wamr_load_memory.h"
#define LOAD_MEMORY_RESERVATION 1
#endif
#if WASM_ENABLE_AOT != 0
#include "aot_runtime.h"
#endif

#define READ_CHUNK ((size_t)16384)

void *pxa_wamr_aot_temporary_allocate(size_t bytes) {
#ifdef LOAD_MEMORY_RESERVATION
    void *memory = pxa_wamr_load_memory_scratch(bytes);
    if (memory) memset(memory, 0, bytes);
    return memory;
#else
    (void)bytes;return NULL;
#endif
}
int pxa_wamr_aot_temporary_release(void *pointer) {
#ifdef LOAD_MEMORY_RESERVATION
    return pxa_wamr_load_memory_release(pointer);
#else
    (void)pointer;return 0;
#endif
}

pxa_status_t pxa_wamr_read_exact(pxa_wamr_artifact_reader_t *reader,
                                uint64_t offset, uint8_t *output, size_t size) {
    if (offset > reader->size || size > reader->size - offset)
        return PXA_STATUS_IO_ERROR;
    while (size) {
        size_t requested = size < READ_CHUNK ? size : READ_CHUNK, count = 0;
        /* A section can start mid-sector. End the first bulk request at a
         * file boundary so FAT can read whole clusters on subsequent calls. */
        if (size > READ_CHUNK) requested -= (size_t)(offset % READ_CHUNK);
        pxa_status_t status = reader->read_at(reader->context, offset, output,
                                             requested, &count);
        if (status != PXA_STATUS_OK) return status;
        if (!count || count > requested) return PXA_STATUS_IO_ERROR;
        output += count; offset += count; size -= count;
    }
    return PXA_STATUS_OK;
}

#if WASM_ENABLE_AOT != 0
static uint32_t u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

pxa_status_t pxa_wamr_read_aot(pxa_wamr_artifact_reader_t *reader,
                              const uint8_t file_header[8],
                              wasm_module_t *module, int *buffered,
                              int pinned, uint32_t host_heap_size, char *error, uint32_t error_size) {
    enum { SECTION_COUNT = AOT_SECTION_TYPE_RELOCATION + 1 };
    aot_section_t sections[SECTION_COUNT] = {{0}};
    _Alignas(8) uint8_t header[64];
    uint64_t offset = sizeof(header);
    unsigned count = 1;
    pxa_status_t status = PXA_STATUS_UNSUPPORTED;
    const aot_section_t *failed_section = NULL;
    int reserved = 0;
    (void)pinned;(void)host_heap_size;(void)reserved;
#if defined(__APPLE__)
    bool code_writable = false;
#endif
    *module = NULL; *buffered = 0;
    if (reader->size < sizeof(header) || reader->size > UINT32_MAX)
        goto done;
    memcpy(header, file_header, 8);
    status = pxa_wamr_read_exact(reader, 8, header + 8, sizeof(header) - 8);
    if (status != PXA_STATUS_OK) goto done;
    if (wasm_runtime_is_xip_file(header, sizeof(header))) {
        if (error_size) snprintf(error, error_size, "XIP is unsupported; build ordinary AOT");
        status = PXA_STATUS_UNSUPPORTED;
        goto done;
    }
    if (memcmp(header, "\0aot", 4) || u32(header + 4) != AOT_CURRENT_VERSION ||
        u32(header + 8) != AOT_SECTION_TYPE_TARGET_INFO || u32(header + 12) != 48) {
        status = PXA_STATUS_UNSUPPORTED;
        goto done;
    }
    /* The first read already includes the complete TARGET_INFO. Keep the
     * remaining reads sequential, including the alignment before each
     * section header. FAT can walk the cluster chain again on a seek. */
    sections[0].section_body = header + 16;
    sections[0].section_body_size = 48;
#if defined(__APPLE__)
    os_thread_jit_write_protect_np(false);
    code_writable = true;
#endif
    while (offset < reader->size) {
        uint8_t metadata[11];
        const size_t padding = (4u - (offset & 3u)) & 3u;
        status = pxa_wamr_read_exact(reader, offset, metadata, padding + 8);
        if (status != PXA_STATUS_OK) goto done;
        uint32_t type = u32(metadata + padding), size = u32(metadata + padding + 4);
        offset += padding + 8;
        if (size > reader->size - offset) { status = PXA_STATUS_IO_ERROR; goto done; }
        if (type == AOT_SECTION_TYPE_CUSTOM) { *buffered = 1; goto done; }
        if (count >= SECTION_COUNT || type != count) { status = PXA_STATUS_UNSUPPORTED; goto done; }

        aot_section_t *section = &sections[count++];
        const uint64_t body_offset = offset;
        offset += size;
        if (failed_section) continue;
        section->section_type = (int)type;
        section->section_body_size = size;
        uint8_t memory[24];
        size_t prefix_size = 0;
#ifdef LOAD_MEMORY_RESERVATION
        /* Only a placement hint. WAMR validates the whole INIT_DATA section.
         * Include the prefix in that section without reading it again. */
        if (type == AOT_SECTION_TYPE_INIT_DATA && pinned && size >= sizeof(memory)) {
            status = pxa_wamr_read_exact(reader, body_offset, memory, sizeof(memory));
            if (status != PXA_STATUS_OK) goto done;
            prefix_size = sizeof(memory);
            uint32_t page_bytes = u32(memory + 12);
            uint32_t initial = u32(memory + 16), maximum = u32(memory + 20);
            int fixed_page = initial == 1 && maximum == 1;
            if (u32(memory) == 0 && u32(memory + 4) == 1 && u32(memory + 8) == 1
                && page_bytes && (page_bytes == 65536 || fixed_page) && initial <= maximum) {
                uint64_t bytes = (uint64_t)maximum * page_bytes;
                if (fixed_page) {
                    /* A collapsed page can include the aligned Host heap. */
                    uint64_t heap = ((uint64_t)host_heap_size + 7) & ~(uint64_t)7;
                    if (heap > APP_HEAP_SIZE_MAX) heap = APP_HEAP_SIZE_MAX;
                    bytes += heap;
                }
                if (bytes && bytes <= UINT32_MAX && bytes <= SIZE_MAX)
                    reserved = pxa_wamr_load_memory_begin((size_t)bytes);
            }
        }
#endif
        if (type == AOT_SECTION_TYPE_TEXT) {
            if (size < 4) { status = PXA_STATUS_UNSUPPORTED; goto done; }
            uint64_t mapped = ((uint64_t)size + aot_get_plt_table_size() + 3) & ~(uint64_t)3;
            if (mapped >= UINT32_MAX) { status = PXA_STATUS_RESOURCE_LIMIT; goto done; }
            section->section_body = os_mmap(NULL, (uint32_t)mapped,
                MMAP_PROT_READ | MMAP_PROT_WRITE | MMAP_PROT_EXEC,
                MMAP_MAP_32BIT, os_get_invalid_handle());
            if (!section->section_body)
                section->section_body = os_mmap(NULL, (uint32_t)mapped,
                    MMAP_PROT_READ | MMAP_PROT_WRITE | MMAP_PROT_EXEC,
                    MMAP_MAP_NONE, os_get_invalid_handle());
            if (section->section_body == (void *)-1) section->section_body = NULL;
            section->section_body_size = (uint32_t)mapped;
        } else {
            void *scratch = NULL;
#ifdef LOAD_MEMORY_RESERVATION
            if (reserved) scratch = pxa_wamr_load_memory_scratch(size ? size : 1);
#endif
            section->section_body = scratch ? scratch : wasm_runtime_malloc(size ? size : 1);
        }
        if (!section->section_body) {
            /* A later custom section may still work with the buffered
             * loader. Examine only the remaining headers on this path. */
            failed_section = section;
            continue;
        }
        uint8_t *destination = section->section_body;
#if WASM_MEM_DUAL_BUS_MIRROR != 0 || WASM_MEM_INTERNAL_DUAL_BUS_MIRROR != 0
        if (type == AOT_SECTION_TYPE_TEXT) destination = os_get_dbus_mirror(destination);
#endif
        if (!destination) { status = PXA_STATUS_INTERNAL; goto done; }
        if (prefix_size) memcpy(destination, memory, prefix_size);
        status = pxa_wamr_read_exact(reader, body_offset + prefix_size,
                                    destination + prefix_size, size - prefix_size);
        if (status != PXA_STATUS_OK) goto done;
        if (type == AOT_SECTION_TYPE_TEXT) {
            if (u32(destination) > size - 4) { status = PXA_STATUS_UNSUPPORTED; goto done; }
            memset(destination + size, 0, section->section_body_size - size);
            /* S31's single-address PSRAM mapping lets WAMR read and relocate
             * TEXT through the data address before the final instruction
             * cache sync in aot_load_from_sections(). */
#if !defined(CONFIG_IDF_TARGET_ESP32S31) || WASM_MEM_EXEC_IN_PSRAM == 0 \
    || WASM_MEM_DUAL_BUS_MIRROR != 0 || WASM_MEM_INTERNAL_DUAL_BUS_MIRROR != 0
            os_dcache_flush();
            os_icache_flush(section->section_body, section->section_body_size);
#endif
        }
        sections[count - 2].next = section;
    }
    if (count != SECTION_COUNT) { status = PXA_STATUS_UNSUPPORTED; goto done; }
    if (failed_section) {
        if (error_size) snprintf(error, error_size, "AOT allocation failed: section=%u bytes=%u pinned=%d",
            (unsigned)failed_section->section_type, (unsigned)failed_section->section_body_size, reserved);
        status = PXA_STATUS_RESOURCE_LIMIT;
        goto done;
    }
    /* The patched section API consumes TEXT on both success and failure,
     * clones initial data before returning, and flushes the instruction cache.
     * Other section buffers remain ours and are promptly discarded. */
    *module = wasm_runtime_load_from_sections(sections, true, error, error_size);
    sections[2].section_body = NULL;
    status = *module ? PXA_STATUS_OK : PXA_STATUS_UNSUPPORTED;
done:
#if defined(__APPLE__)
    if (code_writable) os_thread_jit_write_protect_np(true);
#endif
    for (unsigned i = 1; i < SECTION_COUNT; ++i) {
        if (!sections[i].section_body) continue;
        if (i == AOT_SECTION_TYPE_TEXT)
            os_munmap(sections[i].section_body, sections[i].section_body_size);
        else {
#ifdef LOAD_MEMORY_RESERVATION
            if (reserved && pxa_wamr_load_memory_release(sections[i].section_body)) continue;
#endif
            wasm_runtime_free(sections[i].section_body);
        }
    }
#ifdef LOAD_MEMORY_RESERVATION
    if (reserved && (status != PXA_STATUS_OK || *buffered))
        pxa_wamr_load_memory_end();
#endif
    if (status != PXA_STATUS_OK && error_size && !*error)
        snprintf(error, error_size, "AOT reader failed: status=%d", (int)status);
    return status;
}
#else
pxa_status_t pxa_wamr_read_aot(pxa_wamr_artifact_reader_t *reader,
                              const uint8_t file_header[8],
                              wasm_module_t *module, int *buffered,
                              int pinned, uint32_t host_heap_size, char *error, uint32_t error_size) {
    (void)reader;(void)file_header;(void)pinned;(void)host_heap_size;
    *module = NULL; *buffered = 0;
    if (error_size) snprintf(error, error_size, "AOT support is disabled");
    return PXA_STATUS_UNSUPPORTED;
}
#endif

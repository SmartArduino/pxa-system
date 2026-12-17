/*
 * Copyright (C) 2019 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Project-owned ESP-IDF memory mapping implementation for WAMR. AOT text is
 * allocated in PSRAM and separately mapped into the instruction bus through
 * the public ESP-IDF MMU API.
 */

#include "platform_api_vmcore.h"
#include "platform_api_extension.h"
#include "pxa_wamr_load_memory.h"
#include "esp_heap_caps.h"
#ifdef ESP_PLATFORM
#include "esp_log.h"
#endif
#if (WASM_MEM_EXEC_IN_PSRAM != 0)
#include "esp_cache.h"
#include "esp_err.h"
#include "esp_memory_utils.h"
#endif
#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
#include "esp_cache.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mmu_map.h"
#include "soc/ext_mem_defs.h"
#include "pxa_code_pages.h"

#define PXA_WAMR_MEMMAP_TAG "PXA_WAMR_MEMMAP"
#define PXA_EXT_ICACHE_LINE_SIZE 32U
#define PXA_EXT_DCACHE_LINE_SIZE 64U

#define in_ibus_ext(addr) \
    (((uintptr_t)(addr) >= SOC_IRAM0_CACHE_ADDRESS_LOW) && \
     ((uintptr_t)(addr) < SOC_IRAM0_CACHE_ADDRESS_HIGH))
#endif

/* One transaction per runtime owner thread. Other Host/Guest threads cannot
 * consume the reserved mapping while the loader builds permanent AOT data. */
#if defined(CONFIG_CACHE_L2_CACHE_LINE_SIZE) && CONFIG_CACHE_L2_CACHE_LINE_SIZE > 64
#define PXA_WAMR_LINEAR_ALIGNMENT CONFIG_CACHE_L2_CACHE_LINE_SIZE
#else
#define PXA_WAMR_LINEAR_ALIGNMENT 64u
#endif

#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
#define PXA_WAMR_DATA_CAPS MALLOC_CAP_SPIRAM
#else
#define PXA_WAMR_DATA_CAPS MALLOC_CAP_8BIT
#endif
#define PXA_WAMR_DATA_OVERHEAD (PXA_WAMR_LINEAR_ALIGNMENT - 1u + sizeof(uintptr_t))

#if defined(CONFIG_IDF_TARGET_ESP32S31) && CONFIG_SPIRAM
#define PXA_S31_SCATTER 1
#include "pxa_s31_pages.h"
#else
#define PXA_S31_SCATTER 0
#endif

static uint8_t *
aligned_data(void *origin)
{
    uintptr_t first = (uintptr_t)origin + sizeof(uintptr_t);
    return (uint8_t *)((first + PXA_WAMR_LINEAR_ALIGNMENT - 1u)
                       & ~(uintptr_t)(PXA_WAMR_LINEAR_ALIGNMENT - 1u));
}

static __thread size_t failed_mapping_bytes, failed_mapping_largest;

size_t
pxa_wamr_load_memory_failed_mapping(size_t *largest_block)
{
    *largest_block = failed_mapping_largest;
    return failed_mapping_bytes;
}

static __thread struct {
    void *memory;
    size_t bytes, used;
    unsigned leases;
    bool ready, adopted;
} load_memory;

void *
os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file)
{
    if (size == 0 || size > SIZE_MAX - PXA_WAMR_DATA_OVERHEAD) {
        return NULL;
    }
    if (!(prot & MMAP_PROT_EXEC) && load_memory.memory && load_memory.ready
        && !load_memory.adopted) {
        if (size <= load_memory.bytes) {
            load_memory.adopted = true;
            /* The original mapping was zero-filled. Only the monotonically
             * allocated scratch prefix was visible to the loader. Clear the
             * entire high-water mark (including alignment gaps and any
             * reserved tail used by a larger scratch lease). */
            if (load_memory.used)
                memset(load_memory.memory, 0, load_memory.used);
#ifdef ESP_PLATFORM
            ESP_LOGI("PxaWamrMap", "pinned mapping adopted: bytes=%u scratch=%u",
                     (unsigned)size, (unsigned)load_memory.used);
#endif
            return load_memory.memory;
        }
        /* A validated mapping larger than the placement hint must use the
         * normal path. A smaller one can retain the bounded reservation. */
        pxa_wamr_load_memory_end();
    }
    if (prot & MMAP_PROT_EXEC) {
#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
        const size_t page_size = CONFIG_MMU_PAGE_SIZE;
        size_t map_size;
        void *dbus_code;
        void *ibus_code = NULL;
        esp_paddr_t paddr;
        mmu_target_t target;

        if (size == 0 || size > SIZE_MAX - (page_size - 1U)) {
            return NULL;
        }
        map_size = (size + page_size - 1U) & ~(page_size - 1U);

        dbus_code = pxa_alloc_code_pages(page_size, map_size);
        if (!dbus_code) {
            ESP_LOGE(PXA_WAMR_MEMMAP_TAG,
                     "AOT code allocation failed: map=%u free=%u largest=%u",
                     (unsigned)map_size, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
            return NULL;
        }

        esp_err_t status = esp_mmu_vaddr_to_paddr(dbus_code, &paddr, &target);
        if (status == ESP_OK && (target != MMU_TARGET_PSRAM0 || paddr % page_size))
            status = ESP_ERR_INVALID_ARG;
        if (status == ESP_OK)
            status = esp_mmu_map(paddr, map_size, target, MMU_MEM_CAP_EXEC,
                                 ESP_MMU_MMAP_FLAG_PADDR_SHARED, &ibus_code);
        if (status != ESP_OK) {
            ESP_LOGE(PXA_WAMR_MEMMAP_TAG, "AOT code mapping failed: map=%u err=%s",
                     (unsigned)map_size, esp_err_to_name(status));
            heap_caps_free(dbus_code);
            return NULL;
        }
        memset(dbus_code, 0, map_size);
        ESP_LOGI(PXA_WAMR_MEMMAP_TAG,
                 "AOT mapped: ibus=%p dbus=%p request=%u map=%u alloc=%u free_psram=%u",
                 ibus_code, dbus_code, (unsigned)size, (unsigned)map_size,
                 (unsigned)map_size,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        return ibus_code;
#else
#if (WASM_MEM_EXEC_IN_PSRAM != 0)
        uint32_t mem_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#else
        uint32_t mem_caps = MALLOC_CAP_EXEC;
#endif
#if PXA_S31_SCATTER && WASM_MEM_EXEC_IN_PSRAM
        /* Keep the inexpensive heap path for small, contiguous code. A
         * successful linear reservation can leave enough free PSRAM for
         * TEXT in total but no single hole large enough to hold it. */
        if (size > PXA_S31_RUN_LIMIT)
            return pxa_s31_map_pages(size, true);
#endif
        void *buf_origin =
            heap_caps_malloc(size + 4 + sizeof(uintptr_t), mem_caps);
#if PXA_S31_SCATTER && WASM_MEM_EXEC_IN_PSRAM
        if (!buf_origin) return pxa_s31_map_pages(size, true);
#endif
        if (!buf_origin) {
#ifdef ESP_PLATFORM
            ESP_LOGE("PxaWamrMap", "code allocation failed: bytes=%u free=%u largest=%u",
                     (unsigned)size, (unsigned)heap_caps_get_free_size(mem_caps),
                     (unsigned)heap_caps_get_largest_free_block(mem_caps));
#endif
            return NULL;
        }
        void *buf_fixed = (uint8_t *)buf_origin + sizeof(void *);
        if ((uintptr_t)buf_fixed & (uintptr_t)0x7) {
            buf_fixed = (void *)((uintptr_t)((uint8_t *)buf_fixed + 4)
                                 & ~(uintptr_t)7);
        }

        uintptr_t *addr_field = (uintptr_t *)buf_fixed - 1;
        *addr_field = (uintptr_t)buf_origin;
        memset(buf_fixed, 0, size);
        return buf_fixed;
#endif
    }
    else {
#if PXA_S31_SCATTER
        if (size > PXA_S31_RUN_LIMIT) {
            void *data = pxa_s31_map_pages(size, false);
            if (!data) {
                failed_mapping_bytes = size;
                failed_mapping_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
            }
            return data;
        }
#endif
        void *buf_origin = heap_caps_malloc(size + PXA_WAMR_DATA_OVERHEAD,
                                           PXA_WAMR_DATA_CAPS);
#if PXA_S31_SCATTER
        if (!buf_origin && size >= CONFIG_MMU_PAGE_SIZE) {
            void *data = pxa_s31_map_pages(size, false);
            if (data) return data;
        }
#endif
        if (!buf_origin) {
            failed_mapping_bytes = size;
            failed_mapping_largest = heap_caps_get_largest_free_block(PXA_WAMR_DATA_CAPS);
#ifdef ESP_PLATFORM
            ESP_LOGE("PxaWamrMap", "data allocation failed: bytes=%u free=%u largest=%u",
                     (unsigned)size, (unsigned)heap_caps_get_free_size(PXA_WAMR_DATA_CAPS),
                     (unsigned)failed_mapping_largest);
#endif
            return NULL;
        }

        /* Host workers partition byte-priority and RGB565 planes together.
         * Virtual alignment must survive translation to native cache lines. */
        void *buf_fixed = aligned_data(buf_origin);

        uintptr_t *addr_field = (uintptr_t *)buf_fixed - 1;
        *addr_field = (uintptr_t)buf_origin;

        memset(buf_fixed, 0, size);
        return buf_fixed;
    }
}

int
pxa_wamr_load_memory_begin(size_t bytes)
{
    if (load_memory.memory || bytes == 0) return 0;
    void *memory = os_mmap(NULL, bytes, MMAP_PROT_READ | MMAP_PROT_WRITE,
                           MMAP_MAP_NONE, os_get_invalid_handle());
    if (!memory) return 0;
    load_memory.memory = memory;
    load_memory.bytes = bytes;
#ifdef ESP_PLATFORM
    ESP_LOGI("PxaWamrMap", "pinned mapping reserved before AOT: bytes=%u", (unsigned)bytes);
#endif
    return 1;
}

void *
pxa_wamr_load_memory_scratch(size_t bytes)
{
    if (!load_memory.memory || load_memory.ready || load_memory.adopted
        || bytes == 0 || load_memory.used > SIZE_MAX - 15) return NULL;
    size_t pad = (16 - (((uintptr_t)load_memory.memory + load_memory.used) & 15)) & 15;
    size_t at = load_memory.used + pad;
    if (at > load_memory.bytes || bytes > load_memory.bytes - at) return NULL;
    load_memory.used = at + bytes;
    ++load_memory.leases;
    return (uint8_t *)load_memory.memory + at;
}

int
pxa_wamr_load_memory_release(void *pointer)
{
    uintptr_t at = (uintptr_t)pointer, base = (uintptr_t)load_memory.memory;
    if (!load_memory.memory || at < base || at - base >= load_memory.bytes)
        return 0;
    if (!load_memory.leases) return 0;
    --load_memory.leases;
    return 1;
}

void
pxa_wamr_load_memory_ready(void)
{
    failed_mapping_bytes = 0;
    failed_mapping_largest = 0;
    if (load_memory.memory && !load_memory.leases) load_memory.ready = true;
}

void
pxa_wamr_load_memory_end(void)
{
    void *memory = load_memory.memory;
    size_t bytes = load_memory.bytes;
    bool adopted = load_memory.adopted;
    memset(&load_memory, 0, sizeof(load_memory));
    if (memory && !adopted) os_munmap(memory, bytes);
}

void *
os_mremap(void *old_addr, size_t old_size, size_t new_size)
{
    if (old_addr != NULL && new_size > old_size) {
        if (new_size > SIZE_MAX - PXA_WAMR_DATA_OVERHEAD) return NULL;
#if PXA_S31_SCATTER
        pxa_s31_map_t *map = pxa_s31_mapping(old_addr);
        if (map) {
            if (new_size > map->capacity) return os_mremap_slow(old_addr, old_size, new_size);
            memset((uint8_t *)old_addr + old_size, 0, new_size - old_size);
            return old_addr;
        }
        if (new_size > PXA_S31_RUN_LIMIT)
            return os_mremap_slow(old_addr, old_size, new_size);
#endif
        /* Preserve AF07's reservation contract. Surface consumers retain
         * native pointers into pinned Guest memory across memory.grow. */
        void *origin = (void *)*((uintptr_t *)old_addr - 1);
        const size_t offset = (size_t)((uintptr_t)old_addr - (uintptr_t)origin);
        const size_t capacity = heap_caps_get_allocated_size(origin);
        if (offset <= capacity && new_size <= capacity - offset) {
            memset((uint8_t *)old_addr + old_size, 0, new_size - old_size);
            return old_addr;
        }
        /* WAMR grows only data mappings. Let the ESP heap extend the block
         * into adjacent free space before attempting to relocate it. */
        uint8_t *resized = heap_caps_realloc(origin, new_size + PXA_WAMR_DATA_OVERHEAD,
                                             PXA_WAMR_DATA_CAPS);
        if (!resized) return NULL;
        uint8_t *data = aligned_data(resized);
        /* realloc preserves the old raw layout. A different cache-line
         * residue at the new address shifts the aligned payload. */
        if (data != resized + offset) memmove(data, resized + offset, old_size);
        ((uintptr_t *)data)[-1] = (uintptr_t)resized;
        memset(data + old_size, 0, new_size - old_size);
        return data;
    }
    return os_mremap_slow(old_addr, old_size, new_size);
}

void
os_munmap(void *addr, size_t size)
{
    void *ptr = addr;

#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
    if (in_ibus_ext(ptr)) {
        void *dbus_ptr = os_get_dbus_mirror(ptr);
        esp_err_t unmap_status;
        size_t free_psram_before;
        size_t free_psram_after;
        int free_psram_delta;

        if (dbus_ptr == NULL) {
            ESP_LOGE(PXA_WAMR_MEMMAP_TAG,
                     "AOT unmap lost D-Bus mirror: ibus=%p size=%u; retaining PSRAM",
                     ptr, (unsigned)size);
            return;
        }

        unmap_status = esp_mmu_unmap(ptr);
        if (unmap_status != ESP_OK) {
            ESP_LOGE(PXA_WAMR_MEMMAP_TAG,
                     "AOT unmap failed: ibus=%p dbus=%p size=%u err=%s; retaining PSRAM",
                     ptr, dbus_ptr, (unsigned)size,
                     esp_err_to_name(unmap_status));
            return;
        }
        ptr = dbus_ptr;
        free_psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        heap_caps_free(ptr);
        free_psram_after = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        free_psram_delta = free_psram_after >= free_psram_before
                               ? (int)(free_psram_after - free_psram_before)
                               : -(int)(free_psram_before - free_psram_after);
        ESP_LOGI(PXA_WAMR_MEMMAP_TAG,
                 "AOT released: ibus=%p dbus=%p size=%u free_psram=%u->%u delta=%d",
                 addr, dbus_ptr, (unsigned)size, (unsigned)free_psram_before,
                 (unsigned)free_psram_after, free_psram_delta);
        return;
    }
#endif
#if PXA_S31_SCATTER
    pxa_s31_map_t *map = ptr ? pxa_s31_mapping(ptr) : NULL;
    if (map) {
        pxa_s31_unmap(map);
        return;
    }
#endif
    os_free(ptr);
}

int
os_mprotect(void *addr, size_t size, int prot)
{
    return 0;
}

void
os_dcache_flush(void)
{}

void
os_icache_flush(void *start, size_t len)
{
#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
    if (start == NULL || len == 0) {
        return;
    }

    const uintptr_t ibus_begin =
        (uintptr_t)start & ~(PXA_EXT_ICACHE_LINE_SIZE - 1U);
    const uintptr_t ibus_end =
        ((uintptr_t)start + len + PXA_EXT_ICACHE_LINE_SIZE - 1U) &
        ~(PXA_EXT_ICACHE_LINE_SIZE - 1U);
    if (ibus_end > ibus_begin) {
        const uintptr_t dbus_code =
            (uintptr_t)os_get_dbus_mirror((void *)ibus_begin);
        if (dbus_code == 0) {
            return;
        }
        const uintptr_t dbus_begin =
            dbus_code & ~(PXA_EXT_DCACHE_LINE_SIZE - 1U);
        const uintptr_t dbus_end =
            (dbus_code + (ibus_end - ibus_begin)
             + PXA_EXT_DCACHE_LINE_SIZE - 1U) &
            ~(PXA_EXT_DCACHE_LINE_SIZE - 1U);

        if (dbus_end > dbus_begin) {
            (void)esp_cache_msync((void *)dbus_begin, dbus_end - dbus_begin,
                                  ESP_CACHE_MSYNC_FLAG_DIR_C2M);
        }
        (void)esp_cache_msync((void *)ibus_begin, ibus_end - ibus_begin,
                              ESP_CACHE_MSYNC_FLAG_DIR_M2C |
                                  ESP_CACHE_MSYNC_FLAG_TYPE_INST);
    }
#else
#if (WASM_MEM_EXEC_IN_PSRAM != 0)
    if (start == NULL || len == 0) return;
    if (esp_ptr_external_ram(start)) {
        /* S31 has distinct data and instruction caches even though PSRAM
         * shares one virtual address. fence.i alone does not write back the
         * relocated AOT bytes: instruction fetch can see the original zeros.
         * Publish the dirty data lines before the local instruction fence.
         * Guest threads are pinned to the runtime core by espidf_thread.c. */
        const size_t line = esp_cache_get_line_size_by_addr(start);
        if (line != 0) {
            const uintptr_t first = (uintptr_t)start & ~(uintptr_t)(line - 1U);
            const uintptr_t last = ((uintptr_t)start + len + line - 1U) &
                                   ~(uintptr_t)(line - 1U);
            ESP_ERROR_CHECK(esp_cache_msync((void *)first, last - first,
                ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA));
        }
    }
#if PXA_S31_SCATTER
    else if ((uintptr_t)start >= SOC_EXTRAM_LOW && (uintptr_t)start < SOC_EXTRAM_HIGH) {
        /* Dynamic MMU aliases are outside the boot heap, so IDF reports
         * neither external RAM nor a cache line size for these pointers. */
        ESP_ERROR_CHECK(esp_cache_msync(start, len, ESP_CACHE_MSYNC_FLAG_DIR_C2M |
            ESP_CACHE_MSYNC_FLAG_TYPE_DATA | ESP_CACHE_MSYNC_FLAG_UNALIGNED));
    }
#endif
    __builtin___clear_cache((char *)start, (char *)start + len);
#else
    (void)start;
    (void)len;
#endif
#endif
}

#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
void *
os_get_dbus_mirror(void *ibus)
{
    esp_paddr_t paddr;
    mmu_target_t target;
    void *dbus = NULL;

    if (in_ibus_ext(ibus)) {
        if (esp_mmu_vaddr_to_paddr(ibus, &paddr, &target) != ESP_OK
            || esp_mmu_paddr_to_vaddr(paddr, target, MMU_VADDR_DATA,
                                      &dbus) != ESP_OK) {
            return NULL;
        }
        return dbus;
    }
    return ibus;
}
#endif

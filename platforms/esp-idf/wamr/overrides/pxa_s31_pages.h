/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#pragma once

/* The S31 heap already maps each PSRAM page. Keep its allocations alive and
 * expose one contiguous CPU alias, without rearranging the heap or changing
 * any existing mappings. The original addresses are never used for I/O while
 * the alias is live. AOT text requests execution rights separately. */
#include "esp_cache.h"
#include "esp_mmu_map.h"

#define PXA_S31_RUN_LIMIT (2u * 1024u * 1024u)
#define PXA_S31_MAX_RUNS 32u

typedef struct {
    void *backing;
    void *alias;
    size_t bytes;
} pxa_s31_run_t;

typedef struct {
    size_t capacity;
    unsigned count;
    pxa_s31_run_t runs[PXA_S31_MAX_RUNS];
} pxa_s31_map_t;

/* Ordinary ESP WAMR mappings store a naturally aligned heap pointer here.
 * The tag identifies an owned scatter mapping even after loader handoff. */
static pxa_s31_map_t *
pxa_s31_mapping(void *ptr)
{
    const uintptr_t raw = ((uintptr_t *)ptr)[-1];
    return (raw & 1u) ? (pxa_s31_map_t *)(raw & ~(uintptr_t)1) : NULL;
}

static bool
pxa_s31_sync(void *addr, size_t bytes)
{
    return esp_cache_msync(addr, bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                           ESP_CACHE_MSYNC_FLAG_TYPE_DATA |
                           ESP_CACHE_MSYNC_FLAG_INVALIDATE) == ESP_OK;
}

static void
pxa_s31_unmap(pxa_s31_map_t *map)
{
    while (map->count) {
        pxa_s31_run_t *run = &map->runs[--map->count];
        /* Do not return pages to the heap if a dirty or live alias remains. */
        if (run->alias && (!pxa_s31_sync(run->alias, run->bytes) ||
                           esp_mmu_unmap(run->alias) != ESP_OK)) {
            ESP_LOGE("PxaWamrMap", "could not retire alias %p, retaining %u bytes",
                     run->alias, (unsigned)run->bytes);
            continue;
        }
        heap_caps_free(run->backing);
    }
    heap_caps_free(map);
}

static void *
pxa_s31_map_pages(size_t bytes, bool executable)
{
    const size_t page = CONFIG_MMU_PAGE_SIZE;
    const size_t prefix = PXA_WAMR_LINEAR_ALIGNMENT;
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    /* IDF rejects EXEC combined with WRITE or 8BIT. On S31 the instruction
     * and data buses share the same PSRAM virtual address, so relocation
     * still uses that address before os_icache_flush publishes the text. */
    const mmu_mem_caps_t access = MMU_MEM_CAP_READ | MMU_MEM_CAP_32BIT |
        (executable ? MMU_MEM_CAP_EXEC : (MMU_MEM_CAP_WRITE | MMU_MEM_CAP_8BIT));
    if (bytes > SIZE_MAX - prefix - (page - 1u)) return NULL;
    size_t remaining = (bytes + prefix + page - 1u) & ~(page - 1u);
    if (remaining > heap_caps_get_free_size(caps)) return NULL;
    pxa_s31_map_t *map = heap_caps_calloc(1, sizeof(*map), caps);
    if (!map) return NULL;
    map->capacity = remaining - prefix;
    uintptr_t next = 0;
    size_t largest = 0;
    while (remaining) {
        if (map->count == PXA_S31_MAX_RUNS) goto fail;
        pxa_s31_run_t *run = &map->runs[map->count];
        size_t n = remaining < PXA_S31_RUN_LIMIT ? remaining : PXA_S31_RUN_LIMIT;
        /* Aligned allocation also needs room for the allocator's header.
         * A reported largest block need not have a usable aligned start. */
        while (n && !(run->backing = heap_caps_aligned_alloc(page, n, caps)))
            n = (n / 2) & ~(page - 1u);
        if (!n) goto fail;
        run->bytes = n;
        ++map->count;
        if (n > largest) largest = n;
        esp_paddr_t physical;
        mmu_target_t target;
        if (esp_mmu_vaddr_to_paddr(run->backing, &physical, &target) != ESP_OK ||
            target != MMU_TARGET_PSRAM0 || physical % page) goto fail;
        /* Never assume a contiguous heap range is physically consecutive. */
        for (size_t off = page; off < n; off += page) {
            esp_paddr_t at;
            if (esp_mmu_vaddr_to_paddr((uint8_t *)run->backing + off, &at, &target) != ESP_OK ||
                target != MMU_TARGET_PSRAM0 || at != physical + off) goto fail;
        }
        if (!pxa_s31_sync(run->backing, n)) goto fail;
        void *alias = NULL;
        /* ESP_ERR_INVALID_STATE may supply someone else's pointer. Only
         * ESP_OK transfers ownership of a new virtual mapping. */
        if (esp_mmu_map(physical, n, target, access, ESP_MMU_MMAP_FLAG_PADDR_SHARED,
                        &alias) != ESP_OK) goto fail;
        run->alias = alias;
        if ((next && (uintptr_t)alias != next) || !alias) goto fail;
        next = (uintptr_t)alias + n;
        remaining -= n;
    }
    uint8_t *data = (uint8_t *)map->runs[0].alias + prefix;
    ((uintptr_t *)data)[-1] = (uintptr_t)map | 1u;
    memset(data, 0, bytes);
    ESP_LOGI("PxaWamrMap", "%s pages: bytes=%u runs=%u largest=%u",
             executable ? "AOT" : "linear",
             (unsigned)bytes, map->count, (unsigned)largest);
    return data;
fail:
    ESP_LOGE("PxaWamrMap", "%s pages failed: bytes=%u runs=%u remaining=%u",
             executable ? "AOT" : "linear",
             (unsigned)bytes, map->count, (unsigned)remaining);
    pxa_s31_unmap(map);
    return NULL;
}

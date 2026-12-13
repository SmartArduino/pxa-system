#pragma once

#include "esp_heap_caps.h"
#include <stdint.h>

static inline void *pxa_alloc_code_pages(size_t page_size, size_t map_size)
{
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    void *pages = heap_caps_aligned_alloc(page_size, map_size, caps);
    if (pages) return pages;

    void *prefix = heap_caps_aligned_alloc(page_size, map_size - page_size / 2, caps);
    if (prefix) {
        pages = heap_caps_realloc(prefix, map_size, caps);
        if (!pages) heap_caps_free(prefix);
    } else {
        pages = heap_caps_malloc(map_size, caps);
    }
    if ((uintptr_t)pages % page_size) {
        heap_caps_free(pages);
        return NULL;
    }
    return pages;
}

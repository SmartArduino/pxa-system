#pragma once
#include <stddef.h>
#define ESP_CACHE_MSYNC_FLAG_TYPE_DATA 1
#define ESP_CACHE_MSYNC_FLAG_DIR_C2M 2
#define ESP_CACHE_MSYNC_FLAG_INVALIDATE 4
int esp_cache_msync(void *, size_t, int);
#define ESP_CACHE_MSYNC_FLAG_UNALIGNED 8
static inline size_t esp_cache_get_line_size_by_addr(const void *p) { (void)p; return 0; }

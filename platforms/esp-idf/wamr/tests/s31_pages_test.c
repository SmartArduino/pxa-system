/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
#include "platform_api_vmcore.h"
#include "esp_heap_caps.h"
#include "esp_mmu_map.h"
#include "esp_cache.h"
#include "pxa_wamr_load_memory.h"
#include <assert.h>
#include <stdlib.h>

#define MB (1024u * 1024u)
#define PAGE CONFIG_MMU_PAGE_SIZE
#define CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
static _Alignas(PAGE) uint8_t window[13 * MB];
static struct run {
    uint8_t *heap, *alias;
    size_t size;
    bool clean;
} runs[40];
static unsigned count, maps, descriptors, published;
static bool fragmented_code;
static void *descriptor_stack[2];
static size_t text_offset;
uintptr_t mock_extram;
void os_icache_flush(void *, size_t);
static size_t limit, mapped;
static enum { OK, NO_HEAP, BAD_PAGE, NON_ADJACENT, FOREIGN_ALIAS, SYNC_ERROR } fault;

size_t heap_caps_get_free_size(unsigned caps) { assert(caps == CAPS); return 15 * MB; }
size_t heap_caps_get_largest_free_block(unsigned caps) { (void)caps; return limit; }
void *heap_caps_calloc(size_t n, size_t size, unsigned caps) {
    assert(caps == CAPS);
    assert(descriptors < 2);
    return descriptor_stack[descriptors++] = calloc(n, size);
}
void *heap_caps_malloc(size_t n, unsigned caps) {
    if (fragmented_code && caps == CAPS && n > limit) return NULL;
    assert(n <= 2 * MB + 256);
    return malloc(n);
}
void *heap_caps_aligned_alloc(size_t align, size_t n, unsigned caps) {
    assert(align == PAGE && n % PAGE == 0 && n <= 2 * MB && caps == CAPS);
    if (n > limit || (fault == NO_HEAP && count == 2)) return NULL;
    assert(count < 40);
    uint8_t *heap = aligned_alloc(PAGE, n);
    assert(heap);
    runs[count++] = (struct run){.heap=heap, .size=n};
    return heap;
}
void heap_caps_free(void *p) {
    if (count && runs[count - 1].heap == p) {
        assert(!runs[count - 1].alias);
        --count;
    } else {
        assert(descriptors && descriptor_stack[descriptors - 1] == p);
        --descriptors;
    }
    free(p);
}
int esp_mmu_vaddr_to_paddr(void *p, esp_paddr_t *physical, mmu_target_t *target) {
    struct run *r = runs + count - 1;
    size_t offset = (uintptr_t)p - (uintptr_t)r->heap;
    assert(offset < r->size && offset % PAGE == 0);
    *target = MMU_TARGET_PSRAM0;
    *physical = (40 - count) * 5 * MB + offset;
    if (fault == BAD_PAGE && count == 2 && offset == PAGE) *physical += PAGE;
    return ESP_OK;
}
int esp_cache_msync(void *p, size_t n, int flags) {
    struct run *r = runs + count - 1;
    if (flags & ESP_CACHE_MSYNC_FLAG_UNALIGNED) {
        assert(flags == (ESP_CACHE_MSYNC_FLAG_UNALIGNED | ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                         ESP_CACHE_MSYNC_FLAG_TYPE_DATA));
        assert(fragmented_code && p == window + text_offset + 64 && n == 818920);
        ++published;
        return ESP_OK;
    }
    assert(flags == (ESP_CACHE_MSYNC_FLAG_TYPE_DATA | ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                     ESP_CACHE_MSYNC_FLAG_INVALIDATE));
    assert(n == r->size && p == (r->alias ? r->alias : r->heap));
    if (!r->alias && fault == SYNC_ERROR && count == 2) return -1;
    r->clean = true;
    return ESP_OK;
}
int esp_mmu_map(esp_paddr_t physical, size_t n, mmu_target_t target, mmu_mem_caps_t caps,
                int flags, void **alias) {
    struct run *r = runs + count - 1;
    assert(physical == (40 - count) * 5 * MB && n == r->size && r->clean);
    assert(target == MMU_TARGET_PSRAM0 && flags == ESP_MMU_MMAP_FLAG_PADDR_SHARED);
    /* Mirror esp_mmu_map_virt's capability gate, including its W/X rule. */
    if ((caps & MMU_MEM_CAP_EXEC) && (caps & (MMU_MEM_CAP_WRITE | MMU_MEM_CAP_8BIT)))
        return -1;
    assert(caps == (MMU_MEM_CAP_READ | MMU_MEM_CAP_32BIT |
                    (fragmented_code ? MMU_MEM_CAP_EXEC : MMU_MEM_CAP_WRITE | MMU_MEM_CAP_8BIT)));
    if (count == 2 && fault == FOREIGN_ALIAS) { *alias = window; return -1; }
    assert(mapped + n <= sizeof(window));
    *alias = r->alias = window + mapped + (fault == NON_ADJACENT && count == 2 ? PAGE : 0);
    r->clean = false;
    mapped += n;
    ++maps;
    return ESP_OK;
}
int esp_mmu_unmap(void *p) {
    struct run *r = runs + count - 1;
    assert(r->alias == p && r->clean);
    mapped -= r->size;
    r->alias = NULL;
    --maps;
    return ESP_OK;
}
void *heap_caps_realloc(void *p, size_t n, unsigned caps) {
    (void)p; (void)n; (void)caps; abort();
}
size_t heap_caps_get_allocated_size(void *p) { (void)p; abort(); }
void os_free(void *p) { if (p) free((void *)((uintptr_t *)p)[-1]); }
void *os_mremap_slow(void *p, size_t n, size_t new_size) {
    (void)p; (void)n; (void)new_size;
    return NULL;
}
static void empty(void) { assert(!count && !maps && !mapped && !descriptors); }
int main(void) {
    const size_t n = 12 * MB;
    limit = MB;
    for (fault = NO_HEAP; fault <= SYNC_ERROR; ++fault) {
        assert(!pxa_wamr_load_memory_begin(n));
        empty();
    }
    fault = OK;
    limit = PAGE;
    assert(!pxa_wamr_load_memory_begin(n)); /* bounded metadata */
    empty();
    limit = MB;
    memset(window, 0xad, sizeof(window));
    assert(pxa_wamr_load_memory_begin(n) && count > 10);
    uint8_t *scratch = pxa_wamr_load_memory_scratch(MB + 8);
    assert(scratch);
    memset(scratch, 0xbe, MB + 8);
    assert(pxa_wamr_load_memory_release(scratch));
    pxa_wamr_load_memory_ready();
    uint8_t *p = os_mmap(NULL, 2 * MB, 0, 0, -1);
    assert(p == scratch && (uintptr_t)p % 64 == 0);
    pxa_wamr_load_memory_end();
    for (size_t i = 0; i < n; ++i) assert(!p[i]);
    memset(p, 0x5b, 2 * MB);
    assert(os_mremap(p, 2 * MB, n) == p && p[2 * MB - 1] == 0x5b && !p[2 * MB]);
    assert(!os_mremap(p, n, n + MB) && p[0] == 0x5b);
    os_munmap(p, n);
    empty();
    assert(pxa_wamr_load_memory_begin(n));
    pxa_wamr_load_memory_end(); /* abandoned loader */
    empty();
    p = os_mmap(NULL, 2 * MB, 0, 0, -1);
    assert(p && !count);
    os_munmap(p, 2 * MB);
    p = os_mmap(NULL, MB, MMAP_PROT_EXEC, 0, -1);
    assert(p && !count);
    os_munmap(p, MB);
    empty();
    /* An 800 KiB AOT text section can still fit after linear reservation
     * even though the largest remaining heap block is only 576 KiB. */
    limit = 4 * MB;
    assert(pxa_wamr_load_memory_begin(n));
    scratch = pxa_wamr_load_memory_scratch(273760);
    assert(scratch);
    memset(scratch, 0x45, 273760);
    text_offset = mapped;
    const unsigned data_runs = count;
    fragmented_code = true;
    limit = 576 * 1024;
    mock_extram = (uintptr_t)window;
    p = os_mmap(NULL, 818920, MMAP_PROT_EXEC, 0, -1);
    assert(p && count == data_runs + 2 && descriptors == 2);
    assert(scratch[0] == 0x45 && scratch[273759] == 0x45);
    assert(pxa_wamr_load_memory_release(scratch));
    pxa_wamr_load_memory_ready();
    assert(os_mmap(NULL, n, 0, 0, -1) == scratch && scratch[273759] == 0);
    pxa_wamr_load_memory_end();
    os_icache_flush(p, 818920);
    assert(published == 1);
    os_munmap(p, 818920);
    assert(count == data_runs && mapped == text_offset);
    os_munmap(scratch, n);
    empty();
    /* Actual S31 Red Alert data and text sizes. No full-size heap attempt. */
    fragmented_code = false;
    limit = 2 * MB;
    scratch = os_mmap(NULL, 9633792, 0, 0, -1);
    assert(scratch && count == 5);
    fragmented_code = true;
    p = os_mmap(NULL, 2409452, MMAP_PROT_EXEC, 0, -1);
    assert(p && count == 7);
    os_munmap(p, 2409452);
    os_munmap(scratch, 9633792);
    empty();
    puts("S31 scatter: fragmented AOT mapping and instruction publication passed");
    puts("S31 scatter: fragmentation, ownership, cache handoff, growth and rollback passed");
}

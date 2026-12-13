#include "../overrides/pxa_code_pages.h"
#include <assert.h>

enum { PAGE = 65536, CAPS = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT };
static _Alignas(PAGE) uint8_t pool[PAGE * 16];
static size_t request, available;
static void *live;
static int fail_growth, move_growth, unaligned;

void *heap_caps_aligned_alloc(size_t alignment, size_t bytes, unsigned caps) {
    assert(!live && alignment == PAGE && caps == CAPS);
    if (bytes + PAGE + 16 > available) return NULL;
    return live = pool;
}
void *heap_caps_malloc(size_t bytes, unsigned caps) {
    assert(!live && bytes == request && caps == CAPS);
    if (bytes > available) return NULL;
    return live = pool + unaligned;
}
void *heap_caps_realloc(void *origin, size_t bytes, unsigned caps) {
    assert(origin == live && bytes == request && caps == CAPS);
    if (fail_growth) return NULL;
    return live = pool + move_growth;
}
void heap_caps_free(void *origin) {
    assert(origin && origin == live);
    live = NULL;
}
static void check(size_t space, int success) {
    available = space;
    void *pages = pxa_alloc_code_pages(PAGE, request);
    assert(!!pages == success);
    if (pages) {
        assert(!((uintptr_t)pages % PAGE));
        heap_caps_free(pages);
    }
    assert(!live);
}
int main(void) {
    for (request = PAGE; request <= 14 * PAGE; request += 13 * PAGE) {
        check(request + 2 * PAGE, 1);
        check(request + PAGE, 1);
        fail_growth = 1;
        check(request + PAGE, 0);
        fail_growth = 0;
        move_growth = 4;
        check(request + PAGE, 0);
        move_growth = 0;
        check(request, 1);
        unaligned = 4;
        check(request, 0);
        unaligned = 0;
        check(request - 4, 0);
    }
}

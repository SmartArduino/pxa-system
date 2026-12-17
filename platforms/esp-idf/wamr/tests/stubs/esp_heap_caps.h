#pragma once
#include <stddef.h>
#define MALLOC_CAP_SPIRAM 1u
#define MALLOC_CAP_8BIT 2u
#define MALLOC_CAP_EXEC 4u
void *heap_caps_malloc(size_t,unsigned);
void *heap_caps_aligned_alloc(size_t,size_t,unsigned);
void heap_caps_free(void *);
void *heap_caps_realloc(void *,size_t,unsigned);
size_t heap_caps_get_largest_free_block(unsigned);
size_t heap_caps_get_allocated_size(void *);
void *heap_caps_calloc(size_t,size_t,unsigned);
size_t heap_caps_get_free_size(unsigned);

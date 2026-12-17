#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define ESP_OK 0
#define ESP_LOGE(tag, ...) ((void)0)
#define ESP_LOGI(tag, ...) ((void)0)
typedef uint32_t esp_paddr_t;
typedef unsigned mmu_target_t;
typedef unsigned mmu_mem_caps_t;
#define MMU_TARGET_PSRAM0 2
#define MMU_MEM_CAP_READ 1
#define MMU_MEM_CAP_WRITE 2
#define MMU_MEM_CAP_8BIT 4
#define MMU_MEM_CAP_32BIT 8
#define ESP_MMU_MMAP_FLAG_PADDR_SHARED 1
int esp_mmu_vaddr_to_paddr(void *, esp_paddr_t *, mmu_target_t *);
int esp_mmu_map(esp_paddr_t, size_t, mmu_target_t, mmu_mem_caps_t, int, void **);
int esp_mmu_unmap(void *);
#define MMU_MEM_CAP_EXEC 16

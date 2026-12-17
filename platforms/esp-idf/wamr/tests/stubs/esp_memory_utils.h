#pragma once
#include <stdint.h>
#include <stdbool.h>
extern uintptr_t mock_extram;
#define SOC_EXTRAM_LOW mock_extram
#define SOC_EXTRAM_HIGH (mock_extram + 13u * 1024u * 1024u)
static inline bool esp_ptr_external_ram(const void *p) { (void)p; return false; }

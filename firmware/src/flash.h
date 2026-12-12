#pragma once

#include <stddef.h>
#include <stdint.h>

void flash_erase_sector(uint32_t offset);
void flash_write_sector(uint32_t offset, void* data, size_t size);

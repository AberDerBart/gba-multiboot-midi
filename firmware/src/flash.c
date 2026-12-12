#include <hardware/flash.h>
#include <pico/flash.h>
#include <string.h>

#include "flash.h"

void flash_erase_sector_internal(void* cbdata) {
  uint32_t* offset = cbdata;
  flash_range_erase(*offset, FLASH_SECTOR_SIZE);
}

void flash_erase_sector(uint32_t offset) {
  flash_safe_execute(flash_erase_sector_internal, &offset, 100); 
}

struct write_info {
  uint32_t offset;
  void* data;
  size_t size;
};

static uint8_t buffer[4096];

void flash_write_sector_internal(void* cbdata) {
  struct write_info* info = cbdata;

  flash_range_erase(info->offset, FLASH_SECTOR_SIZE);
  if (info->size >= FLASH_SECTOR_SIZE || info->size == 0) {
    flash_range_program(info->offset, info->data, FLASH_SECTOR_SIZE);
    return;
  } else {
    memcpy(buffer, info->data, info->size);
    memset(buffer + info->size, 0, FLASH_SECTOR_SIZE - info->size);
    flash_range_program(info->offset, buffer, FLASH_SECTOR_SIZE);
  }
}

void flash_write_sector(uint32_t offset, void* data, size_t size) {
  struct write_info info = {
    .offset = offset,
    .data = data,
    .size = size,
  };

  flash_safe_execute(flash_write_sector_internal, &info, 100);
}


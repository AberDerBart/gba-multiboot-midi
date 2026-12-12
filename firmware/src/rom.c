#include <hardware/flash.h>
#include <pico/stdio.h>
#include <pico/stdio_usb.h>
#include <stdio.h>

#include "rom.h"
#include "cmd.h"
#include "flash.h"

#include "serial.pb.h"

#define TIMEOUT 100000

#define MAX_ROM_SIZE (256 * 1024)
#define MIN_ROM_SIZE 0xc0
#define FLASH_ROM_OFFSET (PICO_FLASH_SIZE_BYTES - 2 * FLASH_SECTOR_SIZE - MAX_ROM_SIZE)
#define FLASH_HEADER_OFFSET (FLASH_ROM_OFFSET - FLASH_SECTOR_SIZE)

#define MAGIC_NUMBER 0xfe5c37a4

typedef struct rom_header_t {
  uint32_t size;
  uint32_t magic_number;
} rom_header_t;


const rom_header_t* rom_header = (const rom_header_t*)(XIP_BASE + FLASH_HEADER_OFFSET);
const uint8_t* rom = (const uint8_t*)(XIP_BASE + FLASH_ROM_OFFSET);

uint32_t rom_get_size() {
  if (rom_header->magic_number != MAGIC_NUMBER) {
    return 0;
  }
  return rom_header->size;
}

static_assert(FLASH_SECTOR_SIZE == 4096, "Unexpected FLASH_SECTOR SIZE");

void rom_handle_upload_request(UploadReq* req, UploadResp* resp) {
  // make sure flash sectors match with proto file size

  // initialize response
  resp->has_error = false;
  resp->error.code = 0;
  resp->error.msg[0] = 0;
  resp->done = false;

  static uint32_t progress = 0;
  static uint32_t total_size = 0;

  if (req->reset) {
    if (req->total_size < MIN_ROM_SIZE || req->total_size > MAX_ROM_SIZE) {
      resp->has_error = true;
      resp->error.code = ERROR_INTERNAL;
      snprintf(resp->error.msg, 128, "invalid size");
      return;
    }
    progress = 0;
    total_size = req->total_size;
    flash_erase_sector(FLASH_HEADER_OFFSET);
  } else if (progress >= total_size) {
    resp->has_error = true;
    resp->error.code = ERROR_INTERNAL;
    snprintf(resp->error.msg, 128, "no upload in progress");
    return;
  }

  bool is_last_block = progress + FLASH_SECTOR_SIZE >= total_size;
  uint32_t want_size = is_last_block ? total_size - progress : FLASH_SECTOR_SIZE;

  if (req->block.size != want_size) {
    resp->has_error = true;
    resp->error.code = ERROR_INTERNAL;
    snprintf(resp->error.msg, 128, "invalid block size, want %lu", want_size);
    return;
  }

  flash_write_sector(FLASH_ROM_OFFSET + progress, req->block.bytes, req->block.size);

  progress += req->block.size;

  if (is_last_block) {
    rom_header_t header = {
      .size = total_size,
      .magic_number = MAGIC_NUMBER,
    };
    flash_write_sector(FLASH_HEADER_OFFSET, &header, sizeof(header));

    resp->done = true;
  }
}


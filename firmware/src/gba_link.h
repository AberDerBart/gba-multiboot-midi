#pragma once

#include "serial.pb.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum gba_link_mode_t {
  GBA_LINK_MODE_NORMAL,
  GBA_LINK_MODE_MULTI,
} gba_link_mode_t;

typedef struct gba_reply16_t {
  uint16_t msgs[3];
  size_t player_count;
} gba_reply16_t;

void gba_link_init();

void handle_boot_request(BootReq* req, BootResp* resp);

gba_reply16_t gba_transfer(uint16_t msg);


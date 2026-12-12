#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "serial.pb.h"

extern const uint8_t *rom;
uint32_t rom_get_size();

void rom_handle_upload_request(UploadReq* req, UploadResp* resp);

#include "cmd.h"
#include <stdarg.h>

#include <pico/stdio.h>
#include <stdio.h>
#include <string.h>

#include <pb_decode.h>
#include <pb_encode.h>
#include "gba_link.h"
#include "pb.h"
#include "rom.h"
#include "serial.pb.h"

#define MAX_CMD_LEN 128

#define START_BYTE 254
#define END_BYTE 253
#define ESC_BYTE 252

uint8_t msg_buffer[Request_size];
size_t buffer_index = 0; 

void handle_message();

bool push_byte(uint8_t byte) {
  if (buffer_index >= Request_size) {
    return false;
  }
  msg_buffer[buffer_index] = byte;
  buffer_index++;
  return true;
}

static void send_error(char* msg);

static bool read() {
  static bool esc = false;
  static bool msg_invalid = true;

  while (true) {
    int r = stdio_getchar_timeout_us(0);
    if (r < 0) {
      return false;
    }

    if (esc) {
      esc = false;
      if (msg_invalid) {
        continue;
      }
      if (!push_byte(r)) {
        msg_invalid = true;
        send_error("buffer overflow");
      }
      continue;
    }

    switch (r) {
      case START_BYTE:
        buffer_index = 0;
        msg_invalid = false;
        continue;
      case END_BYTE:
        if (msg_invalid) {
          continue;
        }
        msg_invalid = true;
        return true;
      case ESC_BYTE:
        esc = true;
        continue;
      default:
        if (msg_invalid) {
          continue;
        }
        if (!push_byte(r)) {
          msg_invalid = true;
          send_error( "buffer overflow");
        }
    }
  }
}

static bool write(uint8_t* buf, size_t n) {
  stdio_putchar_raw(START_BYTE);
  stdio_putchar_raw(START_BYTE);
  for (size_t i = 0; i < n; i++) {
    uint8_t b = buf[i];
    if (b == START_BYTE || b == END_BYTE || b == ESC_BYTE) {
      stdio_putchar_raw(ESC_BYTE);
    }
    stdio_putchar_raw(b);
  }
  stdio_putchar_raw(END_BYTE);
  return true;
}

static void send_error(char* msg) {
  static Response resp = Response_init_zero;
  resp.which_msg = Response_generic_error_tag;
  resp.msg.generic_error.code = 1;
  snprintf(resp.msg.generic_error.msg, 128, "%s", msg);

  pb_ostream_t os = pb_ostream_from_buffer(msg_buffer, sizeof(msg_buffer));
  pb_encode(&os, Response_fields, &resp);

  write(msg_buffer, os.bytes_written);
}

void debugf(const char* fmt, ...) {
  static Response resp = Response_init_zero;
  resp.which_msg = Response_debug_tag;

  va_list args;
  va_start(args, fmt);
  vsnprintf(resp.msg.debug, sizeof(resp.msg.debug), fmt, args);
  va_end(args);

  pb_ostream_t os = pb_ostream_from_buffer(msg_buffer, sizeof(msg_buffer));
  pb_encode(&os, Response_fields, &resp);

  write(msg_buffer, os.bytes_written);
}

void cmd_task() {
  if (!read()) {
    return;
  }

  static Request req = Request_init_zero;
  static Response resp = Response_init_zero;
  pb_istream_t is = pb_istream_from_buffer(msg_buffer, buffer_index);

  if (!pb_decode(&is, Request_fields, &req)) {
    send_error( "failed to parse message");
    return;
  }

  switch (req.which_msg) {
    case Request_upload_tag:
      resp.which_msg = Response_upload_tag;
      rom_handle_upload_request(&req.msg.upload, &resp.msg.upload);
      break;
    case Request_boot_tag:
      resp.which_msg = Response_boot_tag;
      handle_boot_request(&req.msg.boot, &resp.msg.boot);
      break;
    default:
      send_error( "unknown message");
      return;
  }

  pb_ostream_t os = pb_ostream_from_buffer(msg_buffer, sizeof(msg_buffer));
  pb_encode(&os, Response_fields, &resp);

  write(msg_buffer, os.bytes_written);
}

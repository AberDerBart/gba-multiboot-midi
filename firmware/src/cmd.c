#include "cmd.h"
#include "rom.h"
#include "serial.h"

#include <pico/stdio.h>
#include <stdio.h>
#include <string.h>

#include "gba_link.h"

#define MAX_CMD_LEN 128

typedef struct cmd_t {
  char* cmd;
  int (*handler)();
} cmd_t;

int handle_upload() {
  rom_upload_stdio();
  return 0;
}

cmd_t cmd_upload = {
  .cmd="upload",
  .handler = handle_upload,
};

int handle_boot() {
  if (gba_link_upload()) {
    return 0;
  }
  return -1;
}

cmd_t cmd_boot =  {
  .cmd = "boot",
  .handler = handle_boot,
};

cmd_t* cmds[3] = {
  &cmd_upload,
  &cmd_boot,
  NULL
};

void handle_message();

void cmd_task() {
  static size_t index = 0;

  while (true) {
    int read = stdio_getchar_timeout_us(0);
    char c = read & 0xff;
    if (read != c) {
      // some error occured, stop reading
      break;
    }

    if (index >= MAX_CMD_LEN) {
      index = 0;
      printf("cmd buffer overflow\n");
      printf("#");
      continue;
    }
    switch (c) {
      case '\r':
        // skip carriage return
        continue;
      case '\n':
        serial_buffer[index] = 0;
        index = 0;
        handle_message();
        continue;
      case ' ':
      case '\t':
        if (index == 0 || serial_buffer[index-1] == ' ' || serial_buffer[index-1] == '\t') {
          // skip leading or repeated whitespaces
          continue;
        }
        // fallthrough
      default:
        serial_buffer[index] = c;
        index++;
    }
  }
}

void handle_message() {
  if (!strncmp((char*) serial_buffer, "", MAX_CMD_LEN)) {
    printf("#");
    return;
  }

  for (cmd_t** cmd = cmds; *cmd != NULL; cmd++) {
    if(!strncmp(serial_buffer, (*cmd)->cmd, MAX_CMD_LEN)) {
      int result = (*cmd)->handler();
      printf("RESULT: %d\n", result);
      printf("#");
      return;
    }
  }

  printf("unknown command: %s\n", serial_buffer);
  printf("#");
}

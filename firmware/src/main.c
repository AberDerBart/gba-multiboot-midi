#include <stdio.h>
#include "cmd.h"
#include "pico/stdio.h"

#include "midi.h"
#include "midi_ble.h"
#include "gba_link.h"

void midi_task();

int main(void) {

  stdio_init_all();

  midi_init();
  midi_ble_init();
  gba_link_init();

  printf("READY\n");

  while (1) {
    cmd_task();
    midi_task();
  }

  return 0;
}

void midi_task() {
  struct midi_packet msg;
  if(midi_ble_try_read(&msg)) {
    // send status byte
    if (gba_transfer(0xff00 | msg.status).player_count == 0) {
      printf("failed to send midi status byte\n");
      return;
    }
    // send data bytes
    if (gba_transfer(msg.b1 << 8 | msg.b2).player_count == 0) {
      printf("failed to send midi data bytes\n");
      return;
    }
    printf("sent midi message\n");
  }
}


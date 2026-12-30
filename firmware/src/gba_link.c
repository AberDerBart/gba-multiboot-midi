#include "gba_link.h"
#include "pico/time.h"
#include <hardware/sync.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include "hardware/gpio.h"
#include "rom.h"
#include "cmd.h"

#define SO_PIN 2
#define SI_PIN 3
#define SC_PIN 4

#define BAUD_RATE 115200
#define SD_PIN 5

void gba_link_init() {
  gpio_init(SC_PIN);
  gpio_set_dir(SC_PIN, true);

  gpio_init(SO_PIN);
  gpio_set_dir(SO_PIN, false);
  gpio_pull_up(SO_PIN);

  gpio_init(SI_PIN);
  gpio_set_dir(SI_PIN, true);
  gpio_put(SI_PIN, true);

  gpio_init(SD_PIN);
  gpio_set_dir(SD_PIN, false);
  gpio_pull_up(SD_PIN);
}


gba_reply16_t transfer16(gba_link_mode_t mode, uint16_t data);
gba_reply16_t transfer16_normal(uint16_t);
uint32_t transfer32_normal(uint32_t);

bool upload(gba_link_mode_t mode);

bool gba_link_upload() {
  return upload(GBA_LINK_MODE_MULTI);
}

bool reply_each_with_clientid(gba_reply16_t r, uint16_t expect) {
  for (uint8_t i = 0; i < r.player_count; i++) {
    uint16_t msg = r.msgs[i];
    if ((msg & 0x0f) != (2 << i)){
      return false;
    }
    if ((msg & 0xfff0) != expect) {
      return false;
    }
  }
  return true;
}

bool reply_some_masked(gba_reply16_t r, uint16_t expect, uint16_t mask) {
  for (uint8_t i = 0; i < r.player_count; i++) {
    uint16_t msg = r.msgs[i];
    if ((msg & mask) == expect) {
      return true;
    }
  }
  return false;
}

bool reply_some(gba_reply16_t r, uint16_t expect) {
  return reply_some_masked(r, expect, 0xffff);
}

bool reply_each_masked(gba_reply16_t r, uint16_t expect, uint16_t mask) {
  for (uint8_t i = 0; i < r.player_count; i++) {
    uint16_t msg = r.msgs[i];
    if ((msg & mask) != expect) {
      return false;
    }
  }
  return true;
}

bool reply_each(gba_reply16_t r, uint16_t expect) {
  return reply_each_masked(r, expect, 0xffff);
}

bool handshake(gba_link_mode_t mode, uint16_t req, uint16_t expect) {
  gba_reply16_t r = transfer16(mode, req);
  return reply_each_with_clientid(r, expect);
}

uint16_t client_bitmask(uint8_t count) {
  switch (count) {
  case 1:
    return 0b0010;
  case 2:
    return 0b0110;
  case 3:
    return 0b1110;
  default:
    return 0;
  }
}

void boot_resp_error(BootResp* resp, const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  resp->has_error = true;
  resp->error.code = 1;
  vsnprintf(resp->error.msg, sizeof(resp->error.msg), fmt, args);
  va_end(args);
}

void handle_boot_request(BootReq* _, BootResp* resp) {
  resp->has_error = false;

  gba_link_mode_t mode = GBA_LINK_MODE_MULTI;
  
  debugf("uploading ROM");
  uint32_t size = rom_get_size();
  if (size < 0xc0) {
    boot_resp_error(resp, "ROM not available");
    return;
  }

  // align rom size
  size = (size + 0x0f) & ~0x0f;

  gba_reply16_t r;

  // Send connection request, wait for slave to enter Normal mode
  debugf("Starting handshake SD %d", gpio_get(SD_PIN));

  for (uint8_t count = 0; count < 15;) {
    r = transfer16(mode, 0x6200);
    debugf("response: %d clients, %04x", r.player_count, r.msgs[0]);

    if (reply_some(r, 0xffff) || reply_some(r, 0x0000) || r.player_count < 1) {
      // reset counter
      count = 0;
      sleep_ms(1000 / 16);
      continue;
    }

    if (!reply_each_with_clientid(r, 0x7200)) {
      boot_resp_error(resp, "GBA upload: handshake failed\n");
      return;
    }

    count++;
  }

  // Exchange master/slave info
  debugf("Exchanging role info");
  r = transfer16(mode, 0x6100 | client_bitmask(r.player_count));
  if (!reply_each_with_clientid(r, 0x7200)) {
    boot_resp_error(resp, "Invalid role info response");
    return;
  }

  // Send header
  debugf("sending header");
  for (size_t i = 0; i < 0xc0; i += 2) {
    // Send 2 bytes at a time
    uint16_t xxxx = (uint16_t)rom[i] | (uint16_t)rom[i + 1] << 8;
    uint16_t want_counter = ((0xc0 - i) / 2) << 8;
    if (!handshake(mode, xxxx, want_counter)) {
      boot_resp_error(resp, "failed to transfer header, counter: %04x\n", want_counter);
      return;
    }
  }

  // Transfer is complete
  debugf("sending handshake");
  if (!handshake(mode, 0x6200, 0)) {
    boot_resp_error(resp, "handshake failed");
    return;
  }

  // Exchange master/slave info (again)
  debugf("exchanging role info again");
  if (!handshake(mode, 0x6200 | client_bitmask(r.player_count), 0x7200)) {
    boot_resp_error(resp, "Invalid role info response");
    return;
  }

  // Choose palette
  uint8_t pp = 0xd1;


  // Wait until slave is ready
  debugf("waiting for clients");
  while (true) {
    r = transfer16(mode, 0x6300 | pp);
    if (reply_some_masked(r, 0x7200, 0xff00)) {
      continue;
    }
    if (reply_each_masked(r, 0x7300, 0xff00)) {
      // all clients ready
      break;
    }

    boot_resp_error(resp, "invalid client response on palette info\n");
    return;
  }

  // Compute handshake data
  uint8_t hh = 0x11;
  // used for encryption later
  uint32_t m = pp;
  for (uint8_t i = 0; i < 3; i++) {
    // Add in random client data or 0xff if player is not available
    uint32_t cc = i < r.player_count ? r.msgs[i] & 0xff : 0xff;
    hh += cc;
    m |= cc << (8 * (i + 1));
  }

  // Send handshake
  debugf("sending handshake");

  r = transfer16(mode, 0x6400 | hh);
  for (uint8_t i = 0; i < r.player_count; i++) {
    if ((r.msgs[i] & 0xff00) != 0x7300) {
      boot_resp_error(resp, "Handshake failed for client %d, want 0x73xx, got: %04x", i, r.msgs[i]);
      return;
    }
  }

  // Wait a bit
  sleep_ms(1000 / 16);

  // Send length information
  debugf("sending length info");

  uint16_t llll = (size - 0xc0) / 4 - 0x34;
  uint32_t f = hh;
  r = transfer16(mode, llll);
  for (uint8_t i = 0; i < 3; i++) {
    uint32_t rr = 0xff;
    if (i < r.player_count) {
      if ((r.msgs[i] & 0xff00) != 0x7300) {
        boot_resp_error(resp, "invalid payload length response client %d, got: %04x", i, r.msgs[i]);
        return;
      }
      rr = r.msgs[i] & 0xff;
    }
    f |= rr << (8 * (i + 1));
  }

  // Send encrypted payload
  debugf("sending payload");

  uint32_t c = mode == GBA_LINK_MODE_NORMAL ? 0xc387 : 0xfff8;
  uint32_t x = mode == GBA_LINK_MODE_NORMAL ? 0xc37b : 0xa517;
  uint32_t k = mode == GBA_LINK_MODE_NORMAL ? 0x43202f2f : 0x6465646f;
  for (size_t i = 0xc0; i < size; i += 4) {

    // Send 4 bytes at a time
    uint32_t data = (uint32_t)rom[i] | (uint32_t)rom[i + 1] << 8 |
                    (uint32_t)rom[i + 2] << 16 | (uint32_t)rom[i + 3] << 24;

    // Update checksum
    c ^= data;
    for (unsigned bit = 0; bit < 32; ++bit) {
      bool carry = c & 1;
      c >>= 1;
      if (carry)
        c ^= x;
    }

    // Encrypt and send data
    m = 0x6f646573 * m + 1;
    uint32_t complement = -(uint32_t)0x2000000 - (uint32_t)i;
    uint32_t yyyyyyyy = data ^ complement ^ m ^ k;
    
    if (mode == GBA_LINK_MODE_NORMAL) {
      uint32_t rn = transfer32_normal(yyyyyyyy);
      if ((rn >> 16) != (i & 0xffff)) {
        boot_resp_error(resp, "address mismatch at byte %d\n", i);
        return;
      }
    } else {
      r = transfer16(mode, yyyyyyyy & 0xFFFF);
      if (!reply_each(r, i & 0xffff)) {
        boot_resp_error(resp, "address mismatch at byte %d", i);
        return;
      }
      r = transfer16(mode, yyyyyyyy >> 16);
      if (!reply_each(r, (i + 2) & 0xffff)) {
        boot_resp_error(resp, "address mismatch at byte %d", i);
        return;
      }
    }
  }

  // Final checksum update
  debugf("final checksum update");

  c ^= f;
  for (unsigned bit = 0; bit < 32; ++bit) {
    bool carry = c & 1;
    c >>= 1;
    if (carry) {
      c ^= x;
    }
  }

  // Client just acknowledged the last bits
  r = transfer16(mode, 0x0065);
  for (uint8_t ic = 0; ic < r.player_count; ic++) {
    if (r.msgs[ic] != (size & 0xffff)) {
      boot_resp_error(resp, "checksum reply for client %u failed, want %lu, got %u\n", ic, size & 0xffff, r.msgs[ic]);
      return;
    }
  }

  // Wait until all slaves are ready for CRC transfer
  debugf("wait for CRC transfer");
  while (true) {
    r = transfer16(mode, 0x0065);

    if (reply_some(r, 0x074)) {
      // at least one client is not ready
      continue;
    }
    if (reply_each(r, 0x075)) {
      // all clients ready
      break;
    }

    // invalid response
    boot_resp_error(resp, "Invalid response waiting for CRC transfer");
    return;
  }

  // Signal that CRC will follow
  debugf("signal CRC");

  r = transfer16(mode, 0x0066);
  for (uint8_t ic = 0; ic < r.player_count; ic++) {
    if (r.msgs[ic] != 0x0075){
      boot_resp_error(resp, "Unecpected CRC signal response, want %04x, got %04x", 0x0075, r.msgs[ic]);
      return;
    }
  }

  // Exchange CRC
  debugf("exchanging CRC");

  r = transfer16(mode, (uint16_t)(c & 0xffff));
  for (uint8_t ic = 0; ic < r.player_count; ic++) {
    if (r.msgs[ic] != c) {
      boot_resp_error(resp, "CRC failed, want %04x, got %04x\n", (uint16_t) (c & 0xffff), r.msgs[ic]);
      return;
    }
  }

  debugf("ROM booted");
}

gba_reply16_t transfer16_normal(uint16_t msg) {
  uint32_t reply32 = transfer32_normal((uint32_t)msg & 0xffff);

  gba_reply16_t reply = {
    .player_count = 1,
    .msgs = { reply32  >> 16, 0xffff, 0xffff },
  };

  return reply;
}

absolute_time_t bit_time_offset(absolute_time_t start, size_t bit) {
  return delayed_by_us(start, 1000000 * bit / BAUD_RATE);
}

void send16_multi(uint16_t msg) {
  gpio_set_dir(SD_PIN, true);
  absolute_time_t start = get_absolute_time();
  // send start bit
  gpio_put(SD_PIN, false);

  // send bits
  for (size_t i = 0; i < 16; i++) {
    bool bit = (msg >> i) & 1;
    busy_wait_until(bit_time_offset(start, i + 1));
    gpio_put(SD_PIN, bit);
  }
  busy_wait_until(bit_time_offset(start, 17));
  // send stop bit
  gpio_put(SD_PIN, true);

  busy_wait_until(bit_time_offset(start, 18));
}

bool recv16_multi(uint16_t* dst, uint8_t timeout_us) {
  uint16_t tmp = 0x0000;
  gpio_set_dir(SD_PIN, false);
  
  // wait for start bit
  absolute_time_t timeout = make_timeout_time_us(timeout_us);

  bool start_bit_stable = false;
  while (!start_bit_stable) {
    while (gpio_get(SD_PIN)) {
      if (to_us_since_boot(get_absolute_time()) > to_us_since_boot(timeout)){
        return false;
      }
    }
    // wait for half a bit to check if start bit is stable
    busy_wait_us(1000000 / BAUD_RATE / 2);
    start_bit_stable = !gpio_get(SD_PIN);
  }

  // this is referencing the half point of the bit
  // as we waited half a bits transfer time during start bit detection
  absolute_time_t t0 = get_absolute_time();
  
  // read bits
  for (size_t i = 0; i < 16; i++) {
    busy_wait_until(bit_time_offset(t0, i + 1));
    uint16_t bit = gpio_get(SD_PIN);
    tmp |= bit << i;
  }
  // wait for middle of stop bit
  // we can wait for the end of it in the next call
  busy_wait_until(bit_time_offset(t0, 17));
  // TODO: validate stop bit

  *dst = tmp;
  return true;
}


gba_reply16_t transfer16_multi(uint16_t msg) {
  gba_reply16_t result = {
    .msgs = { 0x0000, 0x0000, 0x0000 },
    .player_count = 0,
  };

  while (!gpio_get(SD_PIN)) {
    // Wait for ready signal (nobody is pulling SD low)
  }

  uint32_t irq = save_and_disable_interrupts();

  // signal start of transfer
  gpio_put(SC_PIN, false);
  // signal that the master is sending
  gpio_put(SI_PIN, true);
  //send data
  send16_multi(msg);
  // signal that the master is done sending
  gpio_put(SI_PIN, false);
  //receive data
  for (size_t i = 0; i < 3; i++){
    if (!recv16_multi(&(result.msgs[i]), 250)) {
      break;
    }
    result.player_count++;
  }
  // signal end of transfer
  gpio_put(SC_PIN, true);
  gpio_put(SI_PIN, true);

  restore_interrupts(irq);

  busy_wait_us(36);

  return result;
}

gba_reply16_t transfer16(gba_link_mode_t mode, uint16_t msg) {
  switch (mode) {
    case GBA_LINK_MODE_NORMAL:
      return transfer16_normal(msg);
    case GBA_LINK_MODE_MULTI:
      return transfer16_multi(msg);
    default:
      break;
  }
  gba_reply16_t retn = {
    .player_count = 0,
    .msgs = { 0xffff, 0xffff, 0xffff },
  };
  return retn;
}

gba_reply16_t gba_transfer(uint16_t msg) {
  return transfer16(GBA_LINK_MODE_MULTI, msg);
}

uint32_t transfer32_normal(uint32_t msg) {
  uint32_t reply = 0;

  // Send bits, from most- to least-significant
  for (int i = 31; i >= 0; --i) {

    // Clock falling-edge
    gpio_put(SC_PIN, false);

    // Write i-th bit
    gpio_put(SI_PIN, (msg & (1u << i)));

    // Wait a bit
    sleep_us(4);

    // Clock rising-edge, slave will latch the ouput
    gpio_put(SC_PIN, true);

    // Read i-th bit as well
    if (gpio_get(SO_PIN)) {
      reply |= 1u << i;
    }

    // Wait a bit
    sleep_us(4);
  }

  // Leave SI high to signal readiness
  gpio_put(SI_PIN, true);

  while (gpio_get(SO_PIN));
  sleep_us(36);

  return reply;
}

// SPDX-License-Identifier: MIT
#include "lumira/serial.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/hal.h"

enum {
  SERIAL_BASE = 0x3f8,
  SERIAL_POLL_LIMIT = 100000,
};

static bool s_is_ready;

bool serial_initialize(void) {
  s_is_ready = false;
  hal_port_write8(SERIAL_BASE + 1, 0);
  hal_port_write8(SERIAL_BASE + 3, 0x80);
  hal_port_write8(SERIAL_BASE, 1);
  hal_port_write8(SERIAL_BASE + 1, 0);
  hal_port_write8(SERIAL_BASE + 3, 3);
  hal_port_write8(SERIAL_BASE + 2, 0xc7);
  hal_port_write8(SERIAL_BASE + 4, 0x1e);
  hal_port_write8(SERIAL_BASE, 0xae);
  bool is_present = hal_port_read8(SERIAL_BASE) == 0xae;
  hal_port_write8(SERIAL_BASE + 4, 0x0b);
  s_is_ready = is_present;
  return is_present;
}

bool serial_write(const char* text, size_t length) {
  if (!s_is_ready || (text == NULL && length != 0)) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    unsigned attempt = 0;
    while ((hal_port_read8(SERIAL_BASE + 5) & 0x20U) == 0) {
      if (++attempt == SERIAL_POLL_LIMIT) {
        return false;
      }
    }
    hal_port_write8(SERIAL_BASE, (uint8_t)text[i]);
  }
  return true;
}

bool serial_write_hex(uint64_t value) {
  static const char k_digits[] = "0123456789abcdef";
  char buffer[18];
  buffer[0] = '0';
  buffer[1] = 'x';
  for (size_t i = 0; i < 16; ++i) {
    buffer[17 - i] = k_digits[value & 0xfU];
    value >>= 4U;
  }
  return serial_write(buffer, sizeof buffer);
}

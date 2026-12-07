// SPDX-License-Identifier: MIT
#include "lumira/diagnostic.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/hal.h"
#include "lumira/serial.h"

void diag_write(const char* text, size_t length) {
  if (!serial_write(text, length)) {
    hal_halt();
  }
}

void diag_value(const char* name, size_t length, uint64_t value) {
  diag_write(name, length);
  if (!serial_write_hex(value)) {
    hal_halt();
  }
  diag_write("\r\n", 2);
}

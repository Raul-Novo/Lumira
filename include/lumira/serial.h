// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Early boot BSP only, interrupts disabled. COM1, 115200 8N1, polling.
// Borrowed accessible buffers; no allocation. False means absent UART or timeout.
[[nodiscard]] bool serial_initialize(void);
[[nodiscard]] bool serial_write(const char* text, size_t length);
[[nodiscard]] bool serial_write_hex(uint64_t value);

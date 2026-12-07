// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

// Early BSP diagnostics. Borrowed readable text. UART failure is terminal.
void diag_write(const char* text, size_t length);
void diag_value(const char* name, size_t length, uint64_t value);

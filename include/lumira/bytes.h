// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

// Caller supplies between one and eight readable bytes, with any alignment.
[[nodiscard]] static inline uint64_t bytes_read_le(const unsigned char* data, size_t size) {
  uint64_t value = 0;
  for (size_t i = 0; i < size; ++i) {
    value |= (uint64_t)data[i] << (i * 8U);
  }
  return value;
}

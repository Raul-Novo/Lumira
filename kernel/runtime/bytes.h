// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>

// Both ranges must already be validated for bytes and must be disjoint.
static inline void copy_disjoint_bytes(void* destination, const void* source, size_t bytes) {
  unsigned char* output = destination;
  const unsigned char* input = source;
  for (size_t i = 0; i < bytes; ++i) {
    output[i] = input[i];
  }
}

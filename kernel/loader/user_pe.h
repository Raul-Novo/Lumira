// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/vmm.h"

enum {
  USER_PE_MAX_SECTIONS = 32
};

typedef struct UserPeRegion {
  uint64_t offset;
  uint64_t span;
  size_t source;
  size_t bytes;
  VmmAccess access;
} UserPeRegion;

typedef struct UserPeLayout {
  uint64_t base;
  uint64_t entry;
  uint64_t stack_top;
  uint64_t stack_span;
  size_t count;
  UserPeRegion regions[1 + USER_PE_MAX_SECTIONS];
} UserPeLayout;

// Validate the entire file layout. Regions include the header page. Unlisted
// addresses and both stack guards stay unmapped. Output changes on success.
[[nodiscard]] bool user_pe_layout(const unsigned char* file, size_t size, UserPeLayout* out);

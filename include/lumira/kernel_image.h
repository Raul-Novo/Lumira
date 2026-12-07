// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/vmm.h"

enum {
  KERNEL_IMAGE_MAX_SECTIONS = 16,
  KERNEL_IMAGE_HEADER_BYTES = 4096
};

typedef struct KernelImageRegion {
  uint64_t offset;
  uint64_t size;  // Page rounded. Includes zero-filled section tails.
  VmmAccess access;
} KernelImageRegion;

typedef struct KernelImage {
  uint64_t base;
  uint64_t size;
  size_t region_count;
  KernelImageRegion regions[KERNEL_IMAGE_MAX_SECTIONS + 1];
} KernelImage;

// Parses only this kernel's fixed PE32+ layout from bounded resident headers.
// No Windows types or pointers into the input escape. Output unchanged on failure.
[[nodiscard]] bool
kernel_image_layout(const unsigned char* headers, size_t bytes, KernelImage* out_image);

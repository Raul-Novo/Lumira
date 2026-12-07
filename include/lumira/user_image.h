// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/pmm.h"
#include "lumira/vmm.h"

typedef struct UserImage UserImage;

enum {
  USER_IMAGE_MAX_BYTES = 16 * 1024 * 1024
};

typedef enum UserImageStatus {
  USER_IMAGE_OK,
  USER_IMAGE_INVALID_ARGUMENT,
  USER_IMAGE_INVALID_FORMAT,
  USER_IMAGE_NO_MEMORY,
  USER_IMAGE_BUSY,
  USER_IMAGE_CORRUPT,
} UserImageStatus;

typedef struct UserImageMemory {
  KernelHeap* heap;
  Pmm* physical;
  Vmm* kernel;
  uint64_t direct_map;
} UserImageMemory;

typedef struct UserImageView {
  Vmm* address_space;
  uintptr_t entry;
  uintptr_t stack_base;
  uintptr_t stack_top;
} UserImageView;

// BSP, IF=0. Services and PMM direct mapping outlive the image. The file is
// borrowed only during load. The output stays unchanged on failure. CORRUPT
// indicates a fatal invariant failure. Other load failures reclaim all allocations.
[[nodiscard]] UserImageStatus user_image_load(const UserImageMemory* memory,
                                              const unsigned char* file,
                                              size_t bytes,
                                              UserImage** out);
// The caller may lend the root to the scheduler. Mapping ownership stays here.
[[nodiscard]] UserImageStatus user_image_query(const UserImage* image, UserImageView* out);
// Release all borrowed views and scheduled users first. BUSY preserves ownership.
// Success invalidates the handle and views.
[[nodiscard]] UserImageStatus user_image_unload(UserImage* image);

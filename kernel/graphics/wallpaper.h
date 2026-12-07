// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "lumira/framebuffer.h"

enum {
  WALLPAPER_HEADER_BYTES = 12,
  WALLPAPER_MAX_SIDE = 4096,
  WALLPAPER_MAX_BYTES = WALLPAPER_HEADER_BYTES + (WALLPAPER_MAX_SIDE * WALLPAPER_MAX_SIDE * 3),
};

// LWR1 little-endian width and height, then exactly width*height*3 BGR bytes.
// The view borrows immutable storage from the caller. Output is unchanged on error.
[[nodiscard]] bool wallpaper_open(const void* data, size_t bytes, FrameBgrImage* out_image);

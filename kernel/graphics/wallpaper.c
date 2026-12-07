// SPDX-License-Identifier: MIT
#include "wallpaper.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/bytes.h"
#include "lumira/framebuffer.h"

bool wallpaper_open(const void* data, size_t bytes, FrameBgrImage* out_image) {
  if (data == NULL || out_image == NULL || bytes < WALLPAPER_HEADER_BYTES ||
      bytes > WALLPAPER_MAX_BYTES || bytes - 1 > UINTPTR_MAX - (uintptr_t)data) {
    return false;
  }
  const uint8_t* source = data;
  if (source[0] != 'L' || source[1] != 'W' || source[2] != 'R' || source[3] != '1') {
    return false;
  }
  uint32_t width = (uint32_t)bytes_read_le(source + 4, 4);
  uint32_t height = (uint32_t)bytes_read_le(source + 8, 4);
  size_t pixels = bytes - WALLPAPER_HEADER_BYTES;
  if (width == 0 || height == 0 || width > WALLPAPER_MAX_SIDE || height > WALLPAPER_MAX_SIDE ||
      pixels != (size_t)width * height * 3U) {
    return false;
  }
  *out_image = (FrameBgrImage){source + WALLPAPER_HEADER_BYTES, pixels, width, height};
  return true;
}

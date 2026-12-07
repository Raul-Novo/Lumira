// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct DisplaySize {
  uint16_t width_mm;
  uint16_t height_mm;
} DisplaySize;

enum {
  DISPLAY_SCALE_AUTO = 0,
  DISPLAY_SCALE_DEFAULT = 100,
  DISPLAY_SCALE_STEP = 25,
  DISPLAY_SCALE_MAX = 200,
};

static inline bool display_scale_valid(uint16_t scale) {
  return (scale >= DISPLAY_SCALE_DEFAULT && scale <= DISPLAY_SCALE_MAX &&
          scale % DISPLAY_SCALE_STEP == 0) != 0;
}

// Project a layout offset to physical pixels. UI offsets fit after scaling.
static inline uint32_t display_pixels(uint16_t scale, uint32_t units) {
  return (uint32_t)((((uint64_t)units * scale) + (DISPLAY_SCALE_DEFAULT / 2U)) /
                    DISPLAY_SCALE_DEFAULT);
}

// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/framebuffer.h"

// Internal desktop geometry. Callers keep all ends representable.
static inline bool rect_contains(FrameRect area, uint32_t x, uint32_t y) {
  return (x >= area.x && y >= area.y && x - area.x < area.width && y - area.y < area.height) != 0;
}

static inline FrameRect rect_intersection(FrameRect left, FrameRect right) {
  uint32_t x = left.x > right.x ? left.x : right.x;
  uint32_t y = left.y > right.y ? left.y : right.y;
  uint32_t end_x =
      left.x + left.width < right.x + right.width ? left.x + left.width : right.x + right.width;
  uint32_t end_y =
      left.y + left.height < right.y + right.height ? left.y + left.height : right.y + right.height;
  return x < end_x && y < end_y ? (FrameRect){x, y, end_x - x, end_y - y} : (FrameRect){0};
}

static inline FrameRect rect_cover(FrameRect left, FrameRect right) {
  if (left.width == 0) {
    return right;
  }
  if (right.width == 0) {
    return left;
  }
  uint32_t x = left.x < right.x ? left.x : right.x;
  uint32_t y = left.y < right.y ? left.y : right.y;
  uint32_t end_x =
      left.x + left.width > right.x + right.width ? left.x + left.width : right.x + right.width;
  uint32_t end_y =
      left.y + left.height > right.y + right.height ? left.y + left.height : right.y + right.height;
  return (FrameRect){x, y, end_x - x, end_y - y};
}

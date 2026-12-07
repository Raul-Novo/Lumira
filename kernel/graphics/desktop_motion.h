// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

#include "lumira/framebuffer.h"

enum {
  DESKTOP_UNIT_SCALE = 10000,
};

typedef struct DesktopPose {
  uint16_t scale;
  uint8_t opacity;
  uint8_t down;
} DesktopPose;

typedef enum DesktopMotion {
  DESKTOP_MOTION_LAUNCHER,
  DESKTOP_MOTION_WINDOW,
} DesktopMotion;

// Monotonic elapsed time, 8-bit coverage and scale in ten-thousandths.
// A finished transition returns an opaque, untransformed pose.
[[nodiscard]] DesktopPose
desktop_motion_sample(DesktopMotion motion, uint64_t elapsed_ns, uint16_t display_scale);
[[nodiscard]] DesktopPose desktop_motion_rest(void);

// Scale around the rectangle's centre, then apply the downward displacement.
[[nodiscard]] FrameRect desktop_motion_bounds(FrameRect bounds, DesktopPose pose);

// Project a boundary from the original pixel grid to the scaled pixel grid.
// A nonempty source extent and in-range boundary are required.
[[nodiscard]] uint32_t desktop_motion_edge(uint32_t edge, uint32_t source, uint32_t target);

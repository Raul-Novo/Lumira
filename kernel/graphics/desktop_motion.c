// SPDX-License-Identifier: MIT
#include "desktop_motion.h"

#include <stdint.h>

#include "lumira/display.h"
#include "lumira/framebuffer.h"

typedef struct MotionCurve {
  uint64_t duration_ns;
  uint32_t x1;
  uint32_t x2;
  uint32_t y1;
  uint32_t rise;
  uint32_t shrink;
} MotionCurve;

static const MotionCurve k_launcher = {UINT64_C(160000000), 2000, 2000, 8000, 8, 0};
static const MotionCurve k_window = {UINT64_C(170000000), 2000, 1000, 7000, 7, 80};

static uint32_t lerp(uint32_t from, uint32_t to, uint32_t progress);
static uint32_t bezier(uint32_t first, uint32_t second, uint32_t t);

DesktopPose
desktop_motion_sample(DesktopMotion motion, uint64_t elapsed_ns, uint16_t display_scale) {
  const MotionCurve* curve = motion == DESKTOP_MOTION_LAUNCHER ? &k_launcher : &k_window;
  if (elapsed_ns >= curve->duration_ns) {
    return desktop_motion_rest();
  }
  uint32_t time = (uint32_t)((elapsed_ns * DESKTOP_UNIT_SCALE) / curve->duration_ns);
  uint32_t low = 0;
  uint32_t high = DESKTOP_UNIT_SCALE;
  // CSS supplies x as elapsed progress. Invert x before evaluating y.
  while (low < high) {
    uint32_t mid = low + ((high - low) / 2U);
    if (bezier(curve->x1, curve->x2, mid) < time) {
      low = mid + 1;
    } else {
      high = mid;
    }
  }
  uint32_t eased = bezier(curve->y1, DESKTOP_UNIT_SCALE, low);
  uint32_t opacity = lerp(0, UINT8_MAX, eased);
  // Reserve full opacity for the frame at the exact end of the duration.
  if (opacity == UINT8_MAX) {
    --opacity;
  }
  return (DesktopPose){
      .scale = (uint16_t)lerp(DESKTOP_UNIT_SCALE - curve->shrink, DESKTOP_UNIT_SCALE, eased),
      .opacity = (uint8_t)opacity,
      .down = (uint8_t)lerp(display_pixels(display_scale, curve->rise), 0, eased),
  };
}

DesktopPose desktop_motion_rest(void) {
  return (DesktopPose){DESKTOP_UNIT_SCALE, UINT8_MAX, 0};
}

FrameRect desktop_motion_bounds(FrameRect bounds, DesktopPose pose) {
  uint32_t width = (uint32_t)((((uint64_t)bounds.width * pose.scale) + (DESKTOP_UNIT_SCALE / 2U)) /
                              DESKTOP_UNIT_SCALE);
  uint32_t height =
      (uint32_t)((((uint64_t)bounds.height * pose.scale) + (DESKTOP_UNIT_SCALE / 2U)) /
                 DESKTOP_UNIT_SCALE);
  return (FrameRect){bounds.x + ((bounds.width - width) / 2U),
                     bounds.y + ((bounds.height - height) / 2U) + pose.down,
                     width,
                     height};
}

uint32_t desktop_motion_edge(uint32_t edge, uint32_t source, uint32_t target) {
  return (uint32_t)((((uint64_t)edge * target) + source - 1U) / source);
}

static uint32_t lerp(uint32_t from, uint32_t to, uint32_t progress) {
  return (((DESKTOP_UNIT_SCALE - progress) * from) + (progress * to) + (DESKTOP_UNIT_SCALE / 2U)) /
         DESKTOP_UNIT_SCALE;
}

static uint32_t bezier(uint32_t first, uint32_t second, uint32_t t) {
  uint32_t middle = lerp(first, second, t);
  uint32_t head = lerp(lerp(0, first, t), middle, t);
  uint32_t tail = lerp(middle, lerp(second, DESKTOP_UNIT_SCALE, t), t);
  return lerp(head, tail, t);
}

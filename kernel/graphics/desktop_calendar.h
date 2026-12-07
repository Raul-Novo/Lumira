// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/civil_time.h"
#include "lumira/framebuffer.h"

typedef struct DesktopCalendarGeometry {
  FrameRect top_clock;
  FrameRect task_clock;
  FrameRect panel;
} DesktopCalendarGeometry;

typedef struct DesktopCalendar {
  CivilMinute now;
  CivilMonth month;
  bool available;
  bool visible;
} DesktopCalendar;

// Uses the validated desktop work area and scale.
[[nodiscard]] DesktopCalendarGeometry
desktop_calendar_geometry(FrameRect screen, FrameRect work, uint16_t scale);
[[nodiscard]] FrameRect desktop_calendar_button(FrameRect panel, uint16_t scale, bool next);
[[nodiscard]] bool desktop_calendar_clocks(const Framebuffer* frame,
                                           FrameRect clip,
                                           uint16_t scale,
                                           const DesktopCalendarGeometry* geometry,
                                           const DesktopCalendar* calendar);
[[nodiscard]] bool desktop_calendar_panel(const Framebuffer* frame,
                                          FrameRect clip,
                                          uint16_t scale,
                                          FrameRect panel,
                                          const DesktopCalendar* calendar);

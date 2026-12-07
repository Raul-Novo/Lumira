// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "desktop_launcher.h"
#include "lumira/framebuffer.h"

enum {
  DESKTOP_WORKSPACE_COUNT = 3,
  DESKTOP_OVERVIEW_SLOTS = DESKTOP_WORKSPACE_COUNT * DESKTOP_PAGE_COUNT,
};

typedef struct DesktopTask {
  uint64_t serial;  // Zero marks an empty slot.
  DesktopPage page;
  bool minimized;
} DesktopTask;

typedef struct DesktopOverview {
  DesktopTask tasks[DESKTOP_OVERVIEW_SLOTS];  // Column order, packed from the top.
  unsigned int selected;  // DESKTOP_OVERVIEW_SLOTS if no task is selected.
  bool visible;
} DesktopOverview;

typedef struct DesktopOverviewGeometry {
  FrameRect top_button;
  FrameRect task_button;
  FrameRect title;
  FrameRect close;
  FrameRect columns[DESKTOP_WORKSPACE_COUNT];
  FrameRect first_card;
  uint32_t row_step;
  uint32_t footer_baseline;
} DesktopOverviewGeometry;

// The caller passes the validated desktop work rectangle and scale.
[[nodiscard]] DesktopOverviewGeometry desktop_overview_geometry(FrameRect work, uint16_t scale);
[[nodiscard]] FrameRect desktop_overview_card(const DesktopOverviewGeometry* geometry,
                                              unsigned int slot);
[[nodiscard]] unsigned int desktop_overview_at(const DesktopOverviewGeometry* geometry,
                                               const DesktopOverview* overview,
                                               uint32_t x,
                                               uint32_t y);
[[nodiscard]] unsigned int desktop_overview_count(const DesktopOverview* overview);
[[nodiscard]] uint32_t desktop_overview_footer(const DesktopOverviewGeometry* geometry,
                                               const DesktopOverview* overview);
void desktop_overview_step(DesktopOverview* overview, bool backward);

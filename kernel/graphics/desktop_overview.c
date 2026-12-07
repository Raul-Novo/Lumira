// SPDX-License-Identifier: MIT
#include "desktop_overview.h"

#include <stdbool.h>
#include <stdint.h>

#include "desktop_launcher.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "rect.h"

DesktopOverviewGeometry desktop_overview_geometry(FrameRect work, uint16_t scale) {
  uint32_t inset = display_pixels(scale, 24);
  uint32_t gap = display_pixels(scale, 13);
  uint32_t width = work.width - (2U * inset);
  uint32_t maximum_width = display_pixels(scale, 1100);
  if (width > maximum_width) {
    width = maximum_width;
  }
  uint32_t left = work.x + ((work.width - width) / 2U);
  uint32_t column_width =
      (width - ((DESKTOP_WORKSPACE_COUNT - 1U) * gap)) / DESKTOP_WORKSPACE_COUNT;
  uint32_t rows_top = display_pixels(scale, 80);
  uint32_t row_gap = display_pixels(scale, 9);
  uint32_t footer = display_pixels(scale, 29);
  uint32_t height = (work.height - rows_top - footer - ((DESKTOP_PAGE_COUNT - 1U) * row_gap)) /
                    DESKTOP_PAGE_COUNT;
  uint32_t maximum_height = display_pixels(scale, 104);
  if (height > maximum_height) {
    height = maximum_height;
  }
  uint32_t first_y = work.y + rows_top;
  uint32_t close = display_pixels(scale, 30);
  DesktopOverviewGeometry geometry = {
      .top_button = {display_pixels(scale, 262),
                     display_pixels(scale, 8),
                     display_pixels(scale, 32),
                     display_pixels(scale, 26)},
      .task_button = {display_pixels(scale, 495),
                      work.y + work.height + display_pixels(scale, 12),
                      display_pixels(scale, 22),
                      display_pixels(scale, 31)},
      .title = {left, work.y + inset, width, display_pixels(scale, 28)},
      .close = {left + width - close, work.y + inset, close, close},
      .first_card = {left, first_y, column_width, height},
      .row_step = height + row_gap,
      .footer_baseline = first_y + height + display_pixels(scale, 21),
  };
  for (unsigned int i = 0; i < DESKTOP_WORKSPACE_COUNT; ++i) {
    geometry.columns[i] = (FrameRect){left + (i * (column_width + gap)),
                                      work.y + display_pixels(scale, 55),
                                      column_width,
                                      display_pixels(scale, 20)};
  }
  return geometry;
}

FrameRect desktop_overview_card(const DesktopOverviewGeometry* geometry, unsigned int slot) {
  if (slot >= DESKTOP_OVERVIEW_SLOTS) {
    return (FrameRect){0};
  }
  FrameRect card = geometry->first_card;
  card.x = geometry->columns[slot / DESKTOP_PAGE_COUNT].x;
  card.y += (slot % DESKTOP_PAGE_COUNT) * geometry->row_step;
  return card;
}

unsigned int desktop_overview_at(const DesktopOverviewGeometry* geometry,
                                 const DesktopOverview* overview,
                                 uint32_t x,
                                 uint32_t y) {
  for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
    if (overview->tasks[i].serial != 0 && rect_contains(desktop_overview_card(geometry, i), x, y)) {
      return i;
    }
  }
  return DESKTOP_OVERVIEW_SLOTS;
}

unsigned int desktop_overview_count(const DesktopOverview* overview) {
  unsigned int count = 0;
  for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
    count += overview->tasks[i].serial == 0 ? 0U : 1U;
  }
  return count;
}

uint32_t desktop_overview_footer(const DesktopOverviewGeometry* geometry,
                                 const DesktopOverview* overview) {
  unsigned int last_row = 0;
  for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
    unsigned int row = i % DESKTOP_PAGE_COUNT;
    if (overview->tasks[i].serial != 0 && row > last_row) {
      last_row = row;
    }
  }
  return geometry->footer_baseline + (last_row * geometry->row_step);
}

void desktop_overview_step(DesktopOverview* overview, bool backward) {
  unsigned int slot = overview->selected;
  if (slot >= DESKTOP_OVERVIEW_SLOTS) {
    slot = backward ? 0U : DESKTOP_OVERVIEW_SLOTS - 1U;
  }
  unsigned int step = backward ? DESKTOP_OVERVIEW_SLOTS - 1U : 1U;
  for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
    slot = (slot + step) % DESKTOP_OVERVIEW_SLOTS;
    if (overview->tasks[slot].serial != 0) {
      overview->selected = slot;
      return;
    }
  }
  overview->selected = DESKTOP_OVERVIEW_SLOTS;
}

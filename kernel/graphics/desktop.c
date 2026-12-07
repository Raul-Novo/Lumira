// SPDX-License-Identifier: MIT
#include "desktop.h"

#include <stddef.h>
#include <stdint.h>

#include "desktop_calendar.h"
#include "desktop_launcher.h"
#include "desktop_motion.h"
#include "desktop_overview.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "lumira/utf8.h"
#include "rect.h"
#include "text.h"

enum {
  DESKTOP_MIN_WIDTH = 640,
  DESKTOP_MIN_HEIGHT = 360,
  DESKTOP_PANEL_HEIGHT = 216,
  DESKTOP_PANEL_MARGIN = 24,
  DESKTOP_WORKSPACE_LEFT = 132,
  DESKTOP_WORKSPACE_TOP = 8,
  DESKTOP_WORKSPACE_WIDTH = 38,
  DESKTOP_WORKSPACE_HEIGHT = 26,
  DESKTOP_WORKSPACE_GAP = 3,
  DESKTOP_TILE_GAP = 8,
  DESKTOP_TILING_BUTTON_WIDTH = 102,
  DESKTOP_TILING_BUTTON_GAP = 12,
  DESKTOP_TASK_BUTTON_LEFT = 112,
  DESKTOP_TASK_BUTTON_WIDTH = 124,
  DESKTOP_TASK_BUTTON_GAP = 4,
  DESKTOP_SYSTEM_WIDTH = 780,
  DESKTOP_SYSTEM_HEIGHT = 590,
  DESKTOP_SYSTEM_EDGE = 10,
  DESKTOP_LAUNCHER_WIDTH = 455,
  DESKTOP_LAUNCHER_HEIGHT = 252,
  DESKTOP_LAUNCHER_COLUMNS = 2,
  DESKTOP_LAUNCHER_GAP = 10,
  DESKTOP_LAUNCHER_INSET = 17,
  DESKTOP_SEARCH_TOP = 48,
  DESKTOP_SEARCH_HEIGHT = 39,
  DESKTOP_LAUNCH_ITEM_TOP = 104,
  DESKTOP_LAUNCH_ITEM_GAP = 10,
  DESKTOP_LAUNCH_ITEM_HEIGHT = 64,
  DESKTOP_MOTION_ROW_TOP = 118,
  DESKTOP_MOTION_ROW_HEIGHT = 64,
  DESKTOP_SWITCH_WIDTH = 40,
  DESKTOP_SWITCH_HEIGHT = 23,
};

static const uint32_t k_bar = 0x171b29U;
static const uint32_t k_surface = 0x1b1e2dU;
static const uint32_t k_title = 0x222637U;
static const uint32_t k_border = 0x40465fU;
static const uint32_t k_text = 0xe9ebf7U;
static const uint32_t k_muted = 0xa9b0c8U;
static const uint32_t k_accent = 0x9aa7fbU;
static const uint32_t k_switch_off = 0x34384bU;

typedef struct Canvas {
  const Framebuffer* frame;
  const FrameLayout* display;
  FrameRect clip;
  uint16_t scale;
} Canvas;

static bool
fill(const Canvas* canvas, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color);
static bool fits(const FrameLayout* layout, uint16_t scale);
static uint16_t estimate_scale(const FrameLayout* layout, DisplaySize monitor);
static bool draw_background(const Canvas* canvas, const FrameBgrImage* wallpaper);
static bool draw_snap_guide(const Canvas* canvas, FrameRect area);
static bool paint_snap_strip(const Canvas* canvas, FrameRect strip, uint32_t side);
static bool draw_bars(const Canvas* canvas, const DesktopGeometry* geometry);
static bool
draw_workspaces(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene);
static bool draw_tiling_button(const Canvas* canvas, FrameRect button, bool active);
static bool layout_tiles(const DesktopGeometry* geometry,
                         const DesktopPage* pages,
                         unsigned int count,
                         unsigned int columns,
                         unsigned int wide,
                         FrameRect* out);
static bool draw_brand_mark(const Canvas* canvas, uint32_t x, uint32_t y, uint32_t units);
static bool
draw_launcher(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene);
static bool
draw_launcher_surface(const Canvas* canvas, FrameRect panel, const DesktopLauncher* launch);
static bool
draw_launch_item(const Canvas* canvas, FrameRect item, const DesktopApp* app, bool focused);
static bool draw_search(const Canvas* canvas, FrameRect panel, const DesktopLauncher* launch);
static bool draw_search_icon(const Canvas* canvas, uint32_t x, uint32_t y);
static bool draw_query_text(const Canvas* canvas, FrameRect field, const DesktopLauncher* launch);
static bool draw_window(const Canvas* canvas,
                        const DesktopScene* scene,
                        const DesktopWindow* window,
                        bool focused);
static bool
draw_task_buttons(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene);
static bool
draw_calendar(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene);
static bool
draw_overview(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene);
static bool draw_overview_heading(const Canvas* canvas,
                                  const DesktopOverviewGeometry* geometry,
                                  const DesktopOverview* overview);
static bool draw_overview_columns(const Canvas* canvas,
                                  const DesktopOverviewGeometry* geometry,
                                  const DesktopScene* scene);
static bool draw_overview_card(const Canvas* canvas,
                               FrameRect card,
                               const DesktopTask* task,
                               bool focused,
                               bool hovered);
static bool draw_overview_button(const Canvas* canvas, FrameRect button, bool active);
static bool draw_window_icon(const Canvas* canvas, uint32_t x, uint32_t y);
static bool blend_layer(const Canvas* canvas,
                        const Framebuffer* layer,
                        FrameRect source,
                        FrameRect destination,
                        FrameRect ink,
                        uint8_t opacity);
static bool draw_cursor(const Canvas* canvas, uint32_t x, uint32_t y);
static bool draw_resize_cursor(const Canvas* canvas, uint32_t x, uint32_t y);
static bool draw_resize_grip(const Canvas* canvas, FrameRect panel);
static bool draw_panel(const Canvas* canvas,
                       FrameRect panel,
                       const DesktopScene* scene,
                       const DesktopWindow* window,
                       bool focused);
static bool draw_contents(const Canvas* canvas,
                          FrameRect panel,
                          const DesktopScene* scene,
                          const DesktopWindow* window,
                          bool focused);
static bool draw_accessibility(const Canvas* canvas,
                               FrameRect panel,
                               const DesktopScene* scene,
                               bool control_focused);
static bool
draw_chrome(const Canvas* canvas, FrameRect panel, DesktopControl control, bool maximized);
static bool draw_maximize_icon(const Canvas* canvas, FrameRect button, bool maximized);
static bool draw_window_outline(const Canvas* canvas, FrameRect icon);
static bool draw_system(const Canvas* canvas, FrameRect panel, const DesktopSystemInfo* system);
static bool draw_system_hero(const Canvas* canvas, FrameRect card, bool compact);
static bool draw_system_summary(const Canvas* canvas,
                                FrameRect row,
                                const DesktopSystemInfo* system,
                                bool compact);
static bool
draw_system_details(const Canvas* canvas, FrameRect row, const DesktopSystemInfo* system);
static bool
draw_system_diagnostics(const Canvas* canvas, FrameRect row, const DesktopSystemInfo* system);
static FrameRect left_detail(FrameRect row, uint32_t gap);
static bool draw_detail(const Canvas* canvas, FrameRect card, const char* label, const char* value);
static bool
draw_detail_value(const Canvas* canvas, FrameRect card, uint32_t baseline, const char* value);
static bool draw_card(const Canvas* canvas, FrameRect card);
static bool fill_rounded(const Canvas* canvas, FrameRect area, uint32_t radius, uint32_t color);
static uint32_t circle_inset(uint32_t diameter, uint32_t dy);
static bool draw_motion_switch(const Canvas* canvas, FrameRect row, const DesktopScene* scene);
static bool fill_capsule(const Canvas* canvas, FrameRect area, uint32_t color);
static bool draw_mode(const Canvas* canvas, uint32_t x, uint32_t y);
static bool draw_text(const Canvas* canvas,
                      uint32_t x,
                      uint32_t baseline,
                      const char* utf8,
                      UiFontSize size,
                      uint32_t color);
static bool center_text(const Canvas* canvas,
                        FrameRect area,
                        uint32_t baseline,
                        const char* utf8,
                        UiFontSize size,
                        uint32_t color);
static size_t byte_count(const char* utf8);
static char* write_number(char* dest, uint64_t number);
static void write_resolution(char* dest, const FrameLayout* layout);

uint16_t desktop_pick_scale(const FrameLayout* layout, DisplaySize monitor, uint16_t requested) {
  uint16_t scale = display_scale_valid(requested) ? requested : estimate_scale(layout, monitor);
  while (scale > DISPLAY_SCALE_DEFAULT && !fits(layout, scale)) {
    scale = (uint16_t)(scale - DISPLAY_SCALE_STEP);
  }
  return scale;
}

static uint16_t estimate_scale(const FrameLayout* layout, DisplaySize monitor) {
  enum {
    DPI_REFERENCE = 96,
    DPI_STEP = 24,
    TENTHS_MM_PER_INCH = 254
  };
  if (layout == NULL || monitor.width_mm == 0 || monitor.height_mm == 0) {
    return DISPLAY_SCALE_DEFAULT;
  }
  // Millimetres are converted to tenths so the inch ratio remains integral.
  uint64_t horizontal =
      ((uint64_t)TENTHS_MM_PER_INCH * layout->width) / ((uint64_t)monitor.width_mm * 10U);
  uint64_t vertical =
      ((uint64_t)TENTHS_MM_PER_INCH * layout->height) / ((uint64_t)monitor.height_mm * 10U);
  uint64_t dpi = horizontal < vertical ? horizontal : vertical;
  if (dpi <= DPI_REFERENCE) {
    return DISPLAY_SCALE_DEFAULT;
  }
  uint64_t scale = ((dpi + (DPI_STEP / 2U)) / DPI_STEP) * DISPLAY_SCALE_STEP;
  return scale >= DISPLAY_SCALE_MAX ? DISPLAY_SCALE_MAX : (uint16_t)scale;
}

static bool fits(const FrameLayout* layout, uint16_t scale) {
  return (layout != NULL && layout->width >= display_pixels(scale, DESKTOP_MIN_WIDTH) &&
          layout->height >= display_pixels(scale, DESKTOP_MIN_HEIGHT)) != 0;
}

bool desktop_geometry(const FrameLayout* layout, uint16_t scale, DesktopGeometry* out_geometry) {
  if (out_geometry == NULL || !display_scale_valid(scale) || !fits(layout, scale) ||
      layout->width > INT32_MAX - 64U || layout->height > INT32_MAX - 64U) {
    return false;
  }
  uint32_t width = layout->width;
  uint32_t height = layout->height;
  uint32_t top = display_pixels(scale, DESKTOP_TOP_BAR);
  uint32_t taskbar = height - display_pixels(scale, DESKTOP_TASKBAR);
  uint32_t panel_width = (uint32_t)((UINT64_C(3) * width) / 5U);
  uint32_t panel_height = display_pixels(scale, DESKTOP_PANEL_HEIGHT);
  uint32_t work_height = taskbar - top;
  uint32_t launcher_y =
      taskbar - display_pixels(scale, DESKTOP_LAUNCHER_HEIGHT + DESKTOP_LAUNCHER_GAP);
  uint32_t inset = display_pixels(scale, DESKTOP_SYSTEM_EDGE);
  uint32_t maximize_inset = display_pixels(scale, DESKTOP_MAXIMIZED_INSET);
  uint32_t system_width = display_pixels(scale, DESKTOP_SYSTEM_WIDTH);
  uint32_t available_width = width - (2U * display_pixels(scale, DESKTOP_PANEL_MARGIN));
  if (system_width > available_width) {
    system_width = available_width;
  }
  uint32_t system_height = display_pixels(scale, DESKTOP_SYSTEM_HEIGHT);
  if (system_height > work_height - (2U * inset)) {
    system_height = work_height - (2U * inset);
  }
  *out_geometry = (DesktopGeometry){
      .screen = {0, 0, width, height},
      .work = {0, top, width, work_height},
      .start = {display_pixels(scale, 16),
                taskbar + display_pixels(scale, 12),
                display_pixels(scale, 84),
                display_pixels(scale, 31)},
      .launcher = {display_pixels(scale, 16),
                   launcher_y < top ? top : launcher_y,
                   display_pixels(scale, DESKTOP_LAUNCHER_WIDTH),
                   display_pixels(scale, DESKTOP_LAUNCHER_HEIGHT)},
      .initial_panel = {(width - panel_width) / 2U,
                        top + ((work_height - panel_height) / 2U),
                        panel_width,
                        panel_height},
      .system_panel = {(width - system_width) / 2U,
                       top + ((work_height - system_height) / 2U),
                       system_width,
                       system_height},
      .maximized_panel = {maximize_inset,
                          top + maximize_inset,
                          width - (2U * maximize_inset),
                          work_height - (2U * maximize_inset)},
      .scale = scale,
  };
  for (unsigned int i = 0; i < DESKTOP_WORKSPACE_COUNT; ++i) {
    const uint32_t left =
        DESKTOP_WORKSPACE_LEFT + (i * (DESKTOP_WORKSPACE_WIDTH + DESKTOP_WORKSPACE_GAP));
    out_geometry->workspaces[i] = (FrameRect){display_pixels(scale, left),
                                              display_pixels(scale, DESKTOP_WORKSPACE_TOP),
                                              display_pixels(scale, DESKTOP_WORKSPACE_WIDTH),
                                              display_pixels(scale, DESKTOP_WORKSPACE_HEIGHT)};
  }
  for (unsigned int i = 0; i < DESKTOP_PAGE_COUNT; ++i) {
    uint32_t left =
        DESKTOP_TASK_BUTTON_LEFT + (i * (DESKTOP_TASK_BUTTON_WIDTH + DESKTOP_TASK_BUTTON_GAP));
    out_geometry->task_buttons[i] = (FrameRect){display_pixels(scale, left),
                                                taskbar + display_pixels(scale, 8),
                                                display_pixels(scale, DESKTOP_TASK_BUTTON_WIDTH),
                                                display_pixels(scale, 39)};
  }
  out_geometry->calendar =
      desktop_calendar_geometry(out_geometry->screen, out_geometry->work, scale);
  uint32_t button_width = display_pixels(scale, DESKTOP_TILING_BUTTON_WIDTH);
  uint32_t button_gap = display_pixels(scale, DESKTOP_TILING_BUTTON_GAP);
  out_geometry->tiling_button =
      (FrameRect){out_geometry->calendar.top_clock.x - button_width - button_gap,
                  display_pixels(scale, DESKTOP_WORKSPACE_TOP),
                  button_width,
                  display_pixels(scale, DESKTOP_WORKSPACE_HEIGHT)};
  out_geometry->overview = desktop_overview_geometry(out_geometry->work, scale);
  return true;
}

bool desktop_layer_layout(const FrameLayout* display, uint16_t scale, FrameLayout* out_layer) {
  DesktopGeometry geometry;
  size_t display_bytes;
  if (out_layer == NULL || !framebuffer_footprint(display, &display_bytes) ||
      !desktop_geometry(display, scale, &geometry)) {
    return false;
  }
  FrameLayout layer = *display;
  layer.width = geometry.work.width;
  layer.height = geometry.work.height;
  layer.pitch = layer.width * (layer.bpp / 8U);
  *out_layer = layer;
  return true;
}

unsigned int desktop_workspace_at(const DesktopGeometry* geometry, uint32_t x, uint32_t y) {
  for (unsigned int i = 0; i < DESKTOP_WORKSPACE_COUNT; ++i) {
    if (rect_contains(geometry->workspaces[i], x, y)) {
      return i;
    }
  }
  return DESKTOP_WORKSPACE_COUNT;
}

FrameRect desktop_window_bounds(const DesktopWindow* window, uint16_t scale) {
  FrameRect ink = window->panel;
  ink.width += display_pixels(scale, DESKTOP_SHADOW_X);
  ink.height += display_pixels(scale, DESKTOP_SHADOW_Y);
  return desktop_motion_bounds(ink, window->pose);
}

FrameRect desktop_window_body(const DesktopWindow* window, uint16_t scale) {
  FrameRect bounds = desktop_window_bounds(window, scale);
  uint32_t width = window->panel.width;
  uint32_t height = window->panel.height;
  bounds.width =
      desktop_motion_edge(width, width + display_pixels(scale, DESKTOP_SHADOW_X), bounds.width);
  bounds.height =
      desktop_motion_edge(height, height + display_pixels(scale, DESKTOP_SHADOW_Y), bounds.height);
  return bounds;
}

FrameRect desktop_resize_corner(FrameRect panel, uint16_t scale) {
  uint32_t size = display_pixels(scale, DESKTOP_RESIZE_CORNER);
  return (FrameRect){panel.x + panel.width - size, panel.y + panel.height - size, size, size};
}

FrameRect desktop_placement_rect(const DesktopGeometry* geometry, DesktopPlacement placement) {
  const FrameRect full = geometry->maximized_panel;
  uint32_t gap = display_pixels(geometry->scale, DESKTOP_TILE_GAP);
  uint32_t left = (full.width - gap) / 2U;
  switch (placement) {
    case DESKTOP_PLACEMENT_MAXIMIZED:
      return full;
    case DESKTOP_PLACEMENT_LEFT:
      return (FrameRect){full.x, full.y, left, full.height};
    case DESKTOP_PLACEMENT_RIGHT:
      return (FrameRect){full.x + left + gap, full.y, full.width - left - gap, full.height};
    case DESKTOP_PLACEMENT_FLOATING:
    case DESKTOP_PLACEMENT_TILE:
      return (FrameRect){0};
  }
  return (FrameRect){0};
}

FrameRect desktop_window_minimum(DesktopPage page, uint16_t scale) {
  bool system = page == DESKTOP_PAGE_SYSTEM;
  return (FrameRect){
      0,
      0,
      display_pixels(scale, system ? DESKTOP_SYSTEM_MIN_WIDTH : DESKTOP_WINDOW_MIN_WIDTH),
      display_pixels(scale, system ? DESKTOP_SYSTEM_MIN_HEIGHT : DESKTOP_WINDOW_MIN_HEIGHT)};
}

bool desktop_tile_layout(const DesktopGeometry* geometry,
                         const DesktopPage* pages,
                         unsigned int count,
                         FrameRect* out) {
  if (geometry == NULL || pages == NULL || count == 0 || count > DESKTOP_PAGE_COUNT ||
      out == NULL) {
    return false;
  }
  unsigned int columns = count == 1 ? 1U : 2U;
  if (layout_tiles(geometry, pages, count, columns, count, out)) {
    return true;
  }
  if (count == 3) {
    for (unsigned int i = 0; i < count; ++i) {
      if (pages[i] == DESKTOP_PAGE_SYSTEM &&
          layout_tiles(geometry, pages, count, columns, i, out)) {
        return true;
      }
    }
  }
  return layout_tiles(geometry, pages, count, 1, count, out);
}

static bool layout_tiles(const DesktopGeometry* geometry,
                         const DesktopPage* pages,
                         unsigned int count,
                         unsigned int columns,
                         unsigned int wide,
                         FrameRect* out) {
  FrameRect area = geometry->maximized_panel;
  uint32_t gap = display_pixels(geometry->scale, DESKTOP_TILE_GAP);
  unsigned int rows = (count + columns - 1U) / columns;
  uint32_t width = area.width - ((columns - 1U) * gap);
  uint32_t height = area.height - ((rows - 1U) * gap);
  FrameRect candidates[DESKTOP_PAGE_COUNT];
  unsigned int slot = 0;
  for (unsigned int i = 0; i < count; ++i) {
    unsigned int cell = i == wide ? count - 1U : slot++;
    unsigned int col = cell % columns;
    unsigned int row = cell / columns;
    uint32_t left = (uint32_t)((uint64_t)width * col / columns);
    uint32_t top = (uint32_t)((uint64_t)height * row / rows);
    uint32_t right = (uint32_t)((uint64_t)width * (col + 1U) / columns);
    uint32_t bottom = (uint32_t)((uint64_t)height * (row + 1U) / rows);
    FrameRect tile = {area.x + left + (col * gap),
                      area.y + top + (row * gap),
                      i == wide ? area.width : right - left,
                      bottom - top};
    FrameRect minimum = desktop_window_minimum(pages[i], geometry->scale);
    if (tile.width < minimum.width || tile.height < minimum.height) {
      return false;
    }
    candidates[i] = tile;
  }
  for (unsigned int i = 0; i < count; ++i) {
    out[i] = candidates[i];
  }
  return true;
}

const DesktopWindow* desktop_scene_focus(const DesktopScene* scene) {
  for (unsigned int i = scene->window_count; i != 0; --i) {
    if (!scene->windows[i - 1U].minimized) {
      return &scene->windows[i - 1U];
    }
  }
  return NULL;
}

unsigned int desktop_scene_visible_count(const DesktopScene* scene) {
  unsigned int count = 0;
  for (unsigned int i = 0; i < scene->window_count; ++i) {
    count += scene->windows[i].minimized ? 0U : 1U;
  }
  return count;
}

FrameRect desktop_chrome_button(FrameRect panel, uint16_t scale, DesktopControl control) {
  if (control < DESKTOP_CONTROL_CLOSE || control > DESKTOP_CONTROL_MINIMIZE) {
    return (FrameRect){0};
  }
  uint32_t width = display_pixels(scale, DESKTOP_CHROME_WIDTH);
  // The control slots are numbered inward from the right edge.
  uint32_t offset = (uint32_t)control * width;
  return (FrameRect){panel.x + panel.width - offset,
                     panel.y,
                     width,
                     display_pixels(scale, DESKTOP_TITLE_BAR)};
}

const DesktopWindow* desktop_scene_window(const DesktopScene* scene, DesktopPage page) {
  for (unsigned int i = 0; i < scene->window_count; ++i) {
    if (scene->windows[i].page == page) {
      return &scene->windows[i];
    }
  }
  return NULL;
}

FrameRect
desktop_task_button(const DesktopGeometry* geometry, const DesktopScene* scene, DesktopPage page) {
  unsigned int slot = 0;
  bool present = false;
  for (unsigned int i = 0; i < scene->window_count; ++i) {
    DesktopPage open = scene->windows[i].page;
    slot += open < page ? 1U : 0U;
    present = (present || open == page) != 0;
  }
  return present ? geometry->task_buttons[slot] : (FrameRect){0};
}

FrameRect desktop_launcher_bounds(const DesktopGeometry* geometry, const DesktopScene* scene) {
  return desktop_motion_bounds(geometry->launcher, scene->launcher_pose);
}

FrameRect desktop_calendar_bounds(const DesktopGeometry* geometry, const DesktopScene* scene) {
  return desktop_motion_bounds(geometry->calendar.panel, scene->calendar_pose);
}

FrameRect desktop_launch_item(FrameRect launcher, uint16_t scale, unsigned int index) {
  uint32_t inset = display_pixels(scale, DESKTOP_LAUNCHER_INSET);
  uint32_t gap = display_pixels(scale, DESKTOP_LAUNCH_ITEM_GAP);
  uint32_t item_width = (launcher.width - (2U * inset) - gap) / DESKTOP_LAUNCHER_COLUMNS;
  uint32_t item_height = display_pixels(scale, DESKTOP_LAUNCH_ITEM_HEIGHT);
  uint32_t column = index % DESKTOP_LAUNCHER_COLUMNS;
  uint32_t row = index / DESKTOP_LAUNCHER_COLUMNS;
  return (FrameRect){launcher.x + inset + ((item_width + gap) * column),
                     launcher.y + display_pixels(scale, DESKTOP_LAUNCH_ITEM_TOP) +
                         ((item_height + gap) * row),
                     item_width,
                     item_height};
}

FrameRect desktop_motion_row(FrameRect panel, uint16_t scale) {
  uint32_t margin = display_pixels(scale, DESKTOP_PANEL_MARGIN);
  return (FrameRect){panel.x + margin,
                     panel.y + display_pixels(scale, DESKTOP_MOTION_ROW_TOP),
                     panel.width - (2U * margin),
                     display_pixels(scale, DESKTOP_MOTION_ROW_HEIGHT)};
}

bool desktop_draw(const Framebuffer* frame) {
  if (frame == NULL) {
    return false;
  }
  DesktopGeometry geometry;
  if (!desktop_geometry(&frame->layout, DISPLAY_SCALE_DEFAULT, &geometry)) {
    FrameRect screen = {0, 0, frame->layout.width, frame->layout.height};
    return framebuffer_fill(frame, screen, k_surface);
  }
  DesktopScene scene = {
      .windows = {{.panel = geometry.initial_panel, .pose = desktop_motion_rest()}},
      .window_count = 1,
  };
  return desktop_render(frame, &geometry, &scene, geometry.screen);
}

bool desktop_render(const Framebuffer* frame,
                    const DesktopGeometry* geometry,
                    const DesktopScene* scene,
                    FrameRect damage) {
  if (scene->window_count > DESKTOP_PAGE_COUNT) {
    return false;
  }
  Canvas canvas = {frame, &frame->layout, damage, geometry->scale};
  if (!draw_background(&canvas, scene->wallpaper) || !draw_bars(&canvas, geometry) ||
      (scene->interactive && !draw_workspaces(&canvas, geometry, scene))) {
    return false;
  }
  const DesktopWindow* front = desktop_scene_focus(scene);
  Canvas windows = canvas;
  windows.clip = rect_intersection(damage, geometry->work);
  for (unsigned int i = 0; i < scene->window_count; ++i) {
    const DesktopWindow* window = &scene->windows[i];
    if (window->minimized || (scene->stacked_tiles && window != front)) {
      continue;
    }
    Canvas pane = windows;
    if (scene->tiling && !scene->stacked_tiles) {
      // Keep the shadow and opening animation inside this tile and its gap.
      uint32_t gap = display_pixels(geometry->scale, DESKTOP_TILE_GAP);
      FrameRect cell = window->panel;
      cell.width += gap;
      cell.height += gap;
      pane.clip = rect_intersection(pane.clip, cell);
    }
    if (!draw_window(&pane, scene, window, window == front)) {
      return false;
    }
  }
  if (!scene->interactive) {
    return true;
  }
  if (!draw_tiling_button(&canvas, geometry->tiling_button, scene->tiling) ||
      !draw_snap_guide(&windows, scene->snap_guide) ||
      !draw_task_buttons(&canvas, geometry, scene) || !draw_launcher(&canvas, geometry, scene) ||
      !draw_calendar(&canvas, geometry, scene) ||
      !desktop_calendar_clocks(frame,
                               damage,
                               geometry->scale,
                               &geometry->calendar,
                               &scene->calendar) ||
      !draw_overview(&canvas, geometry, scene)) {
    return false;
  }
  if (scene->resize_cursor) {
    return draw_resize_cursor(&canvas, scene->cursor_x, scene->cursor_y);
  }
  return draw_cursor(&canvas, scene->cursor_x, scene->cursor_y);
}

static bool draw_tiling_button(const Canvas* canvas, FrameRect button, bool active) {
  if (rect_intersection(canvas->clip, button).width == 0) {
    return true;
  }
  uint32_t radius = display_pixels(canvas->scale, 4);
  uint32_t edge = display_pixels(canvas->scale, 1);
  FrameRect inside = {button.x + edge,
                      button.y + edge,
                      button.width - (2U * edge),
                      button.height - (2U * edge)};
  return (fill_rounded(canvas, button, radius, active ? k_accent : k_border) &&
          fill_rounded(canvas, inside, radius - edge, active ? 0x2b2e40U : k_title) &&
          center_text(canvas,
                      button,
                      button.y + display_pixels(canvas->scale, 17),
                      active ? "MOSAICO" : "FLOTANTE",
                      UI_FONT_CAPTION,
                      active ? k_accent : k_muted)) != 0;
}

static bool draw_snap_guide(const Canvas* canvas, FrameRect area) {
  if (rect_intersection(canvas->clip, area).width == 0) {
    return true;
  }
  uint32_t edge = display_pixels(canvas->scale, 2);
  uint32_t radius = display_pixels(canvas->scale, 7);
  // The straight sides are painted as rectangles. Only the corners need
  // scanlines, so a pointer update does not allocate or copy another surface.
  uint32_t middle = area.height - (2U * radius);
  if (!paint_snap_strip(canvas, (FrameRect){area.x, area.y + radius, area.width, middle}, edge)) {
    return false;
  }
  for (uint32_t row = 0; row < radius; ++row) {
    uint32_t dy = (2U * (radius - row)) - 1U;
    uint32_t inset = circle_inset(2U * radius, dy);
    uint32_t side = row < edge ? 0 : edge + circle_inset(2U * (radius - edge), dy) - inset;
    FrameRect top = {area.x + inset, area.y + row, area.width - (2U * inset), 1};
    FrameRect bottom = {top.x, area.y + area.height - row - 1U, top.width, 1};
    if (!paint_snap_strip(canvas, top, side) || !paint_snap_strip(canvas, bottom, side)) {
      return false;
    }
  }
  return true;
}

// Zero side width means the entire strip belongs to the top or bottom border.
static bool paint_snap_strip(const Canvas* canvas, FrameRect strip, uint32_t side) {
  if (side == 0) {
    return fill(canvas, strip.x, strip.y, strip.width, strip.height, k_accent);
  }
  enum {
    GUIDE_OPACITY = 38
  };  // 15 percent of the theme accent.
  FrameRect center = {strip.x + side, strip.y, strip.width - (2U * side), strip.height};
  FrameRect shade = rect_intersection(canvas->clip, center);
  return ((shade.width == 0 || framebuffer_shade(canvas->frame, shade, k_accent, GUIDE_OPACITY)) &&
          fill(canvas, strip.x, strip.y, side, strip.height, k_accent) &&
          fill(canvas, strip.x + strip.width - side, strip.y, side, strip.height, k_accent)) != 0;
}

static bool
draw_overview(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene) {
  const DesktopOverviewGeometry* layout = &geometry->overview;
  bool active = scene->overview.visible;
  if (!draw_overview_button(canvas, layout->top_button, active) ||
      !draw_overview_button(canvas, layout->task_button, active)) {
    return false;
  }
  FrameRect area = rect_intersection(canvas->clip, geometry->work);
  if (!active || area.width == 0) {
    return true;
  }
  return (framebuffer_shade(canvas->frame, area, 0x0c0f1bU, 230) &&
          draw_overview_heading(canvas, layout, &scene->overview) &&
          draw_overview_columns(canvas, layout, scene)) != 0;
}

static bool draw_overview_heading(const Canvas* canvas,
                                  const DesktopOverviewGeometry* geometry,
                                  const DesktopOverview* overview) {
  FrameRect title = geometry->title;
  FrameRect close = geometry->close;
  uint16_t scale = canvas->scale;
  return (draw_text(canvas,
                    title.x,
                    title.y + display_pixels(scale, 22),
                    "Vista de tareas",
                    UI_FONT_HEADING,
                    0xedf0fcU) &&
          fill_rounded(canvas, close, display_pixels(scale, 5), k_title) &&
          center_text(canvas,
                      close,
                      close.y + display_pixels(scale, 20),
                      "×",
                      UI_FONT_LABEL,
                      k_text) &&
          draw_text(canvas,
                    title.x,
                    desktop_overview_footer(geometry, overview),
                    "Tab para recorrer · Intro para activar · Esc para cerrar",
                    UI_FONT_CAPTION,
                    0xaab4cbU)) != 0;
}

static bool draw_overview_columns(const Canvas* canvas,
                                  const DesktopOverviewGeometry* geometry,
                                  const DesktopScene* scene) {
  static const char* const k_labels[DESKTOP_WORKSPACE_COUNT] = {
      "Espacio 01",
      "Espacio 02",
      "Espacio 03",
  };
  unsigned int hot =
      desktop_overview_at(geometry, &scene->overview, scene->cursor_x, scene->cursor_y);
  for (unsigned int i = 0; i < DESKTOP_WORKSPACE_COUNT; ++i) {
    FrameRect column = geometry->columns[i];
    unsigned int first = i * DESKTOP_PAGE_COUNT;
    if (!draw_text(canvas,
                   column.x,
                   column.y + display_pixels(canvas->scale, 15),
                   k_labels[i],
                   UI_FONT_LABEL,
                   i == scene->workspace ? k_accent : 0xb9c2daU)) {
      return false;
    }
    if (scene->overview.tasks[first].serial == 0 &&
        !draw_text(canvas,
                   column.x,
                   geometry->first_card.y + display_pixels(canvas->scale, 18),
                   "Sin ventanas",
                   UI_FONT_CAPTION,
                   k_muted)) {
      return false;
    }
    for (unsigned int row = 0; row < DESKTOP_PAGE_COUNT; ++row) {
      unsigned int slot = first + row;
      const DesktopTask* task = &scene->overview.tasks[slot];
      if (task->serial != 0 && !draw_overview_card(canvas,
                                                   desktop_overview_card(geometry, slot),
                                                   task,
                                                   slot == scene->overview.selected,
                                                   slot == hot)) {
        return false;
      }
    }
  }
  return true;
}

static bool draw_overview_card(const Canvas* canvas,
                               FrameRect card,
                               const DesktopTask* task,
                               bool focused,
                               bool hovered) {
  if (rect_intersection(card, canvas->clip).width == 0) {
    return true;
  }
  const DesktopApp* app = desktop_app(task->page);
  if (app == NULL) {
    return false;
  }
  uint16_t scale = canvas->scale;
  uint32_t x = card.x + display_pixels(scale, 14);
  bool tall = card.height >= display_pixels(scale, 82);
  uint32_t baseline = card.y + display_pixels(scale, tall ? 55U : 18U);
  UiFontSize font = card.width >= display_pixels(scale, 212) ? UI_FONT_LABEL : UI_FONT_CAPTION;
  uint32_t radius = display_pixels(scale, 6);
  FrameRect inside = {card.x + 1U, card.y + 1U, card.width - 2U, card.height - 2U};
  uint32_t resting = hovered ? 0x2d354eU : 0x252b42U;
  return (fill_rounded(canvas, card, radius, focused ? 0xa5afffU : 0x566082U) &&
          fill_rounded(canvas, inside, radius - 1U, focused ? 0x313955U : resting) &&
          (!tall || draw_window_icon(canvas, x, card.y + display_pixels(scale, 15))) &&
          draw_text(canvas, x, baseline, app->name, font, 0xedf0fcU) &&
          draw_text(canvas,
                    x,
                    baseline + display_pixels(scale, 16),
                    task->minimized ? "Minimizada" : app->detail,
                    UI_FONT_CAPTION,
                    0xb5bed4U)) != 0;
}

static bool draw_window_icon(const Canvas* canvas, uint32_t x, uint32_t y) {
  uint16_t scale = canvas->scale;
  uint32_t width = display_pixels(scale, 24);
  uint32_t height = display_pixels(scale, 18);
  uint32_t line = display_pixels(scale, 1);
  const uint32_t color = 0xacb8ffU;
  return (fill(canvas, x, y, width, line, color) &&
          fill(canvas, x, y + height - line, width, line, color) &&
          fill(canvas, x, y, line, height, color) &&
          fill(canvas, x + width - line, y, line, height, color) &&
          fill(canvas, x, y + display_pixels(scale, 5), width, line, color)) != 0;
}

static bool draw_overview_button(const Canvas* canvas, FrameRect button, bool active) {
  uint16_t scale = canvas->scale;
  uint32_t cell = display_pixels(scale, 4);
  uint32_t step = cell + display_pixels(scale, 2);
  uint32_t x = button.x + ((button.width - step - cell) / 2U);
  uint32_t y = button.y + ((button.height - step - cell) / 2U);
  uint32_t ink = active ? k_accent : k_muted;
  return (fill_rounded(canvas, button, display_pixels(scale, 4), active ? 0x2b2e40U : k_title) &&
          fill(canvas, x, y, cell, cell, ink) && fill(canvas, x + step, y, cell, cell, ink) &&
          fill(canvas, x, y + step, cell, cell, ink) &&
          fill(canvas, x + step, y + step, cell, cell, ink)) != 0;
}

static bool draw_bars(const Canvas* canvas, const DesktopGeometry* geometry) {
  uint32_t width = geometry->screen.width;
  uint32_t top = geometry->work.y;
  uint32_t taskbar = top + geometry->work.height;
  uint16_t scale = canvas->scale;
  return (fill(canvas, 0, 0, width, top, k_bar) &&
          fill(canvas, 0, taskbar, width, geometry->screen.height - taskbar, k_bar) &&
          fill(canvas, 0, top - 1, width, 1, k_border) &&
          fill(canvas, 0, taskbar, width, 1, k_border) &&
          draw_brand_mark(canvas, display_pixels(scale, 18), display_pixels(scale, 14), 1) &&
          draw_text(canvas,
                    display_pixels(scale, 44),
                    display_pixels(scale, 27),
                    "Lúmira",
                    UI_FONT_LABEL,
                    k_text)) != 0;
}

static bool
draw_workspaces(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene) {
  static const char k_labels[DESKTOP_WORKSPACE_COUNT][3] = {"01", "02", "03"};
  uint16_t scale = canvas->scale;
  if (!fill(canvas,
            display_pixels(scale, 118),
            display_pixels(scale, 12),
            display_pixels(scale, 1),
            display_pixels(scale, 19),
            k_border)) {
    return false;
  }
  unsigned int hot = desktop_workspace_at(geometry, scene->cursor_x, scene->cursor_y);
  uint32_t radius = display_pixels(scale, 4);
  uint32_t border = display_pixels(scale, 1);
  for (unsigned int i = 0; i < DESKTOP_WORKSPACE_COUNT; ++i) {
    FrameRect button = geometry->workspaces[i];
    if (rect_intersection(button, canvas->clip).width == 0) {
      continue;
    }
    uint32_t color = 0x7f88a3U;
    if (i == scene->workspace) {
      color = k_accent;
      FrameRect interior = {button.x + border,
                            button.y + border,
                            button.width - (2U * border),
                            button.height - (2U * border)};
      if (!fill_rounded(canvas, button, radius, k_border) ||
          !fill_rounded(canvas, interior, radius - border, 0x2b2e40U)) {
        return false;
      }
    } else if (i == hot) {
      color = k_text;
      if (!fill_rounded(canvas, button, radius, k_title)) {
        return false;
      }
    }
    if (!center_text(canvas,
                     button,
                     button.y + display_pixels(scale, 17),
                     k_labels[i],
                     UI_FONT_CAPTION,
                     color)) {
      return false;
    }
  }
  return true;
}

static bool draw_brand_mark(const Canvas* canvas, uint32_t x, uint32_t y, uint32_t units) {
  uint16_t scale = canvas->scale;
  uint32_t line = display_pixels(scale, 3U * units);
  return (fill(canvas, x, y, line, display_pixels(scale, 14U * units), k_accent) &&
          fill(canvas,
               x + line,
               y + display_pixels(scale, 11U * units),
               display_pixels(scale, 8U * units),
               line,
               k_accent)) != 0;
}

static bool
draw_launcher(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene) {
  FrameRect start = geometry->start;
  if (!fill(canvas,
            start.x,
            start.y,
            start.width,
            start.height,
            scene->launcher_visible ? k_border : k_title) ||
      !center_text(canvas,
                   start,
                   start.y + display_pixels(canvas->scale, 21),
                   "Inicio",
                   UI_FONT_LABEL,
                   k_text)) {
    return false;
  }
  DesktopPose pose = scene->launcher_pose;
  FrameRect bounds = desktop_launcher_bounds(geometry, scene);
  if (!scene->launcher_visible || pose.opacity == 0 ||
      rect_intersection(bounds, canvas->clip).width == 0) {
    return true;
  }
  if (pose.opacity == UINT8_MAX) {
    return draw_launcher_surface(canvas, bounds, &scene->launch);
  }
  FrameRect source = {0, 0, geometry->launcher.width, geometry->launcher.height};
  Canvas staging = {scene->layer, canvas->display, source, canvas->scale};
  return (draw_launcher_surface(&staging, source, &scene->launch) &&
          blend_layer(canvas, scene->layer, source, bounds, bounds, pose.opacity)) != 0;
}

static bool
draw_launcher_surface(const Canvas* canvas, FrameRect panel, const DesktopLauncher* launch) {
  uint16_t scale = canvas->scale;
  uint32_t title_x = panel.x + display_pixels(scale, DESKTOP_LAUNCHER_INSET);
  if (!fill(canvas, panel.x, panel.y, panel.width, panel.height, k_border) ||
      !fill(canvas, panel.x + 1, panel.y + 1, panel.width - 2, panel.height - 2, k_surface) ||
      !draw_text(canvas,
                 title_x,
                 panel.y + display_pixels(scale, 32),
                 "Aplicaciones",
                 UI_FONT_LABEL,
                 k_text) ||
      !draw_search(canvas, panel, launch)) {
    return false;
  }
  if (launch->count == 0) {
    return draw_text(canvas,
                     title_x,
                     panel.y + display_pixels(scale, 132),
                     "No hay aplicaciones que coincidan.",
                     UI_FONT_LABEL,
                     k_muted);
  }
  for (unsigned int i = 0; i < launch->count; ++i) {
    if (!draw_launch_item(canvas,
                          desktop_launch_item(panel, scale, i),
                          desktop_app(launch->matches[i]),
                          i == launch->selected)) {
      return false;
    }
  }
  return true;
}

static bool draw_search(const Canvas* canvas, FrameRect panel, const DesktopLauncher* launch) {
  uint16_t scale = canvas->scale;
  uint32_t inset = display_pixels(scale, DESKTOP_LAUNCHER_INSET);
  FrameRect field = {panel.x + inset,
                     panel.y + display_pixels(scale, DESKTOP_SEARCH_TOP),
                     panel.width - (2U * inset),
                     display_pixels(scale, DESKTOP_SEARCH_HEIGHT)};
  uint32_t baseline = field.y + display_pixels(scale, 25);
  FrameRect key = {field.x + field.width - display_pixels(scale, 43),
                   field.y + display_pixels(scale, 8),
                   display_pixels(scale, 34),
                   display_pixels(scale, 23)};
  if (rect_intersection(field, canvas->clip).width == 0) {
    return true;
  }
  return (fill(canvas, field.x, field.y, field.width, field.height, k_border) &&
          fill(canvas, field.x + 1, field.y + 1, field.width - 2, field.height - 2, k_title) &&
          fill(canvas, field.x, field.y + field.height - 1, field.width, 1, k_accent) &&
          draw_search_icon(canvas,
                           field.x + display_pixels(scale, 13),
                           field.y + display_pixels(scale, 13)) &&
          draw_query_text(canvas, field, launch) &&
          fill(canvas, key.x, key.y, key.width, key.height, k_bar) &&
          center_text(canvas, key, baseline, "Esc", UI_FONT_LABEL, k_muted)) != 0;
}

static bool draw_search_icon(const Canvas* canvas, uint32_t x, uint32_t y) {
  uint16_t scale = canvas->scale;
  uint32_t inset = display_pixels(scale, 2);
  uint32_t edge = display_pixels(scale, 9);
  return (fill(canvas, x + inset, y, edge - inset, 1, k_muted) &&
          fill(canvas, x + inset, y + edge, edge - inset, 1, k_muted) &&
          fill(canvas, x, y + inset, 1, edge - inset, k_muted) &&
          fill(canvas, x + edge, y + inset, 1, edge - inset, k_muted) &&
          fill(canvas, x + edge, y + edge, inset, inset, k_muted) &&
          fill(canvas, x + edge + inset, y + edge + inset, inset, inset, k_muted)) != 0;
}

static bool draw_query_text(const Canvas* canvas, FrameRect field, const DesktopLauncher* launch) {
  uint16_t scale = canvas->scale;
  uint32_t x = field.x + display_pixels(scale, 39);
  uint32_t width = field.width - display_pixels(scale, 96);
  uint32_t baseline = field.y + display_pixels(scale, 25);
  if (launch->used == 0) {
    return draw_text(canvas, x, baseline, "Buscar aplicaciones", UI_FONT_LABEL, k_muted);
  }
  const char* suffix = launch->query;
  size_t remaining = launch->used;
  uint32_t advance;
  // Keep the caret and the end of a long query visible without splitting a glyph.
  for (;;) {
    if (!text_measure(UI_FONT_LABEL, scale, suffix, remaining, &advance)) {
      return false;
    }
    if (advance <= width - 3U) {
      break;
    }
    uint32_t scalar;
    size_t skip = utf8_next(suffix, remaining, &scalar);
    suffix += skip;
    remaining -= skip;
  }
  return (draw_text(canvas, x, baseline, suffix, UI_FONT_LABEL, k_text) &&
          fill(canvas,
               x + advance + 2,
               field.y + display_pixels(scale, 10),
               1,
               display_pixels(scale, 19),
               k_accent)) != 0;
}

static bool
draw_launch_item(const Canvas* canvas, FrameRect item, const DesktopApp* app, bool focused) {
  uint16_t scale = canvas->scale;
  uint32_t x = item.x + display_pixels(scale, 13);
  return (app != NULL && fill(canvas, item.x, item.y, item.width, item.height, k_title) &&
          (!focused ||
           fill(canvas, item.x, item.y, display_pixels(scale, 3), item.height, k_accent)) &&
          draw_text(canvas,
                    x,
                    item.y + display_pixels(scale, 26),
                    app->name,
                    UI_FONT_LABEL,
                    k_text) &&
          draw_text(canvas,
                    x,
                    item.y + display_pixels(scale, 48),
                    app->detail,
                    UI_FONT_LABEL,
                    k_muted)) != 0;
}

static bool draw_cursor(const Canvas* canvas, uint32_t x, uint32_t y) {
  for (uint32_t row = 0; row < DESKTOP_CURSOR_HEIGHT; ++row) {
    uint32_t width = row < DESKTOP_CURSOR_WIDTH ? row + 1 : DESKTOP_CURSOR_HEIGHT - row + 1;
    uint16_t scale = canvas->scale;
    uint32_t inset = display_pixels(scale, 1);
    uint32_t top = display_pixels(scale, row);
    uint32_t rows = display_pixels(scale, row + 1) - top;
    if (!fill(canvas, x, y + top, display_pixels(scale, width), rows, k_bar) ||
        (width > 2 && row + 1 < DESKTOP_CURSOR_HEIGHT &&
         !fill(canvas,
               x + inset,
               y + top,
               display_pixels(scale, width - 1) - inset,
               rows,
               k_text))) {
      return false;
    }
  }
  return true;
}

static bool draw_resize_cursor(const Canvas* canvas, uint32_t x, uint32_t y) {
  uint16_t scale = canvas->scale;
  uint32_t cap = display_pixels(scale, 5);
  uint32_t end = display_pixels(scale, 11);
  uint32_t stroke = display_pixels(scale, 2);
  for (uint32_t i = 0; i < 9U; ++i) {
    uint32_t offset = display_pixels(scale, i);
    if (!fill(canvas, x + offset, y + offset, stroke, stroke, k_text)) {
      return false;
    }
  }
  return (fill(canvas, x, y, cap, stroke, k_text) && fill(canvas, x, y, stroke, cap, k_text) &&
          fill(canvas, x + end - cap, y + end - stroke, cap, stroke, k_text) &&
          fill(canvas, x + end - stroke, y + end - cap, stroke, cap, k_text)) != 0;
}

static bool draw_background(const Canvas* canvas, const FrameBgrImage* wallpaper) {
  if (wallpaper != NULL) {
    return framebuffer_cover(canvas->frame, wallpaper, canvas->clip);
  }
  // Keep a diagnostic gradient for images without the optional resource.
  uint32_t middle = canvas->frame->layout.height / 2U;
  if (middle == 0) {
    return false;
  }
  FrameRect clip = canvas->clip;
  for (uint32_t y = clip.y; y < clip.y + clip.height; ++y) {
    uint32_t distance = y < middle ? middle - y : y - middle;
    uint32_t fade = (uint32_t)((UINT64_C(20) * distance) / middle);
    uint32_t color = ((45U - fade) << 16U) | ((43U + (fade / 2U)) << 8U) | (91U + fade);
    if (!fill(canvas, clip.x, y, clip.width, 1, color)) {
      return false;
    }
  }
  return true;
}

static bool
draw_calendar(const Canvas* canvas, const DesktopGeometry* geometry, const DesktopScene* scene) {
  if (!scene->calendar.visible || scene->calendar_pose.opacity == 0) {
    return true;
  }
  FrameRect bounds = desktop_calendar_bounds(geometry, scene);
  if (rect_intersection(bounds, canvas->clip).width == 0) {
    return true;
  }
  if (scene->calendar_pose.opacity == UINT8_MAX) {
    return desktop_calendar_panel(canvas->frame,
                                  canvas->clip,
                                  canvas->scale,
                                  bounds,
                                  &scene->calendar);
  }
  FrameRect source = {0, 0, geometry->calendar.panel.width, geometry->calendar.panel.height};
  return (desktop_calendar_panel(scene->layer, source, canvas->scale, source, &scene->calendar) &&
          blend_layer(canvas,
                      scene->layer,
                      source,
                      bounds,
                      bounds,
                      scene->calendar_pose.opacity)) != 0;
}

static bool draw_task_buttons(const Canvas* canvas,
                              const DesktopGeometry* geometry,
                              const DesktopScene* scene) {
  const DesktopWindow* front = desktop_scene_focus(scene);
  for (unsigned int i = 0; i < scene->window_count; ++i) {
    const DesktopWindow* window = &scene->windows[i];
    FrameRect button = desktop_task_button(geometry, scene, window->page);
    if (rect_intersection(button, canvas->clip).width == 0) {
      continue;
    }
    const DesktopApp* app = desktop_app(window->page);
    if (app == NULL) {
      return false;
    }
    const char* caption = window->page == DESKTOP_PAGE_SYSTEM ? "Sistema" : app->name;
    bool focused = window == front;
    uint32_t inactive = window->minimized ? k_border : k_muted;
    uint32_t indicator = focused ? k_accent : inactive;
    uint32_t inset = button.width / 4U;
    uint32_t line = display_pixels(canvas->scale, 2);
    if ((focused && !fill_rounded(canvas, button, display_pixels(canvas->scale, 5), 0x2b2e40U)) ||
        !center_text(canvas,
                     button,
                     button.y + display_pixels(canvas->scale, 23),
                     caption,
                     UI_FONT_CAPTION,
                     focused ? k_text : k_muted) ||
        !fill(canvas,
              button.x + inset,
              button.y + button.height - (line * 2U),
              button.width - (2U * inset),
              line,
              indicator)) {
      return false;
    }
  }
  return true;
}

static bool draw_window(const Canvas* canvas,
                        const DesktopScene* scene,
                        const DesktopWindow* window,
                        bool focused) {
  DesktopPose pose = window->pose;
  FrameRect bounds = desktop_window_bounds(window, canvas->scale);
  if (pose.opacity == 0 || rect_intersection(bounds, canvas->clip).width == 0) {
    return true;
  }
  if (pose.opacity == UINT8_MAX) {
    return draw_panel(canvas, window->panel, scene, window, focused);
  }

  FrameRect panel = {0, 0, window->panel.width, window->panel.height};
  uint32_t shadow_x = display_pixels(canvas->scale, DESKTOP_SHADOW_X);
  uint32_t shadow_y = display_pixels(canvas->scale, DESKTOP_SHADOW_Y);
  FrameRect source = {0, 0, panel.width + shadow_x, panel.height + shadow_y};
  Canvas staging = {scene->layer, canvas->display, source, canvas->scale};
  FrameRect body = desktop_window_body(window, canvas->scale);
  uint32_t left = desktop_motion_edge(shadow_x, source.width, bounds.width);
  uint32_t top = desktop_motion_edge(shadow_y, source.height, bounds.height);
  // The two exposed parts of the shadow and the body form disjoint clips.
  // A grouped fade then samples each covered pixel exactly once.
  FrameRect side = {body.x + body.width,
                    bounds.y + top,
                    bounds.width - body.width,
                    bounds.height - top};
  FrameRect foot = {bounds.x + left,
                    body.y + body.height,
                    body.width - left,
                    bounds.height - body.height};
  return (draw_panel(&staging, panel, scene, window, focused) &&
          blend_layer(canvas, scene->layer, source, bounds, body, pose.opacity) &&
          blend_layer(canvas, scene->layer, source, bounds, side, pose.opacity) &&
          blend_layer(canvas, scene->layer, source, bounds, foot, pose.opacity)) != 0;
}

static bool blend_layer(const Canvas* canvas,
                        const Framebuffer* layer,
                        FrameRect source,
                        FrameRect destination,
                        FrameRect ink,
                        uint8_t opacity) {
  FrameRect area = rect_intersection(ink, canvas->clip);
  return (area.width == 0 ||
          framebuffer_composite(canvas->frame, layer, source, destination, area, opacity)) != 0;
}

static bool draw_panel(const Canvas* canvas,
                       FrameRect panel,
                       const DesktopScene* scene,
                       const DesktopWindow* window,
                       bool focused) {
  uint32_t x = panel.x;
  uint32_t y = panel.y;
  uint32_t width = panel.width;
  uint16_t scale = canvas->scale;
  uint32_t shadow_x = display_pixels(scale, DESKTOP_SHADOW_X);
  uint32_t shadow_y = display_pixels(scale, DESKTOP_SHADOW_Y);
  uint32_t title = display_pixels(scale, DESKTOP_TITLE_BAR);
  uint32_t baseline = y + display_pixels(scale, 26);
  FrameRect ink = {x, y, width + shadow_x, panel.height + shadow_y};
  if (rect_intersection(ink, canvas->clip).width == 0) {
    return true;
  }
  const DesktopApp* app = desktop_app(window->page);
  if (app == NULL) {
    return false;
  }
  if (!fill(canvas, x + shadow_x, y + shadow_y, width, panel.height, 0x26254cU) ||
      !fill(canvas,
            x,
            y,
            width,
            panel.height,
            focused && desktop_scene_visible_count(scene) > 1 ? 0x7279b2U : k_border) ||
      !fill(canvas, x + 1, y + 1, width - 2, panel.height - 2, k_surface) ||
      !fill(canvas, x + 1, y + 1, width - 2, title - 1, k_title) ||
      !fill(canvas, x + 1, y + title, width - 2, 1, k_border) ||
      !draw_text(canvas,
                 x + display_pixels(scale, 20),
                 baseline,
                 app->name,
                 UI_FONT_LABEL,
                 focused ? k_text : k_muted) ||
      (scene->interactive && !draw_chrome(canvas,
                                          panel,
                                          focused ? window->control : DESKTOP_CONTROL_CONTENT,
                                          window->placement == DESKTOP_PLACEMENT_MAXIMIZED))) {
    return false;
  }
  Canvas body = *canvas;
  FrameRect inner = {x + 1U, y + title + 1U, width - 2U, panel.height - title - 2U};
  body.clip = rect_intersection(canvas->clip, inner);
  return (draw_contents(&body, panel, scene, window, focused) &&
          (!scene->interactive || window->placement != DESKTOP_PLACEMENT_FLOATING ||
           draw_resize_grip(canvas, panel))) != 0;
}

static bool draw_contents(const Canvas* canvas,
                          FrameRect panel,
                          const DesktopScene* scene,
                          const DesktopWindow* window,
                          bool focused) {
  if (window->page == DESKTOP_PAGE_ACCESSIBILITY) {
    return draw_accessibility(canvas,
                              panel,
                              scene,
                              (focused && window->control == DESKTOP_CONTROL_CONTENT) != 0);
  }
  if (window->page == DESKTOP_PAGE_SYSTEM) {
    return draw_system(canvas, panel, scene->system);
  }
  uint16_t scale = canvas->scale;
  uint32_t margin = display_pixels(scale, DESKTOP_PANEL_MARGIN);
  return (draw_mode(canvas, panel.x + margin, panel.y) && fill(canvas,
                                                               panel.x + margin,
                                                               panel.y + display_pixels(scale, 148),
                                                               panel.width - (2U * margin),
                                                               1,
                                                               k_border)) != 0;
}

static bool draw_resize_grip(const Canvas* canvas, FrameRect panel) {
  uint16_t scale = canvas->scale;
  FrameRect corner = desktop_resize_corner(panel, scale);
  if (rect_intersection(canvas->clip, corner).width == 0) {
    return true;
  }
  uint32_t width = display_pixels(scale, 1);
  for (uint32_t i = 0; i < 11U; ++i) {
    uint32_t y = corner.y + display_pixels(scale, 15U - i);
    if (!fill(canvas, corner.x + display_pixels(scale, 5U + i), y, width, width, 0x51566aU) ||
        (i < 6U &&
         !fill(canvas, corner.x + display_pixels(scale, 10U + i), y, width, width, 0x51566aU))) {
      return false;
    }
  }
  return true;
}

static bool
draw_chrome(const Canvas* canvas, FrameRect panel, DesktopControl control, bool maximized) {
  uint16_t scale = canvas->scale;
  FrameRect minimize = desktop_chrome_button(panel, scale, DESKTOP_CONTROL_MINIMIZE);
  FrameRect maximize = desktop_chrome_button(panel, scale, DESKTOP_CONTROL_MAXIMIZE);
  FrameRect close = desktop_chrome_button(panel, scale, DESKTOP_CONTROL_CLOSE);
  FrameRect selected = desktop_chrome_button(panel, scale, control);
  uint32_t glyph = display_pixels(scale, 10);
  uint32_t line = display_pixels(scale, 2);
  return (center_text(canvas,
                      close,
                      close.y + display_pixels(scale, 26),
                      "×",
                      UI_FONT_LABEL,
                      k_muted) &&
          fill(canvas,
               minimize.x + ((minimize.width - glyph) / 2U),
               minimize.y + display_pixels(scale, 21),
               glyph,
               line,
               k_muted) &&
          draw_maximize_icon(canvas, maximize, maximized) &&
          (selected.width == 0 || fill(canvas,
                                       selected.x,
                                       selected.y + selected.height - 2U,
                                       selected.width - 1U,
                                       2,
                                       k_accent))) != 0;
}

static bool draw_maximize_icon(const Canvas* canvas, FrameRect button, bool maximized) {
  uint16_t scale = canvas->scale;
  uint32_t side = display_pixels(scale, maximized ? 8U : 10U);
  uint32_t center_y = button.y + display_pixels(scale, 21);
  uint32_t x = button.x + ((button.width - side) / 2U);
  FrameRect front = {x, center_y - (side / 2U), side, side};
  if (maximized) {
    uint32_t offset = display_pixels(scale, 3);
    front.x -= offset / 2U;
    front.y += offset / 2U;
    FrameRect back = {front.x + offset, front.y - offset, side, side};
    if (!draw_window_outline(canvas, back) ||
        !fill(canvas, front.x, front.y, side, side, k_title)) {
      return false;
    }
  }
  return draw_window_outline(canvas, front);
}

static bool draw_window_outline(const Canvas* canvas, FrameRect icon) {
  uint32_t edge = display_pixels(canvas->scale, 1);
  return (fill(canvas, icon.x, icon.y, icon.width, edge, k_muted) &&
          fill(canvas, icon.x, icon.y + icon.height - edge, icon.width, edge, k_muted) &&
          fill(canvas, icon.x, icon.y, edge, icon.height, k_muted) &&
          fill(canvas, icon.x + icon.width - edge, icon.y, edge, icon.height, k_muted)) != 0;
}

static bool draw_accessibility(const Canvas* canvas,
                               FrameRect panel,
                               const DesktopScene* scene,
                               bool control_focused) {
  uint16_t scale = canvas->scale;
  FrameRect row = desktop_motion_row(panel, scale);
  uint32_t text_x = row.x + display_pixels(scale, 14);
  bool enabled = scene->layer != NULL;
  const char* description =
      enabled ? "Inicio y ventanas al instante." : "Animaciones no disponibles.";
  uint32_t outline = enabled && control_focused ? k_accent : k_border;
  return (draw_text(canvas,
                    row.x,
                    panel.y + display_pixels(scale, 78),
                    "Accesibilidad",
                    UI_FONT_LABEL,
                    k_text) &&
          draw_text(canvas,
                    row.x,
                    panel.y + display_pixels(scale, 106),
                    "Movimiento",
                    UI_FONT_LABEL,
                    k_muted) &&
          fill(canvas, row.x, row.y, row.width, row.height, outline) &&
          fill(canvas, row.x + 1, row.y + 1, row.width - 2, row.height - 2, k_title) &&
          draw_text(canvas,
                    text_x,
                    row.y + display_pixels(scale, 25),
                    "Reducir animaciones",
                    UI_FONT_LABEL,
                    k_text) &&
          draw_text(canvas,
                    text_x,
                    row.y + display_pixels(scale, 47),
                    description,
                    UI_FONT_LABEL,
                    k_muted) &&
          draw_motion_switch(canvas, row, scene)) != 0;
}

static bool draw_motion_switch(const Canvas* canvas, FrameRect row, const DesktopScene* scene) {
  uint16_t scale = canvas->scale;
  uint32_t width = display_pixels(scale, DESKTOP_SWITCH_WIDTH);
  uint32_t height = display_pixels(scale, DESKTOP_SWITCH_HEIGHT);
  uint32_t inset = display_pixels(scale, 3);
  FrameRect track = {row.x + row.width - width - display_pixels(scale, 14),
                     row.y + ((row.height - height) / 2U),
                     width,
                     height};
  uint32_t diameter = height - (2U * inset);
  uint32_t knob_x = scene->reduced_motion ? track.x + width - inset - diameter : track.x + inset;
  FrameRect knob = {knob_x, track.y + inset, diameter, diameter};
  return (fill_capsule(canvas,
                       track,
                       scene->reduced_motion && scene->layer != NULL ? k_accent : k_switch_off) &&
          fill_capsule(canvas, knob, scene->layer != NULL ? k_text : k_muted)) != 0;
}

static bool fill_capsule(const Canvas* canvas, FrameRect area, uint32_t color) {
  // The distance is in half-pixels, so even and odd heights stay symmetric.
  uint32_t diameter = area.height;
  for (uint32_t row = 0; row < diameter; ++row) {
    uint32_t center = (2U * row) + 1U;
    uint32_t dy = center > diameter ? center - diameter : diameter - center;
    uint32_t inset = circle_inset(diameter, dy);
    if (!fill(canvas, area.x + inset, area.y + row, area.width - (2U * inset), 1, color)) {
      return false;
    }
  }
  return true;
}

static bool draw_system(const Canvas* canvas, FrameRect panel, const DesktopSystemInfo* system) {
  if (system == NULL) {
    return false;
  }
  uint16_t scale = canvas->scale;
  bool compact = panel.height < display_pixels(scale, 410);
  uint32_t margin = display_pixels(scale, compact ? 16U : 24U);
  uint32_t gap = display_pixels(scale, compact ? 8U : 14U);
  FrameRect hero = {panel.x + margin,
                    panel.y + display_pixels(scale, DESKTOP_TITLE_BAR) + margin,
                    panel.width - (2U * margin),
                    display_pixels(scale, compact ? 42U : 84U)};
  FrameRect summary = {hero.x,
                       hero.y + hero.height + gap,
                       hero.width,
                       display_pixels(scale, compact ? 55U : 90U)};
  uint32_t details_y = summary.y + summary.height + gap;
  uint32_t detail_height = panel.y + panel.height - details_y - margin;
  if (compact) {
    uint32_t maximum = display_pixels(scale, 82);
    detail_height = detail_height < maximum ? detail_height : maximum;
  } else {
    detail_height = (detail_height - gap) / 2U;
  }
  FrameRect details = {hero.x, details_y, hero.width, detail_height};
  FrameRect diagnostics = {hero.x, details_y + detail_height + gap, hero.width, detail_height};
  return (draw_system_hero(canvas, hero, compact) &&
          draw_system_summary(canvas, summary, system, compact) &&
          draw_system_details(canvas, details, system) &&
          (compact || draw_system_diagnostics(canvas, diagnostics, system))) != 0;
}

static bool draw_system_hero(const Canvas* canvas, FrameRect card, bool compact) {
  uint16_t scale = canvas->scale;
  uint32_t tile = display_pixels(scale, compact ? 30U : 49U);
  uint32_t icon_x = card.x + display_pixels(scale, compact ? 10U : 17U);
  uint32_t icon_y = card.y + ((card.height - tile) / 2U);
  uint32_t text_x = icon_x + tile + display_pixels(scale, 14);
  uint32_t name_y = card.y + display_pixels(scale, compact ? 28U : 38U);
  uint32_t description_x = text_x + (compact ? display_pixels(scale, 124) : 0);
  uint32_t description_y = compact ? name_y : card.y + display_pixels(scale, 61);
  FrameRect icon = {icon_x, icon_y, tile, tile};
  return (draw_card(canvas, card) &&
          fill_rounded(canvas, icon, display_pixels(scale, 8), 0x252b41U) &&
          draw_brand_mark(canvas,
                          icon_x + display_pixels(scale, compact ? 10U : 14U),
                          icon_y + display_pixels(scale, compact ? 8U : 10U),
                          compact ? 1U : 2U) &&
          draw_text(canvas, text_x, name_y, "Lúmira", UI_FONT_HEADING, k_text) &&
          draw_text(canvas,
                    description_x,
                    description_y,
                    "x86-64 · UEFI · PE32+",
                    UI_FONT_LABEL,
                    k_muted)) != 0;
}

static bool draw_system_summary(const Canvas* canvas,
                                FrameRect row,
                                const DesktopSystemInfo* system,
                                bool compact) {
  static const char* const k_labels[] = {"PROCESADOR", "MEMORIA", "PANTALLA"};
  static const char* const k_captions[] = {"Procesadores lógicos",
                                           "MiB utilizables al arrancar",
                                           "Píxeles del modo activo"};
  char count[11];
  char memory[15];
  char mode[25];
  *write_number(count, system->logical_cpus) = '\0';
  *write_number(memory, system->usable_bytes / UINT64_C(1048576)) = '\0';
  write_resolution(mode, canvas->display);
  const char* const values[] = {count, memory, mode};
  uint16_t scale = canvas->scale;
  uint32_t gap = display_pixels(scale, 11);
  uint32_t width = (row.width - (2U * gap)) / 3U;
  for (size_t i = 0; i < sizeof values / sizeof values[0]; ++i) {
    FrameRect card = {row.x + ((width + gap) * (uint32_t)i), row.y, width, row.height};
    uint32_t x = card.x + display_pixels(scale, 12);
    Canvas cell = *canvas;
    FrameRect interior = {card.x + 1U, card.y + 1U, card.width - 2U, card.height - 2U};
    cell.clip = rect_intersection(canvas->clip, interior);
    if (!draw_card(canvas, card) ||
        !draw_text(&cell,
                   x,
                   row.y + display_pixels(scale, 17),
                   k_labels[i],
                   UI_FONT_CAPTION,
                   k_accent) ||
        !draw_text(&cell,
                   x,
                   row.y + display_pixels(scale, 42),
                   values[i],
                   UI_FONT_HEADING,
                   k_text) ||
        !draw_text(&cell,
                   x,
                   row.y + display_pixels(scale, compact ? 52U : 69U),
                   k_captions[i],
                   UI_FONT_CAPTION,
                   k_muted)) {
      return false;
    }
  }
  return true;
}

static bool
draw_system_details(const Canvas* canvas, FrameRect row, const DesktopSystemInfo* system) {
  uint32_t gap = display_pixels(canvas->scale, 11);
  FrameRect processor = left_detail(row, gap);
  FrameRect display = {row.x + processor.width + gap,
                       row.y,
                       row.width - processor.width - gap,
                       row.height};
  const char* color = canvas->display->bpp == 32 ? "RGB de 32 bits" : "RGB de 24 bits";
  const char* name = system->processor[0] != '\0' ? system->processor : "Modelo no disponible";
  return (draw_detail(canvas, processor, "Procesador detectado", name) &&
          draw_detail(canvas, display, "Formato de color", color)) != 0;
}

static bool
draw_system_diagnostics(const Canvas* canvas, FrameRect row, const DesktopSystemInfo* system) {
  uint32_t gap = display_pixels(canvas->scale, 11);
  FrameRect memory = left_detail(row, gap);
  FrameRect display = {row.x + memory.width + gap,
                       row.y,
                       row.width - memory.width - gap,
                       row.height};
  char ranges[21];
  char pitch[11];
  *write_number(ranges, system->memory_ranges) = '\0';
  *write_number(pitch, canvas->display->pitch) = '\0';
  return (draw_detail(canvas, memory, "Rangos del mapa físico", ranges) &&
          draw_detail(canvas, display, "Bytes por línea", pitch)) != 0;
}

static FrameRect left_detail(FrameRect row, uint32_t gap) {
  uint32_t width = ((row.width - gap) * 2U) / 3U;
  return (FrameRect){row.x, row.y, width, row.height};
}

static bool
draw_detail(const Canvas* canvas, FrameRect card, const char* label, const char* value) {
  uint16_t scale = canvas->scale;
  uint32_t top = card.y + ((card.height - display_pixels(scale, 52)) / 2U);
  uint32_t inset = display_pixels(scale, 12);
  return (draw_card(canvas, card) &&
          draw_text(canvas,
                    card.x + inset,
                    top + display_pixels(scale, 17),
                    label,
                    UI_FONT_CAPTION,
                    k_muted) &&
          draw_detail_value(canvas, card, top + display_pixels(scale, 39), value)) != 0;
}

static bool draw_card(const Canvas* canvas, FrameRect card) {
  uint32_t radius = display_pixels(canvas->scale, 6);
  FrameRect interior = {card.x + 1, card.y + 1, card.width - 2, card.height - 2};
  return (fill_rounded(canvas, card, radius, k_border) &&
          fill_rounded(canvas, interior, radius - 1U, k_title)) != 0;
}

static bool fill_rounded(const Canvas* canvas, FrameRect area, uint32_t radius, uint32_t color) {
  uint32_t diameter = 2U * radius;
  for (uint32_t row = 0; row < radius; ++row) {
    uint32_t dy = diameter - (2U * row) - 1U;
    uint32_t inset = circle_inset(diameter, dy);
    uint32_t x = area.x + inset;
    uint32_t width = area.width - (2U * inset);
    if (!fill(canvas, x, area.y + row, width, 1, color) ||
        !fill(canvas, x, area.y + area.height - row - 1U, width, 1, color)) {
      return false;
    }
  }
  return fill(canvas, area.x, area.y + radius, area.width, area.height - diameter, color);
}

static uint32_t circle_inset(uint32_t diameter, uint32_t dy) {
  uint32_t inset = 0;
  for (uint32_t dx = diameter - 1U; (dx * dx) + (dy * dy) > diameter * diameter; dx -= 2U) {
    ++inset;
  }
  return inset;
}

static bool
draw_detail_value(const Canvas* canvas, FrameRect card, uint32_t baseline, const char* value) {
  uint16_t scale = canvas->scale;
  uint32_t inset = display_pixels(scale, 12);
  uint32_t width = card.width - (2U * inset);
  uint32_t advance;
  size_t bytes = byte_count(value);
  if (!text_measure(UI_FONT_LABEL, scale, value, bytes, &advance)) {
    return false;
  }
  if (advance <= width) {
    return draw_text(canvas, card.x + inset, baseline, value, UI_FONT_LABEL, k_text);
  }
  // The numeric values and the normalized CPUID brand are ASCII.
  static const char k_ellipsis[] = "…";
  char label[sizeof((DesktopSystemInfo*)0)->processor + sizeof k_ellipsis];
  for (size_t i = 0; i < bytes; ++i) {
    label[i] = value[i];
  }
  do {
    --bytes;
    for (size_t i = 0; i < sizeof k_ellipsis; ++i) {
      label[bytes + i] = k_ellipsis[i];
    }
    if (!text_measure(UI_FONT_LABEL, scale, label, bytes + sizeof k_ellipsis - 1, &advance)) {
      return false;
    }
  } while (bytes != 0 && advance > width);
  return draw_text(canvas, card.x + inset, baseline, label, UI_FONT_LABEL, k_text);
}

static bool draw_mode(const Canvas* canvas, uint32_t x, uint32_t y) {
  const FrameLayout* layout = canvas->display;
  char mode[25];
  write_resolution(mode, layout);
  const char* depth = layout->bpp == 32 ? "Color · RGB de 32 bits" : "Color · RGB de 24 bits";
  return (draw_text(canvas,
                    x,
                    y + display_pixels(canvas->scale, 83),
                    "Taman\u0303o en pi\u0301xeles",
                    UI_FONT_LABEL,
                    k_accent) &&
          draw_text(canvas,
                    x,
                    y + display_pixels(canvas->scale, 125),
                    mode,
                    UI_FONT_DISPLAY,
                    k_text) &&
          draw_text(canvas,
                    x,
                    y + display_pixels(canvas->scale, 182),
                    depth,
                    UI_FONT_LABEL,
                    k_muted)) != 0;
}

static bool draw_text(const Canvas* canvas,
                      uint32_t x,
                      uint32_t baseline,
                      const char* utf8,
                      UiFontSize size,
                      uint32_t color) {
  UiText text = {utf8, byte_count(utf8), (int32_t)x, (int32_t)baseline, color, size, canvas->scale};
  return text_draw(canvas->frame, canvas->clip, &text);
}

static bool center_text(const Canvas* canvas,
                        FrameRect area,
                        uint32_t baseline,
                        const char* utf8,
                        UiFontSize size,
                        uint32_t color) {
  size_t bytes = byte_count(utf8);
  uint32_t advance;
  if (!text_measure(size, canvas->scale, utf8, bytes, &advance) || advance > area.width) {
    return false;
  }
  uint32_t x = area.x + ((area.width - advance) / 2U);
  UiText text = {utf8, bytes, (int32_t)x, (int32_t)baseline, color, size, canvas->scale};
  return text_draw(canvas->frame, canvas->clip, &text);
}

static size_t byte_count(const char* utf8) {
  size_t bytes = 0;
  while (utf8[bytes] != '\0') {
    ++bytes;
  }
  return bytes;
}

static char* write_number(char* dest, uint64_t number) {
  char reverse[20];
  size_t count = 0;
  do {
    reverse[count++] = (char)('0' + (number % 10U));
    number /= 10U;
  } while (number != 0);
  while (count > 0) {
    *dest++ = reverse[--count];
  }
  return dest;
}

static void write_resolution(char* dest, const FrameLayout* layout) {
  static const char k_times[] = " × ";
  char* cursor = write_number(dest, layout->width);
  for (size_t i = 0; i < sizeof k_times - 1; ++i) {
    *cursor++ = k_times[i];
  }
  *write_number(cursor, layout->height) = '\0';
}

static bool fill(const Canvas* canvas,
                 uint32_t x,
                 uint32_t y,
                 uint32_t width,
                 uint32_t height,
                 uint32_t color) {
  FrameRect area = rect_intersection((FrameRect){x, y, width, height}, canvas->clip);
  return (area.width == 0 || framebuffer_fill(canvas->frame, area, color)) != 0;
}

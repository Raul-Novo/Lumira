// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "desktop_calendar.h"
#include "desktop_launcher.h"
#include "desktop_motion.h"
#include "desktop_overview.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"

enum {
  DESKTOP_TOP_BAR = 43,
  DESKTOP_TASKBAR = 55,
  DESKTOP_TITLE_BAR = 40,
  DESKTOP_SHADOW_X = 8,
  DESKTOP_SHADOW_Y = 10,
  DESKTOP_CURSOR_WIDTH = 11,
  DESKTOP_CURSOR_HEIGHT = 15,
  DESKTOP_CHROME_WIDTH = 34,
  DESKTOP_MAXIMIZED_INSET = 9,
  DESKTOP_RESIZE_CORNER = 17,
  DESKTOP_WINDOW_MIN_WIDTH = 360,
  DESKTOP_WINDOW_MIN_HEIGHT = 196,
  DESKTOP_SYSTEM_MIN_WIDTH = 576,
  DESKTOP_SYSTEM_MIN_HEIGHT = 242,
};

typedef struct DesktopGeometry {
  FrameRect screen;
  FrameRect work;
  FrameRect start;
  FrameRect launcher;
  FrameRect initial_panel;
  FrameRect system_panel;
  FrameRect maximized_panel;
  FrameRect tiling_button;
  FrameRect workspaces[DESKTOP_WORKSPACE_COUNT];
  FrameRect task_buttons[DESKTOP_PAGE_COUNT];
  DesktopCalendarGeometry calendar;
  DesktopOverviewGeometry overview;
  uint16_t scale;
} DesktopGeometry;

typedef struct DesktopSystemInfo {
  uint64_t usable_bytes;
  uint64_t memory_ranges;
  unsigned int logical_cpus;
  char processor[64];
} DesktopSystemInfo;

typedef enum DesktopControl {
  DESKTOP_CONTROL_CONTENT,
  DESKTOP_CONTROL_CLOSE,
  DESKTOP_CONTROL_MAXIMIZE,
  DESKTOP_CONTROL_MINIMIZE,
} DesktopControl;

typedef enum DesktopPlacement {
  DESKTOP_PLACEMENT_FLOATING,
  DESKTOP_PLACEMENT_MAXIMIZED,
  DESKTOP_PLACEMENT_LEFT,
  DESKTOP_PLACEMENT_RIGHT,
  DESKTOP_PLACEMENT_TILE,
} DesktopPlacement;

typedef struct DesktopWindow {
  FrameRect panel;
  DesktopPose pose;
  uint64_t serial;
  DesktopPage page;
  DesktopControl control;
  DesktopPlacement placement;
  bool minimized;
} DesktopWindow;

typedef struct DesktopScene {
  DesktopWindow windows[DESKTOP_PAGE_COUNT];  // Back to front.
  const FrameBgrImage* wallpaper;
  const Framebuffer* layer;
  const DesktopSystemInfo* system;
  DesktopPose launcher_pose;
  DesktopPose calendar_pose;
  DesktopCalendar calendar;
  DesktopOverview overview;
  FrameRect snap_guide;
  uint32_t cursor_x;
  uint32_t cursor_y;
  unsigned int workspace;  // Zero-based selected workspace.
  unsigned int window_count;
  DesktopLauncher launch;
  bool launcher_visible;
  bool interactive;
  bool reduced_motion;
  bool resize_cursor;
  bool tiling;
  bool stacked_tiles;  // A zoomed tile or a layout too narrow for multiple panels.
} DesktopScene;

// Choose the requested scale, or estimate it from physical size at 96 DPI
// per 100%. Choose the largest permitted step that fits the desktop.
[[nodiscard]] uint16_t
desktop_pick_scale(const FrameLayout* layout, DisplaySize monitor, uint16_t requested);
// Geometry, in framebuffer pixels. The logical work area needs a minimum
// 640 x 360 viewport including bars.
[[nodiscard]] bool
desktop_geometry(const FrameLayout* layout, uint16_t scale, DesktopGeometry* out_geometry);

// The reusable staging surface fits the work area, including shadows of
// windows grown to its full extent.
[[nodiscard]] bool
desktop_layer_layout(const FrameLayout* display, uint16_t scale, FrameLayout* out_layer);

// Geometry shared by hit-testing, damage calculation and composition.
// Returns DESKTOP_WORKSPACE_COUNT outside the workspace buttons.
[[nodiscard]] unsigned int
desktop_workspace_at(const DesktopGeometry* geometry, uint32_t x, uint32_t y);
[[nodiscard]] FrameRect desktop_window_bounds(const DesktopWindow* window, uint16_t scale);
[[nodiscard]] FrameRect desktop_window_body(const DesktopWindow* window, uint16_t scale);
[[nodiscard]] FrameRect desktop_resize_corner(FrameRect panel, uint16_t scale);
// Bounds of a fixed placement. Floating windows supply their own bounds.
[[nodiscard]] FrameRect desktop_placement_rect(const DesktopGeometry* geometry,
                                               DesktopPlacement placement);
[[nodiscard]] FrameRect desktop_window_minimum(DesktopPage page, uint16_t scale);
// Compute non-overlapping tiles in opening order. The caller can stack the
// windows if no arrangement fits their minimum sizes. Failure leaves out alone.
[[nodiscard]] bool desktop_tile_layout(const DesktopGeometry* geometry,
                                       const DesktopPage* pages,
                                       unsigned int count,
                                       FrameRect* out);
[[nodiscard]] const DesktopWindow* desktop_scene_focus(const DesktopScene* scene);
[[nodiscard]] unsigned int desktop_scene_visible_count(const DesktopScene* scene);
[[nodiscard]] FrameRect
desktop_chrome_button(FrameRect panel, uint16_t scale, DesktopControl control);
[[nodiscard]] const DesktopWindow* desktop_scene_window(const DesktopScene* scene,
                                                        DesktopPage page);
[[nodiscard]] FrameRect
desktop_task_button(const DesktopGeometry* geometry, const DesktopScene* scene, DesktopPage page);
[[nodiscard]] FrameRect desktop_launcher_bounds(const DesktopGeometry* geometry,
                                                const DesktopScene* scene);
[[nodiscard]] FrameRect desktop_calendar_bounds(const DesktopGeometry* geometry,
                                                const DesktopScene* scene);
[[nodiscard]] FrameRect desktop_launch_item(FrameRect launcher, uint16_t scale, unsigned int index);
[[nodiscard]] FrameRect desktop_motion_row(FrameRect panel, uint16_t scale);

// Draw all visible layers clipped to an in-bounds damage rectangle. The caller
// exclusively owns the target. The geometry was obtained from its layout.
[[nodiscard]] bool desktop_render(const Framebuffer* frame,
                                  const DesktopGeometry* geometry,
                                  const DesktopScene* scene,
                                  FrameRect damage);
// Static boot scene, with a solid fill for smaller modes.
[[nodiscard]] bool desktop_draw(const Framebuffer* frame);

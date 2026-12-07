// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "desktop.h"
#include "lumira/civil_time.h"
#include "lumira/framebuffer.h"
#include "lumira/input.h"

typedef struct DesktopSession DesktopSession;

typedef enum DesktopChange {
  DESKTOP_LAUNCHER_OPEN = 1U << 0U,
  DESKTOP_LAUNCHER_CLOSE = 1U << 1U,
  DESKTOP_WINDOW_OPEN = 1U << 2U,
  DESKTOP_WINDOW_CLOSE = 1U << 3U,
  DESKTOP_WINDOW_MOVE = 1U << 4U,
  DESKTOP_LAUNCHER_FRAME = 1U << 5U,
  DESKTOP_WINDOW_FRAME = 1U << 6U,
  DESKTOP_LAUNCHER_SETTLED = 1U << 7U,
  DESKTOP_WINDOW_SETTLED = 1U << 8U,
  DESKTOP_MOTION_REDUCED = 1U << 9U,
  DESKTOP_MOTION_ANIMATED = 1U << 10U,
  DESKTOP_LAUNCHER_SEARCH = 1U << 11U,
  DESKTOP_CALENDAR_MONTH = 1U << 12U,
  DESKTOP_CALENDAR_CLOSE = 1U << 13U,
  DESKTOP_CALENDAR_FRAME = 1U << 14U,
  DESKTOP_WORKSPACE_SWITCH = 1U << 15U,
  DESKTOP_WINDOW_FOCUS = 1U << 16U,
  DESKTOP_WINDOW_MINIMIZE = 1U << 17U,
  DESKTOP_WINDOW_RESTORE = 1U << 18U,
  DESKTOP_OVERVIEW_OPEN = 1U << 19U,
  DESKTOP_OVERVIEW_CLOSE = 1U << 20U,
  DESKTOP_OVERVIEW_SELECT = 1U << 21U,
  DESKTOP_WINDOW_RESIZE = 1U << 22U,
  DESKTOP_WINDOW_MAXIMIZED = 1U << 23U,
  DESKTOP_WINDOW_FLOATING = 1U << 24U,
  DESKTOP_WINDOW_SNAPPED_LEFT = 1U << 25U,
  DESKTOP_WINDOW_SNAPPED_RIGHT = 1U << 26U,
  DESKTOP_SNAP_GUIDE = 1U << 27U,
  DESKTOP_SNAP_GUIDE_HIDDEN = 1U << 28U,
  DESKTOP_TILING_ENABLED = 1U << 29U,
  DESKTOP_TILING_DISABLED = 1U << 30U,
} DesktopChange;

typedef struct DesktopLauncherInfo {
  size_t query_bytes;
  unsigned int matches;
} DesktopLauncherInfo;

typedef struct DesktopOverviewInfo {
  unsigned int tasks;
  unsigned int selected_slot;
} DesktopOverviewInfo;

// One BSP-owned session. Framebuffers must use the live layout and remain
// exclusive. Processes, interrupt handlers and other CPUs do not call this API.
// Optional wallpaper storage remains readable throughout the session.
// The system snapshot is copied. Its processor name is NUL-terminated ASCII.
// The optional staging layer enables transitions. It has the layout returned
// by desktop_layer_layout and stays exclusive to the session. Without a layer,
// presentations are immediate and the motion control is unavailable.
[[nodiscard]] bool desktop_session_start(const FrameLayout* layout,
                                         uint16_t scale,
                                         const FrameBgrImage* wallpaper,
                                         const Framebuffer* layer,
                                         const DesktopSystemInfo* system,
                                         bool reduced_motion,
                                         DesktopSession** out_session);
// Sample time from the same monotonic clock for input and presentation.
void desktop_session_consume(DesktopSession* session, const InputEvent* event, uint64_t now_ns);
// Copies a validated civil minute. NULL marks the source unavailable.
void desktop_session_set_time(DesktopSession* session, const CivilMinute* time);
[[nodiscard]] bool desktop_session_calendar_month(const DesktopSession* session, CivilMonth* out);
[[nodiscard]] bool desktop_session_animating(const DesktopSession* session);
// One-based number from the last successfully presented scene.
[[nodiscard]] unsigned int desktop_session_workspace(const DesktopSession* session);
// Read the visible stack size and the rectangle of its focused window.
[[nodiscard]] unsigned int desktop_session_window_count(const DesktopSession* session);
[[nodiscard]] bool desktop_session_window(const DesktopSession* session, FrameRect* out_window);
// Query the last presented search state while the launcher is visible.
[[nodiscard]] bool desktop_session_launcher_info(const DesktopSession* session,
                                                 DesktopLauncherInfo* out_info);
// The published task view, including minimized windows in other spaces.
[[nodiscard]] bool desktop_session_overview_info(const DesktopSession* session,
                                                 DesktopOverviewInfo* out_info);
// Present pending dirty pixels and return the visible transitions. On failure
// the published scene and output do not change. The buffers must not overlap.
[[nodiscard]] bool desktop_session_present(DesktopSession* session,
                                           const Framebuffer* buffer,
                                           const Framebuffer* target,
                                           uint64_t now_ns,
                                           uint32_t* out_changes);

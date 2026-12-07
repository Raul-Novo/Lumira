// SPDX-License-Identifier: MIT
#include "desktop_session.h"

#include <stddef.h>
#include <stdint.h>

#include "desktop.h"
#include "desktop_calendar.h"
#include "desktop_launcher.h"
#include "desktop_motion.h"
#include "desktop_overview.h"
#include "keyboard_es.h"
#include "lumira/civil_time.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "lumira/input.h"
#include "rect.h"

typedef struct WorkspaceWindow {
  FrameRect panel;  // The floating geometry, retained while placed at an edge.
  uint64_t serial;
  uint64_t opened_ns;
  DesktopPage page;
  DesktopControl control;
  DesktopPlacement snap;  // A lateral placement, or floating.
  bool animated;
  bool minimized;
  bool maximized;
} WorkspaceWindow;

typedef struct WorkspaceStack {
  WorkspaceWindow windows[DESKTOP_PAGE_COUNT];  // Last visible window owns focus.
  uint64_t zoom;
  unsigned int count;
  bool tiling;
} WorkspaceStack;

typedef enum DesktopDrag {
  DESKTOP_DRAG_NONE,
  DESKTOP_DRAG_TITLE,
  DESKTOP_DRAG_MOVE,
  DESKTOP_DRAG_RESIZE,
} DesktopDrag;

typedef struct TitleClick {
  uint64_t serial;
  uint64_t time_ns;
  uint32_t x;
  uint32_t y;
} TitleClick;

typedef struct WindowHit {
  const DesktopWindow* window;
  uint32_t x;
  uint32_t y;
} WindowHit;

struct DesktopSession {
  DesktopGeometry geometry;
  DesktopSystemInfo system;
  DesktopScene scene;
  DesktopScene presented;
  WorkspaceStack workspaces[DESKTOP_WORKSPACE_COUNT];
  uint64_t next_window_serial;
  uint64_t latest_input_ns;
  uint64_t launcher_opened_ns;
  uint64_t calendar_opened_ns;
  TitleClick title_press;
  TitleClick last_title_click;
  FrameRect drag_origin;
  int64_t grab_x;
  int64_t grab_y;
  uint64_t held_keys;
  uint32_t pending_accent;
  bool caps_lock;
  bool started;
  bool first_frame;
  bool left_button;
  DesktopDrag drag;
  bool launcher_animated;
};

static DesktopSession s_session;

static_assert(INPUT_KEY_COUNT <= 64, "Held keys fit in a 64-bit mask");

static const uint64_t k_control = (UINT64_C(1) << (unsigned int)INPUT_KEY_CONTROL_LEFT) |
                                  (UINT64_C(1) << (unsigned int)INPUT_KEY_CONTROL_RIGHT);
static const uint64_t k_alt = (UINT64_C(1) << (unsigned int)INPUT_KEY_ALT_LEFT) |
                              (UINT64_C(1) << (unsigned int)INPUT_KEY_ALT_RIGHT);
static const uint64_t k_shift = (UINT64_C(1) << (unsigned int)INPUT_KEY_SHIFT_LEFT) |
                                (UINT64_C(1) << (unsigned int)INPUT_KEY_SHIFT_RIGHT);
static const uint64_t k_double_click_ns = UINT64_C(500000000);

static void consume_key(DesktopSession* session, InputKey key, bool pressed);
static void consume_desktop_key(DesktopSession* session, InputKey key);
static void switch_workspace(DesktopSession* session, unsigned int workspace);
static void toggle_tiling(DesktopSession* session);
static WorkspaceStack* active_stack(DesktopSession* session);
static unsigned int find_focus(const WorkspaceStack* stack);
static WorkspaceWindow* focused_window(DesktopSession* session);
static unsigned int find_window(const WorkspaceStack* stack, DesktopPage page);
static WorkspaceWindow* raise_window(DesktopSession* session, unsigned int index);
static WorkspaceWindow* focus_shown_window(DesktopSession* session, const DesktopWindow* shown);
static void cycle_windows(DesktopSession* session);
static void snapshot_windows(const DesktopSession* session, DesktopScene* next, uint64_t now_ns);
static bool
arrange_tiles(const DesktopGeometry* geometry, const WorkspaceStack* stack, FrameRect* out);
static void toggle_overview(DesktopSession* session);
static void consume_overview_key(DesktopSession* session, InputKey key);
static void
activate_task(DesktopSession* session, const DesktopOverview* overview, unsigned int slot);
static void consume_launcher_key(DesktopSession* session, InputKey key);
static void consume_calendar_key(DesktopSession* session, InputKey key);
static void toggle_calendar(DesktopSession* session);
static void move_calendar(DesktopSession* session, bool earlier);
static void click_calendar(DesktopSession* session, uint32_t x, uint32_t y);
static bool same_month(CivilMonth left, CivilMonth right);
static bool same_minute(const DesktopCalendar* left, const DesktopCalendar* right);
static void activate_window(DesktopSession* session);
static void advance_focus(DesktopSession* session);
static void toggle_motion(DesktopSession* session);
static void consume_pointer(DesktopSession* session, const InputEvent* event);
static void click(DesktopSession* session);
static bool click_overview(DesktopSession* session, uint32_t x, uint32_t y);
static void click_launcher(DesktopSession* session, uint32_t x, uint32_t y);
static void click_window(DesktopSession* session, uint32_t x, uint32_t y);
static bool click_task_button(DesktopSession* session, uint32_t x, uint32_t y);
static bool
window_at(const DesktopScene* scene, uint16_t scale, uint32_t x, uint32_t y, WindowHit* out);
static bool resize_cursor(const DesktopSession* session, const DesktopScene* scene);
static void
position_window(const DesktopGeometry* geometry, FrameRect* panel, int64_t x, int64_t y);
static void open_launcher(DesktopSession* session);
static void open_window(DesktopSession* session, DesktopPage page);
static void close_window(DesktopSession* session);
static void minimize_window(DesktopSession* session, WorkspaceWindow* window);
static void toggle_maximize(DesktopSession* session, WorkspaceWindow* window);
static DesktopPlacement window_placement(const WorkspaceWindow* window);
static DesktopPlacement snap_at(const DesktopSession* session, const WorkspaceWindow* window);
static void finish_drag(DesktopSession* session);
static void update_title_press(DesktopSession* session, bool held);
static bool near_title_click(const DesktopSession* session, TitleClick click);
static bool recent_title_click(const DesktopSession* session, TitleClick click);
static void drag(DesktopSession* session);
static void resize_window(const DesktopGeometry* geometry,
                          WorkspaceWindow* window,
                          int64_t right,
                          int64_t bottom);
static uint32_t clamp(int64_t value, uint32_t lower, uint32_t upper);
static FrameRect calendar_damage(const DesktopScene* previous,
                                 const DesktopScene* next,
                                 const DesktopGeometry* geometry,
                                 uint32_t* changes);
static FrameRect cursor_area(const DesktopScene* scene, uint16_t scale);
static FrameRect launcher_ink(const DesktopGeometry* geometry, const DesktopScene* scene);
static FrameRect window_ink(const DesktopWindow* window, uint16_t scale);
static FrameRect windows_ink(const DesktopScene* scene, uint16_t scale);
static bool same_stack(const DesktopScene* previous, const DesktopScene* next);
static FrameRect changed_window(const DesktopWindow* old,
                                const DesktopWindow* next,
                                uint16_t scale,
                                bool motion_changed,
                                uint32_t* changes);
static DesktopPose
sample(DesktopMotion motion, uint64_t opened_ns, uint64_t now_ns, uint16_t scale, bool animate);
static bool pose_changed(DesktopPose left, DesktopPose right);
static FrameRect
damage_rect(const DesktopSession* session, const DesktopScene* next, uint32_t* out_changes);
static FrameRect workspace_damage(const DesktopScene* previous,
                                  const DesktopScene* next,
                                  const DesktopGeometry* geometry);
static bool same_tasks(const DesktopOverview* previous, const DesktopOverview* next);
static FrameRect overview_damage(const DesktopScene* previous,
                                 const DesktopScene* next,
                                 const DesktopGeometry* geometry,
                                 uint32_t* changes);
static FrameRect window_damage(const DesktopScene* previous,
                               const DesktopScene* next,
                               const DesktopGeometry* geometry,
                               uint32_t* out_changes);
static uint32_t motion_changes(bool was_visible,
                               DesktopPose before,
                               DesktopPose after,
                               DesktopChange started,
                               DesktopChange settled);

bool desktop_session_start(const FrameLayout* layout,
                           uint16_t scale,
                           const FrameBgrImage* wallpaper,
                           const Framebuffer* layer,
                           const DesktopSystemInfo* system,
                           bool reduced_motion,
                           DesktopSession** out_session) {
  if (out_session == NULL || system == NULL || system->logical_cpus == 0 || s_session.started ||
      !desktop_geometry(layout, scale, &s_session.geometry)) {
    return false;
  }
  s_session.system = *system;
  s_session.system.processor[sizeof s_session.system.processor - 1] = '\0';
  s_session.scene = (DesktopScene){.system = &s_session.system,
                                   .wallpaper = wallpaper,
                                   .layer = layer,
                                   .cursor_x = layout->width / 2U,
                                   .cursor_y = layout->height / 2U,
                                   .interactive = true,
                                   .reduced_motion = (reduced_motion || layer == NULL) != 0};
  s_session.first_frame = true;
  s_session.started = true;
  *out_session = &s_session;
  return true;
}

void desktop_session_consume(DesktopSession* session, const InputEvent* event, uint64_t now_ns) {
  session->latest_input_ns = now_ns;
  switch (event->kind) {
    case INPUT_KEY:
      consume_key(session, event->key.code, event->key.pressed);
      break;
    case INPUT_POINTER:
      consume_pointer(session, event);
      break;
    case INPUT_RESET:
      // Lost transport bytes can include a release; drop all held state.
      session->held_keys = 0;
      session->pending_accent = 0;
      session->left_button = false;
      session->drag = DESKTOP_DRAG_NONE;
      session->last_title_click.serial = 0;
      break;
  }
}

void desktop_session_set_time(DesktopSession* session, const CivilMinute* time) {
  DesktopCalendar* calendar = &session->scene.calendar;
  if (time == NULL) {
    calendar->available = false;
    calendar->visible = false;
    return;
  }
  if (!calendar->available || same_month(calendar->month, calendar->now.month)) {
    calendar->month = time->month;
  }
  calendar->now = *time;
  calendar->available = true;
}

bool desktop_session_calendar_month(const DesktopSession* session, CivilMonth* out) {
  if (session == NULL || out == NULL || !session->presented.calendar.visible ||
      session->presented.calendar_pose.opacity != UINT8_MAX) {
    return false;
  }
  *out = session->presented.calendar.month;
  return true;
}

bool desktop_session_animating(const DesktopSession* session) {
  const DesktopScene* shown = &session->presented;
  if ((shown->launcher_visible && shown->launcher_pose.opacity != UINT8_MAX) ||
      (shown->calendar.visible && shown->calendar_pose.opacity != UINT8_MAX)) {
    return true;
  }
  for (unsigned int i = 0; i < shown->window_count; ++i) {
    if (!shown->windows[i].minimized && shown->windows[i].pose.opacity != UINT8_MAX) {
      return true;
    }
  }
  return false;
}

unsigned int desktop_session_workspace(const DesktopSession* session) {
  return session->presented.workspace + 1U;
}

unsigned int desktop_session_window_count(const DesktopSession* session) {
  return desktop_scene_visible_count(&session->presented);
}

bool desktop_session_window(const DesktopSession* session, FrameRect* out_window) {
  if (session == NULL || out_window == NULL) {
    return false;
  }
  const DesktopWindow* front = desktop_scene_focus(&session->presented);
  if (front == NULL) {
    return false;
  }
  *out_window = front->panel;
  return true;
}

bool desktop_session_launcher_info(const DesktopSession* session, DesktopLauncherInfo* out_info) {
  if (session == NULL || out_info == NULL || !session->presented.launcher_visible) {
    return false;
  }
  const DesktopLauncher* launch = &session->presented.launch;
  *out_info = (DesktopLauncherInfo){launch->used, launch->count};
  return true;
}

bool desktop_session_overview_info(const DesktopSession* session, DesktopOverviewInfo* out_info) {
  if (session == NULL || out_info == NULL || !session->presented.overview.visible) {
    return false;
  }
  const DesktopOverview* overview = &session->presented.overview;
  *out_info = (DesktopOverviewInfo){desktop_overview_count(overview), overview->selected};
  return true;
}

bool desktop_session_present(DesktopSession* session,
                             const Framebuffer* buffer,
                             const Framebuffer* target,
                             uint64_t now_ns,
                             uint32_t* out_changes) {
  DesktopScene next = session->scene;
  bool motion = next.layer != NULL;
  next.launcher_pose = sample(DESKTOP_MOTION_LAUNCHER,
                              session->launcher_opened_ns,
                              now_ns,
                              session->geometry.scale,
                              (motion && next.launcher_visible && session->launcher_animated) != 0);
  snapshot_windows(session, &next, now_ns);
  if (session->drag == DESKTOP_DRAG_MOVE) {
    next.snap_guide =
        desktop_placement_rect(&session->geometry, snap_at(session, focused_window(session)));
  }
  next.resize_cursor = resize_cursor(session, &next);
  next.calendar_pose = sample(DESKTOP_MOTION_LAUNCHER,
                              session->calendar_opened_ns,
                              now_ns,
                              session->geometry.scale,
                              (motion && next.calendar.visible && !next.reduced_motion) != 0);
  uint32_t changes = 0;
  FrameRect damage =
      session->first_frame ? session->geometry.screen : damage_rect(session, &next, &changes);
  if (damage.width != 0 && (!framebuffer_can_present(target, buffer, damage) ||
                            (motion && (!framebuffer_disjoint(next.layer, target) ||
                                        !framebuffer_disjoint(next.layer, buffer))) ||
                            !desktop_render(buffer, &session->geometry, &next, damage) ||
                            !framebuffer_present(target, buffer, damage))) {
    return false;
  }
  session->presented = next;
  session->first_frame = false;
  *out_changes = changes;
  return true;
}

static void consume_key(DesktopSession* session, InputKey key, bool pressed) {
  if (key == INPUT_KEY_NONE || (unsigned int)key >= INPUT_KEY_COUNT) {
    return;
  }
  uint64_t bit = UINT64_C(1) << (unsigned int)key;
  if (!pressed) {
    session->held_keys &= ~bit;
    return;
  }
  if ((session->held_keys & bit) != 0) {
    return;
  }
  session->held_keys |= bit;
  session->last_title_click.serial = 0;
  consume_desktop_key(session, key);
}

static void consume_desktop_key(DesktopSession* session, InputKey key) {
  if (key == INPUT_KEY_CAPS_LOCK) {
    session->caps_lock = (!session->caps_lock) != 0;
  } else if (key >= INPUT_KEY_DIGIT_1 && key <= INPUT_KEY_DIGIT_3 &&
             (session->held_keys & k_control) != 0 && (session->held_keys & k_alt) != 0) {
    switch_workspace(session, (unsigned int)(key - INPUT_KEY_DIGIT_1));
  } else if (key == INPUT_KEY_F && (session->held_keys & k_control) != 0 &&
             (session->held_keys & k_alt) != 0) {
    toggle_tiling(session);
  } else if (key == INPUT_KEY_SPACE && (session->held_keys & k_control) != 0) {
    open_launcher(session);
  } else if (key == INPUT_KEY_C && (session->held_keys & k_control) != 0 &&
             (session->held_keys & k_shift) != 0) {
    toggle_calendar(session);
  } else if (key == INPUT_KEY_TAB && (session->held_keys & k_alt) != 0 &&
             (session->held_keys & k_control) != 0) {
    toggle_overview(session);
  } else if (session->scene.overview.visible) {
    consume_overview_key(session, key);
  } else if (key == INPUT_KEY_TAB && (session->held_keys & k_alt) != 0) {
    cycle_windows(session);
  } else if (session->scene.launcher_visible) {
    consume_launcher_key(session, key);
  } else if (session->scene.calendar.visible) {
    consume_calendar_key(session, key);
  } else {
    switch (key) {
      case INPUT_KEY_SPACE:
      case INPUT_KEY_ENTER:
        activate_window(session);
        break;
      case INPUT_KEY_TAB:
        advance_focus(session);
        break;
      case INPUT_KEY_ESCAPE:
        if (session->drag == DESKTOP_DRAG_NONE) {
          close_window(session);
        } else {
          session->drag = DESKTOP_DRAG_NONE;
        }
        break;
      default:
        break;
    }
  }
}

static void switch_workspace(DesktopSession* session, unsigned int workspace) {
  DesktopScene* scene = &session->scene;
  scene->launcher_visible = false;
  scene->calendar.visible = false;
  scene->overview.visible = false;
  session->pending_accent = 0;
  if (scene->workspace == workspace) {
    return;
  }
  WorkspaceStack* leaving = active_stack(session);
  for (unsigned int i = 0; i < leaving->count; ++i) {
    leaving->windows[i].animated = false;
  }
  scene->workspace = workspace;
  session->drag = DESKTOP_DRAG_NONE;
}

static WorkspaceStack* active_stack(DesktopSession* session) {
  return &session->workspaces[session->scene.workspace];
}

static void toggle_tiling(DesktopSession* session) {
  WorkspaceStack* stack = active_stack(session);
  stack->tiling = (!stack->tiling) != 0;
  stack->zoom = 0;
  for (unsigned int i = 0; i < stack->count; ++i) {
    stack->windows[i].animated = false;
  }
  session->drag = DESKTOP_DRAG_NONE;
  session->last_title_click.serial = 0;
  session->scene.launcher_visible = false;
  session->scene.calendar.visible = false;
  session->scene.overview.visible = false;
}

static unsigned int find_focus(const WorkspaceStack* stack) {
  for (unsigned int i = stack->count; i != 0; --i) {
    if (!stack->windows[i - 1U].minimized) {
      return i - 1U;
    }
  }
  return stack->count;
}

static WorkspaceWindow* focused_window(DesktopSession* session) {
  WorkspaceStack* stack = active_stack(session);
  unsigned int index = find_focus(stack);
  return index == stack->count ? NULL : &stack->windows[index];
}

static unsigned int find_window(const WorkspaceStack* stack, DesktopPage page) {
  for (unsigned int i = 0; i < stack->count; ++i) {
    if (stack->windows[i].page == page) {
      return i;
    }
  }
  return stack->count;
}

static WorkspaceWindow* raise_window(DesktopSession* session, unsigned int index) {
  WorkspaceStack* stack = active_stack(session);
  unsigned int count = stack->count;
  if (index >= count || count > DESKTOP_PAGE_COUNT) {
    return NULL;
  }
  WorkspaceWindow selected = stack->windows[index];
  if (selected.minimized) {
    selected.minimized = false;
    selected.opened_ns = session->latest_input_ns;
    selected.animated = (!session->scene.reduced_motion) != 0;
  }
  for (unsigned int i = index + 1U; i < count; ++i) {
    stack->windows[i - 1U] = stack->windows[i];
  }
  WorkspaceWindow* front = &stack->windows[count - 1U];
  *front = selected;
  if (front->serial != stack->zoom) {
    stack->zoom = 0;
  }
  session->drag = DESKTOP_DRAG_NONE;
  return front;
}

static WorkspaceWindow* focus_shown_window(DesktopSession* session, const DesktopWindow* shown) {
  if (session->scene.workspace != session->presented.workspace) {
    return NULL;
  }
  WorkspaceStack* stack = active_stack(session);
  unsigned int index = find_window(stack, shown->page);
  if (index == stack->count || stack->windows[index].serial != shown->serial ||
      stack->windows[index].minimized != shown->minimized) {
    return NULL;
  }
  return raise_window(session, index);
}

static void cycle_windows(DesktopSession* session) {
  WorkspaceStack* stack = active_stack(session);
  if (stack->count < 2 || stack->count > DESKTOP_PAGE_COUNT) {
    return;
  }
  unsigned int front = find_focus(stack);
  if (front >= stack->count || front >= DESKTOP_PAGE_COUNT) {
    return;
  }
  unsigned int back = 0;
  while (back < front && stack->windows[back].minimized) {
    ++back;
  }
  if (back == front) {
    return;
  }
  WorkspaceWindow selected = stack->windows[front];
  for (unsigned int i = front; i > back; --i) {
    stack->windows[i] = stack->windows[i - 1U];
  }
  stack->windows[back] = selected;
  stack->zoom = 0;
  session->scene.launcher_visible = false;
  session->scene.calendar.visible = false;
  session->drag = DESKTOP_DRAG_NONE;
}

static void snapshot_windows(const DesktopSession* session, DesktopScene* next, uint64_t now_ns) {
  const WorkspaceStack* stack = &session->workspaces[next->workspace];
  FrameRect tiles[DESKTOP_PAGE_COUNT] = {0};
  next->window_count = stack->count;
  next->tiling = stack->tiling;
  next->stacked_tiles = (stack->tiling && (stack->zoom != 0 ||
                                           !arrange_tiles(&session->geometry, stack, tiles))) != 0;
  for (unsigned int i = 0; i < stack->count; ++i) {
    const WorkspaceWindow* window = &stack->windows[i];
    DesktopPlacement placement = window_placement(window);
    FrameRect panel = placement == DESKTOP_PLACEMENT_FLOATING
                          ? window->panel
                          : desktop_placement_rect(&session->geometry, placement);
    if (stack->tiling && !window->minimized) {
      panel = next->stacked_tiles ? session->geometry.maximized_panel : tiles[i];
      placement =
          stack->zoom == window->serial ? DESKTOP_PLACEMENT_MAXIMIZED : DESKTOP_PLACEMENT_TILE;
    }
    next->windows[i] = (DesktopWindow){
        .panel = panel,
        .pose = sample(DESKTOP_MOTION_WINDOW,
                       window->opened_ns,
                       now_ns,
                       session->geometry.scale,
                       window->animated),
        .serial = window->serial,
        .page = window->page,
        .control = window->control,
        .minimized = window->minimized,
        .placement = placement,
    };
  }
}

static bool
arrange_tiles(const DesktopGeometry* geometry, const WorkspaceStack* stack, FrameRect* out) {
  unsigned int order[DESKTOP_PAGE_COUNT];
  unsigned int count = 0;
  // The stack is ordered by focus. Opening serials keep tile positions stable
  // when the user clicks a different window or switches focus with Alt+Tab.
  for (unsigned int i = 0; i < stack->count; ++i) {
    if (stack->windows[i].minimized) {
      continue;
    }
    unsigned int at = count++;
    while (at != 0 && stack->windows[order[at - 1U]].serial > stack->windows[i].serial) {
      order[at] = order[at - 1U];
      --at;
    }
    order[at] = i;
  }
  if (count == 0) {
    return true;
  }
  DesktopPage pages[DESKTOP_PAGE_COUNT];
  FrameRect tiles[DESKTOP_PAGE_COUNT];
  for (unsigned int i = 0; i < count; ++i) {
    pages[i] = stack->windows[order[i]].page;
  }
  if (!desktop_tile_layout(geometry, pages, count, tiles)) {
    return false;
  }
  for (unsigned int i = 0; i < count; ++i) {
    out[order[i]] = tiles[i];
  }
  return true;
}

static void toggle_overview(DesktopSession* session) {
  DesktopScene* scene = &session->scene;
  if (scene->overview.visible) {
    scene->overview.visible = false;
    return;
  }
  DesktopOverview overview = {.visible = true};
  for (unsigned int workspace = 0; workspace < DESKTOP_WORKSPACE_COUNT; ++workspace) {
    const WorkspaceStack* stack = &session->workspaces[workspace];
    unsigned int slot = workspace * DESKTOP_PAGE_COUNT;
    for (unsigned int page = 0; page < DESKTOP_PAGE_COUNT; ++page) {
      unsigned int index = find_window(stack, (DesktopPage)page);
      if (index != stack->count) {
        const WorkspaceWindow* window = &stack->windows[index];
        overview.tasks[slot++] = (DesktopTask){window->serial, window->page, window->minimized};
      }
    }
  }
  overview.selected = ((scene->workspace * DESKTOP_PAGE_COUNT) + DESKTOP_OVERVIEW_SLOTS - 1U) %
                      DESKTOP_OVERVIEW_SLOTS;
  desktop_overview_step(&overview, false);
  scene->overview = overview;
  scene->launcher_visible = false;
  scene->calendar.visible = false;
  session->drag = DESKTOP_DRAG_NONE;
}

static void consume_overview_key(DesktopSession* session, InputKey key) {
  DesktopOverview* overview = &session->scene.overview;
  switch (key) {
    case INPUT_KEY_ESCAPE:
      overview->visible = false;
      break;
    case INPUT_KEY_TAB:
      desktop_overview_step(overview, (session->held_keys & k_shift) != 0);
      break;
    case INPUT_KEY_UP:
    case INPUT_KEY_LEFT:
      desktop_overview_step(overview, true);
      break;
    case INPUT_KEY_DOWN:
    case INPUT_KEY_RIGHT:
      desktop_overview_step(overview, false);
      break;
    case INPUT_KEY_ENTER:
    case INPUT_KEY_SPACE:
      activate_task(session, overview, overview->selected);
      break;
    default:
      break;
  }
}

static void
activate_task(DesktopSession* session, const DesktopOverview* overview, unsigned int slot) {
  if (slot >= DESKTOP_OVERVIEW_SLOTS || overview->tasks[slot].serial == 0) {
    return;
  }
  const DesktopTask* task = &overview->tasks[slot];
  unsigned int workspace = slot / DESKTOP_PAGE_COUNT;
  const WorkspaceStack* stack = &session->workspaces[workspace];
  unsigned int index = find_window(stack, task->page);
  if (index < stack->count && stack->windows[index].serial == task->serial) {
    switch_workspace(session, workspace);
    (void)raise_window(session, index);
  }
}

static void consume_launcher_key(DesktopSession* session, InputKey key) {
  DesktopLauncher* launch = &session->scene.launch;
  bool shift = (session->held_keys & k_shift) != 0;
  switch (key) {
    case INPUT_KEY_ENTER:
      if (launch->count != 0) {
        open_window(session, launch->matches[launch->selected]);
      }
      break;
    case INPUT_KEY_ESCAPE:
      session->scene.launcher_visible = false;
      break;
    case INPUT_KEY_UP:
    case INPUT_KEY_DOWN:
    case INPUT_KEY_TAB:
      desktop_launcher_move(launch, (key == INPUT_KEY_UP || (key == INPUT_KEY_TAB && shift)) != 0);
      break;
    case INPUT_KEY_BACKSPACE:
      if (session->pending_accent != 0) {
        session->pending_accent = 0;
      } else {
        desktop_launcher_erase(launch);
      }
      break;
    default:
      if ((session->held_keys & (k_control | k_alt)) == 0) {
        KeyboardEsText text =
            keyboard_es_text(key, shift, session->caps_lock, &session->pending_accent);
        desktop_launcher_insert(launch, text.scalars, text.count);
      }
      break;
  }
}

static void consume_calendar_key(DesktopSession* session, InputKey key) {
  switch (key) {
    case INPUT_KEY_ESCAPE:
      session->scene.calendar.visible = false;
      break;
    case INPUT_KEY_LEFT:
      move_calendar(session, true);
      break;
    case INPUT_KEY_RIGHT:
      move_calendar(session, false);
      break;
    default:
      break;
  }
}

static void toggle_calendar(DesktopSession* session) {
  DesktopCalendar* calendar = &session->scene.calendar;
  if (!calendar->available) {
    return;
  }
  calendar->visible = (!calendar->visible) != 0;
  if (calendar->visible) {
    calendar->month = calendar->now.month;
    session->scene.launcher_visible = false;
    session->scene.overview.visible = false;
    session->drag = DESKTOP_DRAG_NONE;
    session->calendar_opened_ns = session->latest_input_ns;
  }
}

static void move_calendar(DesktopSession* session, bool earlier) {
  CivilMonth month;
  if (civil_adjacent_month(session->scene.calendar.month, earlier, &month)) {
    session->scene.calendar.month = month;
  }
}

static void activate_window(DesktopSession* session) {
  WorkspaceWindow* window = focused_window(session);
  if (window == NULL) {
    return;
  }
  if (window->control == DESKTOP_CONTROL_CLOSE) {
    close_window(session);
  } else if (window->control == DESKTOP_CONTROL_MINIMIZE) {
    minimize_window(session, window);
  } else if (window->control == DESKTOP_CONTROL_MAXIMIZE) {
    toggle_maximize(session, window);
  } else if (window->page == DESKTOP_PAGE_ACCESSIBILITY) {
    toggle_motion(session);
  }
}

static void advance_focus(DesktopSession* session) {
  WorkspaceWindow* window = focused_window(session);
  if (window == NULL) {
    return;
  }
  switch (window->control) {
    case DESKTOP_CONTROL_CONTENT:
      window->control = DESKTOP_CONTROL_CLOSE;
      break;
    case DESKTOP_CONTROL_CLOSE:
      window->control = DESKTOP_CONTROL_MAXIMIZE;
      break;
    case DESKTOP_CONTROL_MAXIMIZE:
      window->control = DESKTOP_CONTROL_MINIMIZE;
      break;
    case DESKTOP_CONTROL_MINIMIZE:
      window->control = window->page == DESKTOP_PAGE_ACCESSIBILITY && session->scene.layer != NULL
                            ? DESKTOP_CONTROL_CONTENT
                            : DESKTOP_CONTROL_CLOSE;
      break;
  }
}

static void toggle_motion(DesktopSession* session) {
  DesktopScene* scene = &session->scene;
  WorkspaceWindow* window = focused_window(session);
  if (scene->layer == NULL || window == NULL) {
    return;
  }
  window->control = DESKTOP_CONTROL_CONTENT;
  scene->reduced_motion = (!scene->reduced_motion) != 0;
  if (scene->reduced_motion) {
    // Finish the current opening. Re-enabling motion applies to future opens.
    session->launcher_animated = false;
    WorkspaceStack* stack = active_stack(session);
    for (unsigned int i = 0; i < stack->count; ++i) {
      stack->windows[i].animated = false;
    }
  }
}

static void consume_pointer(DesktopSession* session, const InputEvent* event) {
  DesktopScene* scene = &session->scene;
  FrameRect screen = session->geometry.screen;
  scene->cursor_x = clamp((int64_t)scene->cursor_x + event->pointer.dx, 0, screen.width - 1);
  scene->cursor_y = clamp((int64_t)scene->cursor_y + event->pointer.dy, 0, screen.height - 1);
  // A release packet may carry the last movement of the gesture.
  if (session->drag == DESKTOP_DRAG_TITLE) {
    update_title_press(session, event->pointer.left);
  } else if (session->drag != DESKTOP_DRAG_NONE) {
    drag(session);
  }
  if (event->pointer.left && !session->left_button) {
    click(session);
    if (session->drag != DESKTOP_DRAG_TITLE) {
      session->last_title_click.serial = 0;
    }
  }
  session->left_button = event->pointer.left;
  if (!session->left_button) {
    if (session->drag == DESKTOP_DRAG_MOVE) {
      finish_drag(session);
    }
    session->drag = DESKTOP_DRAG_NONE;
  }
}

static void click(DesktopSession* session) {
  DesktopScene* scene = &session->scene;
  const DesktopGeometry* geometry = &session->geometry;
  uint32_t x = scene->cursor_x;
  uint32_t y = scene->cursor_y;
  if (rect_contains(geometry->tiling_button, x, y)) {
    toggle_tiling(session);
    return;
  }
  if (click_overview(session, x, y)) {
    return;
  }
  unsigned int workspace = desktop_workspace_at(geometry, x, y);
  if (workspace != DESKTOP_WORKSPACE_COUNT) {
    switch_workspace(session, workspace);
    return;
  }
  if (rect_contains(geometry->calendar.top_clock, x, y) ||
      rect_contains(geometry->calendar.task_clock, x, y)) {
    toggle_calendar(session);
    return;
  }
  if (rect_contains(geometry->start, x, y)) {
    if (scene->launcher_visible) {
      scene->launcher_visible = false;
    } else {
      open_launcher(session);
    }
    return;
  }
  if (click_task_button(session, x, y)) {
    return;
  }
  if (scene->calendar.visible) {
    click_calendar(session, x, y);
  } else if (scene->launcher_visible) {
    click_launcher(session, x, y);
  } else {
    click_window(session, x, y);
  }
}

static bool click_overview(DesktopSession* session, uint32_t x, uint32_t y) {
  const DesktopGeometry* geometry = &session->geometry;
  const DesktopOverviewGeometry* layout = &geometry->overview;
  if (rect_contains(layout->top_button, x, y) || rect_contains(layout->task_button, x, y)) {
    toggle_overview(session);
    return true;
  }
  const DesktopOverview* shown = &session->presented.overview;
  bool active = session->scene.overview.visible;
  if ((!active && !shown->visible) || !rect_contains(geometry->work, x, y)) {
    return false;
  }
  if (active && shown->visible) {
    if (rect_contains(layout->close, x, y)) {
      session->scene.overview.visible = false;
    } else {
      activate_task(session, shown, desktop_overview_at(layout, shown, x, y));
    }
  }
  return true;
}

static void click_calendar(DesktopSession* session, uint32_t x, uint32_t y) {
  const DesktopScene* shown = &session->presented;
  uint16_t scale = session->geometry.scale;
  FrameRect bounds = desktop_calendar_bounds(&session->geometry, shown);
  if (!shown->calendar.visible || !rect_contains(bounds, x, y)) {
    session->scene.calendar.visible = false;
  } else if (rect_contains(desktop_calendar_button(bounds, scale, false), x, y)) {
    move_calendar(session, true);
  } else if (rect_contains(desktop_calendar_button(bounds, scale, true), x, y)) {
    move_calendar(session, false);
  }
}

static void click_launcher(DesktopSession* session, uint32_t x, uint32_t y) {
  const DesktopScene* shown = &session->presented;
  const DesktopGeometry* geometry = &session->geometry;
  FrameRect bounds = desktop_launcher_bounds(geometry, shown);
  if (!shown->launcher_visible || shown->launcher_pose.opacity == 0 ||
      !rect_contains(bounds, x, y)) {
    session->scene.launcher_visible = false;
    return;
  }
  for (unsigned int i = 0; i < shown->launch.count; ++i) {
    if (rect_contains(desktop_launch_item(bounds, geometry->scale, i), x, y)) {
      open_window(session, shown->launch.matches[i]);
      return;
    }
  }
}

static void click_window(DesktopSession* session, uint32_t x, uint32_t y) {
  uint16_t scale = session->geometry.scale;
  WindowHit hit;
  if (!window_at(&session->presented, scale, x, y, &hit)) {
    return;
  }
  WorkspaceWindow* focused = focus_shown_window(session, hit.window);
  if (focused == NULL) {
    return;
  }
  FrameRect panel = {0, 0, hit.window->panel.width, hit.window->panel.height};
  if (hit.window->placement == DESKTOP_PLACEMENT_FLOATING &&
      rect_contains(desktop_resize_corner(panel, scale), hit.x, hit.y)) {
    // Keep the offset to the far edge so pressing inside the grip does not
    // change the size until the pointer moves.
    session->grab_x = (int64_t)focused->panel.x + focused->panel.width - x;
    session->grab_y = (int64_t)focused->panel.y + focused->panel.height - y;
    session->drag = DESKTOP_DRAG_RESIZE;
    focused->animated = false;
    return;
  }
  if (hit.y >= display_pixels(scale, DESKTOP_TITLE_BAR)) {
    if (hit.window->page == DESKTOP_PAGE_ACCESSIBILITY &&
        rect_contains(desktop_motion_row(panel, scale), hit.x, hit.y)) {
      toggle_motion(session);
    }
    return;
  }
  if (rect_contains(desktop_chrome_button(panel, scale, DESKTOP_CONTROL_CLOSE), hit.x, hit.y)) {
    close_window(session);
    return;
  }
  if (rect_contains(desktop_chrome_button(panel, scale, DESKTOP_CONTROL_MINIMIZE), hit.x, hit.y)) {
    minimize_window(session, focused);
    return;
  }
  if (rect_contains(desktop_chrome_button(panel, scale, DESKTOP_CONTROL_MAXIMIZE), hit.x, hit.y)) {
    focused->control = DESKTOP_CONTROL_MAXIMIZE;
    toggle_maximize(session, focused);
    return;
  }
  session->title_press = (TitleClick){focused->serial, session->latest_input_ns, x, y};
  session->drag_origin = focused->panel;
  session->grab_x = hit.x;
  session->grab_y = hit.y;
  session->drag = DESKTOP_DRAG_TITLE;
  focused->animated = false;
}

static bool
window_at(const DesktopScene* scene, uint16_t scale, uint32_t x, uint32_t y, WindowHit* out) {
  const DesktopWindow* front = scene->stacked_tiles ? desktop_scene_focus(scene) : NULL;
  for (unsigned int i = scene->window_count; i != 0; --i) {
    const DesktopWindow* window = &scene->windows[i - 1U];
    FrameRect body = desktop_window_body(window, scale);
    if (window->minimized || (front != NULL && window != front) || window->pose.opacity == 0 ||
        (scene->tiling && !scene->stacked_tiles && !rect_contains(window->panel, x, y)) ||
        !rect_contains(body, x, y)) {
      continue;
    }
    // Convert back to source coordinates using the same geometry as the blit.
    FrameRect bounds = desktop_window_bounds(window, scale);
    uint32_t width = window->panel.width + display_pixels(scale, DESKTOP_SHADOW_X);
    uint32_t height = window->panel.height + display_pixels(scale, DESKTOP_SHADOW_Y);
    *out = (WindowHit){
        window,
        (uint32_t)((uint64_t)(x - body.x) * width / bounds.width),
        (uint32_t)((uint64_t)(y - body.y) * height / bounds.height),
    };
    return true;
  }
  return false;
}

static bool resize_cursor(const DesktopSession* session, const DesktopScene* scene) {
  if (session->drag != DESKTOP_DRAG_NONE) {
    return session->drag == DESKTOP_DRAG_RESIZE;
  }
  if (scene->overview.visible || scene->launcher_visible || scene->calendar.visible) {
    return false;
  }
  uint16_t scale = session->geometry.scale;
  WindowHit hit;
  if (!window_at(scene, scale, scene->cursor_x, scene->cursor_y, &hit) ||
      hit.window->placement != DESKTOP_PLACEMENT_FLOATING) {
    return false;
  }
  FrameRect panel = {0, 0, hit.window->panel.width, hit.window->panel.height};
  return rect_contains(desktop_resize_corner(panel, scale), hit.x, hit.y);
}

static bool click_task_button(DesktopSession* session, uint32_t x, uint32_t y) {
  const DesktopScene* shown = &session->presented;
  const DesktopWindow* front = desktop_scene_focus(shown);
  for (unsigned int i = 0; i < shown->window_count; ++i) {
    const DesktopWindow* window = &shown->windows[i];
    if (!rect_contains(desktop_task_button(&session->geometry, shown, window->page), x, y)) {
      continue;
    }
    WorkspaceWindow* focused = focus_shown_window(session, window);
    if (focused == NULL) {
      return true;
    }
    if (window == front) {
      minimize_window(session, focused);
    }
    session->scene.launcher_visible = false;
    session->scene.calendar.visible = false;
    session->scene.overview.visible = false;
    return true;
  }
  return false;
}

static void open_launcher(DesktopSession* session) {
  if (!session->scene.launcher_visible) {
    session->scene.launcher_visible = true;
    session->scene.calendar.visible = false;
    session->scene.overview.visible = false;
    session->drag = DESKTOP_DRAG_NONE;
    desktop_launcher_reset(&session->scene.launch);
    session->pending_accent = 0;
    session->launcher_animated = (!session->scene.reduced_motion) != 0;
    session->launcher_opened_ns = session->latest_input_ns;
  }
}

static void open_window(DesktopSession* session, DesktopPage page) {
  DesktopScene* scene = &session->scene;
  WorkspaceStack* stack = active_stack(session);
  unsigned int index = find_window(stack, page);
  scene->launcher_visible = false;
  if (index != stack->count) {
    (void)raise_window(session, index);
    return;
  }
  if (stack->count >= DESKTOP_PAGE_COUNT || session->next_window_serial == UINT64_MAX) {
    return;
  }
  FrameRect panel = page == DESKTOP_PAGE_SYSTEM ? session->geometry.system_panel
                                                : session->geometry.initial_panel;
  enum {
    CASCADE_STEP = 24
  };
  uint32_t offset = display_pixels(session->geometry.scale, CASCADE_STEP * stack->count);
  position_window(&session->geometry, &panel, (int64_t)panel.x + offset, (int64_t)panel.y + offset);
  stack->windows[stack->count++] = (WorkspaceWindow){
      .panel = panel,
      .serial = ++session->next_window_serial,
      .opened_ns = session->latest_input_ns,
      .page = page,
      .control = page == DESKTOP_PAGE_SYSTEM ||
                         (page == DESKTOP_PAGE_ACCESSIBILITY && scene->layer == NULL)
                     ? DESKTOP_CONTROL_CLOSE
                     : DESKTOP_CONTROL_CONTENT,
      .animated = (!scene->reduced_motion) != 0,
  };
  stack->zoom = 0;
  session->drag = DESKTOP_DRAG_NONE;
}

static void close_window(DesktopSession* session) {
  WorkspaceStack* stack = active_stack(session);
  unsigned int count = stack->count;
  if (count > DESKTOP_PAGE_COUNT) {
    return;
  }
  unsigned int index = find_focus(stack);
  if (index < count) {
    for (unsigned int i = index + 1U; i < count; ++i) {
      stack->windows[i - 1U] = stack->windows[i];
    }
    --stack->count;
  }
  stack->zoom = 0;
  session->drag = DESKTOP_DRAG_NONE;
}

static void minimize_window(DesktopSession* session, WorkspaceWindow* window) {
  window->minimized = true;
  window->animated = false;
  active_stack(session)->zoom = 0;
  session->drag = DESKTOP_DRAG_NONE;
}

static void toggle_maximize(DesktopSession* session, WorkspaceWindow* window) {
  WorkspaceStack* stack = active_stack(session);
  if (stack->tiling) {
    stack->zoom = stack->zoom == window->serial ? 0 : window->serial;
  } else {
    window->maximized = (!window->maximized) != 0;
  }
  window->animated = false;
  session->drag = DESKTOP_DRAG_NONE;
  session->last_title_click.serial = 0;
}

static DesktopPlacement window_placement(const WorkspaceWindow* window) {
  return window->maximized ? DESKTOP_PLACEMENT_MAXIMIZED : window->snap;
}

static DesktopPlacement snap_at(const DesktopSession* session, const WorkspaceWindow* window) {
  if (window == NULL) {
    return DESKTOP_PLACEMENT_FLOATING;
  }
  enum {
    SNAP_TOP = 54,
    SNAP_SIDE = 24,
  };
  const DesktopGeometry* geometry = &session->geometry;
  uint16_t scale = geometry->scale;
  if (session->scene.cursor_y < display_pixels(scale, SNAP_TOP)) {
    return DESKTOP_PLACEMENT_MAXIMIZED;
  }
  uint32_t x = session->scene.cursor_x;
  uint32_t side = display_pixels(scale, SNAP_SIDE);
  DesktopPlacement snap = DESKTOP_PLACEMENT_FLOATING;
  if (x < side) {
    snap = DESKTOP_PLACEMENT_LEFT;
  } else if (x > geometry->screen.width - side) {
    snap = DESKTOP_PLACEMENT_RIGHT;
  }
  uint32_t minimum = desktop_window_minimum(window->page, scale).width;
  return desktop_placement_rect(geometry, snap).width >= minimum ? snap
                                                                 : DESKTOP_PLACEMENT_FLOATING;
}

static void finish_drag(DesktopSession* session) {
  WorkspaceWindow* window = focused_window(session);
  if (window == NULL) {
    return;
  }
  DesktopPlacement snap = snap_at(session, window);
  if (snap == DESKTOP_PLACEMENT_FLOATING) {
    return;
  }
  window->panel = session->drag_origin;
  if (snap == DESKTOP_PLACEMENT_MAXIMIZED) {
    toggle_maximize(session, window);
    return;
  }
  window->snap = snap;
}

static void update_title_press(DesktopSession* session, bool held) {
  WorkspaceWindow* window = focused_window(session);
  if (window == NULL || window->serial != session->title_press.serial) {
    session->drag = DESKTOP_DRAG_NONE;
    session->last_title_click.serial = 0;
    return;
  }
  if (!near_title_click(session, session->title_press)) {
    session->last_title_click.serial = 0;
    session->drag = DESKTOP_DRAG_NONE;
    if (!active_stack(session)->tiling && !window->maximized) {
      if (window->snap != DESKTOP_PLACEMENT_FLOATING) {
        FrameRect snapped = desktop_placement_rect(&session->geometry, window->snap);
        // Keep the relative point grabbed in the title as its width changes.
        session->grab_x = (session->grab_x * window->panel.width) / snapped.width;
        window->snap = DESKTOP_PLACEMENT_FLOATING;
      }
      session->drag = DESKTOP_DRAG_MOVE;
      drag(session);
    }
    return;
  }
  if (held) {
    return;
  }
  TitleClick previous = session->last_title_click;
  session->last_title_click.serial = 0;
  if (!recent_title_click(session, session->title_press)) {
    return;
  }
  if (previous.serial == window->serial && near_title_click(session, previous) &&
      recent_title_click(session, previous)) {
    toggle_maximize(session, window);
    return;
  }
  session->last_title_click = session->title_press;
  session->last_title_click.time_ns = session->latest_input_ns;
}

static bool near_title_click(const DesktopSession* session, TitleClick click) {
  int64_t limit = display_pixels(session->geometry.scale, 4);
  int64_t dx = (int64_t)session->scene.cursor_x - click.x;
  int64_t dy = (int64_t)session->scene.cursor_y - click.y;
  return (dx >= -limit && dx <= limit && dy >= -limit && dy <= limit) != 0;
}

static bool recent_title_click(const DesktopSession* session, TitleClick click) {
  return (session->latest_input_ns >= click.time_ns &&
          session->latest_input_ns - click.time_ns <= k_double_click_ns) != 0;
}

static void drag(DesktopSession* session) {
  WorkspaceWindow* window = focused_window(session);
  if (window == NULL) {
    return;
  }
  if (session->drag == DESKTOP_DRAG_RESIZE) {
    resize_window(&session->geometry,
                  window,
                  (int64_t)session->scene.cursor_x + session->grab_x,
                  (int64_t)session->scene.cursor_y + session->grab_y);
    return;
  }
  position_window(&session->geometry,
                  &window->panel,
                  (int64_t)session->scene.cursor_x - session->grab_x,
                  (int64_t)session->scene.cursor_y - session->grab_y);
}

static void
position_window(const DesktopGeometry* geometry, FrameRect* panel, int64_t x, int64_t y) {
  FrameRect work = geometry->work;
  uint16_t scale = geometry->scale;
  uint32_t right = work.x + work.width - panel->width - display_pixels(scale, DESKTOP_SHADOW_X);
  uint32_t bottom = work.y + work.height - panel->height - display_pixels(scale, DESKTOP_SHADOW_Y);
  panel->x = clamp(x, work.x, right);
  panel->y = clamp(y, work.y, bottom);
}

static void resize_window(const DesktopGeometry* geometry,
                          WorkspaceWindow* window,
                          int64_t right,
                          int64_t bottom) {
  FrameRect* panel = &window->panel;
  FrameRect work = geometry->work;
  uint16_t scale = geometry->scale;
  uint32_t max_width = work.x + work.width - panel->x - display_pixels(scale, DESKTOP_SHADOW_X);
  uint32_t max_height = work.y + work.height - panel->y - display_pixels(scale, DESKTOP_SHADOW_Y);
  FrameRect minimum = desktop_window_minimum(window->page, scale);
  uint32_t min_width = minimum.width;
  uint32_t min_height = minimum.height;
  panel->width = clamp(right - panel->x, min_width < max_width ? min_width : max_width, max_width);
  panel->height =
      clamp(bottom - panel->y, min_height < max_height ? min_height : max_height, max_height);
}

static uint32_t clamp(int64_t value, uint32_t lower, uint32_t upper) {
  if (value < lower) {
    return lower;
  }
  return value > upper ? upper : (uint32_t)value;
}

static FrameRect cursor_area(const DesktopScene* scene, uint16_t scale) {
  return (FrameRect){scene->cursor_x,
                     scene->cursor_y,
                     display_pixels(scale, DESKTOP_CURSOR_WIDTH),
                     display_pixels(scale, DESKTOP_CURSOR_HEIGHT)};
}

static FrameRect launcher_ink(const DesktopGeometry* geometry, const DesktopScene* scene) {
  return scene->launcher_visible && scene->launcher_pose.opacity != 0
             ? desktop_launcher_bounds(geometry, scene)
             : (FrameRect){0};
}

static FrameRect window_ink(const DesktopWindow* window, uint16_t scale) {
  return window != NULL && !window->minimized && window->pose.opacity != 0
             ? desktop_window_bounds(window, scale)
             : (FrameRect){0};
}

static FrameRect windows_ink(const DesktopScene* scene, uint16_t scale) {
  FrameRect dirty = {0};
  for (unsigned int i = 0; i < scene->window_count; ++i) {
    dirty = rect_cover(dirty, window_ink(&scene->windows[i], scale));
  }
  return dirty;
}

static DesktopPose
sample(DesktopMotion motion, uint64_t opened_ns, uint64_t now_ns, uint16_t scale, bool animate) {
  if (!animate) {
    return desktop_motion_rest();
  }
  return desktop_motion_sample(motion, now_ns < opened_ns ? 0 : now_ns - opened_ns, scale);
}

static bool pose_changed(DesktopPose left, DesktopPose right) {
  return (left.opacity != right.opacity || left.down != right.down || left.scale != right.scale) !=
         0;
}

static FrameRect
damage_rect(const DesktopSession* session, const DesktopScene* next, uint32_t* out_changes) {
  const DesktopScene* previous = &session->presented;
  const DesktopGeometry* geometry = &session->geometry;
  FrameRect dirty = {0};
  uint32_t changes = 0;
  if (previous->cursor_x != next->cursor_x || previous->cursor_y != next->cursor_y ||
      previous->resize_cursor != next->resize_cursor) {
    dirty = rect_cover(cursor_area(previous, geometry->scale), cursor_area(next, geometry->scale));
  }
  bool launcher_toggled = (previous->launcher_visible != next->launcher_visible) != 0;
  if (launcher_toggled) {
    dirty = rect_cover(dirty, geometry->start);
    changes |= (uint32_t)(next->launcher_visible ? DESKTOP_LAUNCHER_OPEN : DESKTOP_LAUNCHER_CLOSE);
  }
  bool query_changed =
      (next->launcher_visible && previous->launch.revision != next->launch.revision) != 0;
  if (query_changed) {
    changes |= (uint32_t)DESKTOP_LAUNCHER_SEARCH;
  }
  if (launcher_toggled || query_changed ||
      (next->launcher_visible && (previous->launch.selected != next->launch.selected ||
                                  pose_changed(previous->launcher_pose, next->launcher_pose)))) {
    dirty = rect_cover(dirty,
                       rect_cover(launcher_ink(geometry, previous), launcher_ink(geometry, next)));
    if (next->launcher_visible) {
      changes |= motion_changes(previous->launcher_visible,
                                previous->launcher_pose,
                                next->launcher_pose,
                                DESKTOP_LAUNCHER_FRAME,
                                DESKTOP_LAUNCHER_SETTLED);
    }
  }

  dirty = rect_cover(dirty, workspace_damage(previous, next, geometry));
  if (previous->tiling != next->tiling) {
    dirty = rect_cover(dirty, geometry->tiling_button);
    changes |= (uint32_t)(next->tiling ? DESKTOP_TILING_ENABLED : DESKTOP_TILING_DISABLED);
  }
  if (previous->workspace != next->workspace) {
    changes |= (uint32_t)DESKTOP_WORKSPACE_SWITCH;
  }
  dirty = rect_cover(dirty, window_damage(previous, next, geometry, &changes));
  const FrameRect old_guide = previous->snap_guide;
  const FrameRect guide = next->snap_guide;
  if (old_guide.x != guide.x || old_guide.width != guide.width) {
    dirty = rect_cover(dirty, rect_cover(old_guide, guide));
    changes |= (uint32_t)(guide.width == 0 ? DESKTOP_SNAP_GUIDE_HIDDEN : DESKTOP_SNAP_GUIDE);
  }
  dirty = rect_cover(dirty, calendar_damage(previous, next, geometry, &changes));
  dirty = rect_cover(dirty, overview_damage(previous, next, geometry, &changes));
  *out_changes = changes;
  return rect_intersection(dirty, geometry->screen);
}

static FrameRect overview_damage(const DesktopScene* previous,
                                 const DesktopScene* next,
                                 const DesktopGeometry* geometry,
                                 uint32_t* changes) {
  const DesktopOverviewGeometry* layout = &geometry->overview;
  const DesktopOverview* before = &previous->overview;
  const DesktopOverview* after = &next->overview;
  if (before->visible != after->visible) {
    *changes |= (uint32_t)(after->visible ? DESKTOP_OVERVIEW_OPEN : DESKTOP_OVERVIEW_CLOSE);
    return rect_cover(geometry->work, rect_cover(layout->top_button, layout->task_button));
  }
  if (!after->visible) {
    return (FrameRect){0};
  }
  FrameRect dirty = {0};
  if (before->selected != after->selected) {
    *changes |= (uint32_t)DESKTOP_OVERVIEW_SELECT;
    dirty = rect_cover(desktop_overview_card(layout, before->selected),
                       desktop_overview_card(layout, after->selected));
  }
  if (previous->workspace != next->workspace || !same_tasks(before, after)) {
    return geometry->work;
  }
  unsigned int old_hot =
      desktop_overview_at(layout, before, previous->cursor_x, previous->cursor_y);
  unsigned int hot = desktop_overview_at(layout, after, next->cursor_x, next->cursor_y);
  if (old_hot != hot) {
    dirty = rect_cover(
        dirty,
        rect_cover(desktop_overview_card(layout, old_hot), desktop_overview_card(layout, hot)));
  }
  return dirty;
}

static bool same_tasks(const DesktopOverview* previous, const DesktopOverview* next) {
  for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
    if (previous->tasks[i].serial != next->tasks[i].serial ||
        previous->tasks[i].minimized != next->tasks[i].minimized) {
      return false;
    }
  }
  return true;
}

static FrameRect calendar_damage(const DesktopScene* previous,
                                 const DesktopScene* next,
                                 const DesktopGeometry* geometry,
                                 uint32_t* changes) {
  const DesktopCalendar* old = &previous->calendar;
  const DesktopCalendar* calendar = &next->calendar;
  bool toggled = (old->visible != calendar->visible) != 0;
  bool month_changed = (!same_month(old->month, calendar->month)) != 0;
  bool time_changed = (!same_minute(old, calendar)) != 0;
  FrameRect dirty = {0};
  if (time_changed || toggled) {
    dirty = rect_cover(geometry->calendar.top_clock, geometry->calendar.task_clock);
  }
  if (toggled ||
      (calendar->visible && (month_changed || time_changed ||
                             pose_changed(previous->calendar_pose, next->calendar_pose)))) {
    if (old->visible) {
      dirty = rect_cover(dirty, desktop_calendar_bounds(geometry, previous));
    }
    if (calendar->visible) {
      dirty = rect_cover(dirty, desktop_calendar_bounds(geometry, next));
    }
  }
  if (old->visible && !calendar->visible) {
    *changes |= (uint32_t)DESKTOP_CALENDAR_CLOSE;
  }
  if (calendar->visible && next->calendar_pose.opacity == UINT8_MAX &&
      (toggled || month_changed || previous->calendar_pose.opacity != UINT8_MAX)) {
    *changes |= (uint32_t)DESKTOP_CALENDAR_MONTH;
  }
  if (calendar->visible && next->calendar_pose.opacity != 0 &&
      next->calendar_pose.opacity < UINT8_MAX &&
      (toggled || previous->calendar_pose.opacity == 0)) {
    *changes |= (uint32_t)DESKTOP_CALENDAR_FRAME;
  }
  return dirty;
}

static bool same_month(CivilMonth left, CivilMonth right) {
  return (left.year == right.year && left.month == right.month) != 0;
}

static bool same_minute(const DesktopCalendar* left, const DesktopCalendar* right) {
  return (left->available == right->available &&
          (!left->available ||
           (same_month(left->now.month, right->now.month) && left->now.day == right->now.day &&
            left->now.hour == right->now.hour && left->now.minute == right->now.minute))) != 0;
}

static FrameRect workspace_damage(const DesktopScene* previous,
                                  const DesktopScene* next,
                                  const DesktopGeometry* geometry) {
  FrameRect dirty = {0};
  if (previous->workspace != next->workspace) {
    dirty = rect_cover(geometry->workspaces[previous->workspace],
                       geometry->workspaces[next->workspace]);
  }
  unsigned int old_hot = desktop_workspace_at(geometry, previous->cursor_x, previous->cursor_y);
  unsigned int hot = desktop_workspace_at(geometry, next->cursor_x, next->cursor_y);
  if (old_hot != hot) {
    if (old_hot != DESKTOP_WORKSPACE_COUNT) {
      dirty = rect_cover(dirty, geometry->workspaces[old_hot]);
    }
    if (hot != DESKTOP_WORKSPACE_COUNT) {
      dirty = rect_cover(dirty, geometry->workspaces[hot]);
    }
  }
  return dirty;
}

static bool same_stack(const DesktopScene* previous, const DesktopScene* next) {
  if (previous->workspace != next->workspace || previous->window_count != next->window_count) {
    return false;
  }
  for (unsigned int i = 0; i < next->window_count; ++i) {
    if (previous->windows[i].serial != next->windows[i].serial ||
        previous->windows[i].minimized != next->windows[i].minimized) {
      return false;
    }
  }
  return true;
}

static FrameRect window_damage(const DesktopScene* previous,
                               const DesktopScene* next,
                               const DesktopGeometry* geometry,
                               uint32_t* out_changes) {
  FrameRect dirty = {0};
  uint32_t changes = 0;
  uint16_t scale = geometry->scale;
  bool motion_changed = (previous->reduced_motion != next->reduced_motion) != 0;
  if (motion_changed) {
    changes |= (uint32_t)(next->reduced_motion ? DESKTOP_MOTION_REDUCED : DESKTOP_MOTION_ANIMATED);
  }
  bool restacked = (!same_stack(previous, next)) != 0;
  if (restacked) {
    dirty = rect_cover(windows_ink(previous, scale), windows_ink(next, scale));
    if (previous->window_count != 0 || next->window_count != 0) {
      dirty = rect_cover(
          dirty,
          rect_cover(geometry->task_buttons[0], geometry->task_buttons[DESKTOP_PAGE_COUNT - 1]));
    }
  }
  if (previous->workspace == next->workspace) {
    for (unsigned int i = 0; i < DESKTOP_PAGE_COUNT; ++i) {
      DesktopPage page = (DesktopPage)i;
      dirty = rect_cover(dirty,
                         changed_window(desktop_scene_window(previous, page),
                                        desktop_scene_window(next, page),
                                        scale,
                                        motion_changed,
                                        &changes));
    }
    const uint32_t visibility = (uint32_t)DESKTOP_WINDOW_OPEN | (uint32_t)DESKTOP_WINDOW_CLOSE |
                                (uint32_t)DESKTOP_WINDOW_MINIMIZE |
                                (uint32_t)DESKTOP_WINDOW_RESTORE;
    if (restacked && (changes & visibility) == 0) {
      changes |= (uint32_t)DESKTOP_WINDOW_FOCUS;
    }
  }
  *out_changes |= changes;
  return dirty;
}

static FrameRect changed_window(const DesktopWindow* old,
                                const DesktopWindow* next,
                                uint16_t scale,
                                bool motion_changed,
                                uint32_t* changes) {
  if (old == NULL || next == NULL || old->serial != next->serial) {
    if (old != NULL) {
      *changes |= (uint32_t)DESKTOP_WINDOW_CLOSE;
    }
    if (next != NULL) {
      *changes |= (uint32_t)DESKTOP_WINDOW_OPEN;
      if (!next->minimized) {
        *changes |= motion_changes(false,
                                   (DesktopPose){0},
                                   next->pose,
                                   DESKTOP_WINDOW_FRAME,
                                   DESKTOP_WINDOW_SETTLED);
      }
    }
    return rect_cover(window_ink(old, scale), window_ink(next, scale));
  }
  if (old->minimized != next->minimized) {
    if (next->minimized) {
      *changes |= (uint32_t)DESKTOP_WINDOW_MINIMIZE;
      return window_ink(old, scale);
    }
    *changes |= (uint32_t)DESKTOP_WINDOW_RESTORE | motion_changes(false,
                                                                  (DesktopPose){0},
                                                                  next->pose,
                                                                  DESKTOP_WINDOW_FRAME,
                                                                  DESKTOP_WINDOW_SETTLED);
    return window_ink(next, scale);
  }
  if (next->minimized) {
    return (FrameRect){0};
  }

  if (old->placement != next->placement) {
    static const uint32_t k_placement_changes[] = {
        [DESKTOP_PLACEMENT_FLOATING] = (uint32_t)DESKTOP_WINDOW_FLOATING,
        [DESKTOP_PLACEMENT_MAXIMIZED] = (uint32_t)DESKTOP_WINDOW_MAXIMIZED,
        [DESKTOP_PLACEMENT_LEFT] = (uint32_t)DESKTOP_WINDOW_SNAPPED_LEFT,
        [DESKTOP_PLACEMENT_RIGHT] = (uint32_t)DESKTOP_WINDOW_SNAPPED_RIGHT,
        [DESKTOP_PLACEMENT_TILE] = 0U,
    };
    *changes |= k_placement_changes[next->placement];
    *changes |=
        motion_changes(true, old->pose, next->pose, DESKTOP_WINDOW_FRAME, DESKTOP_WINDOW_SETTLED);
    return rect_cover(window_ink(old, scale), window_ink(next, scale));
  }

  bool moved = (old->panel.x != next->panel.x || old->panel.y != next->panel.y) != 0;
  if (moved) {
    *changes |= (uint32_t)DESKTOP_WINDOW_MOVE;
  }
  bool resized =
      (old->panel.width != next->panel.width || old->panel.height != next->panel.height) != 0;
  if (resized) {
    *changes |= (uint32_t)DESKTOP_WINDOW_RESIZE;
  }
  if (moved || resized || pose_changed(old->pose, next->pose) || old->control != next->control ||
      (motion_changed && next->page == DESKTOP_PAGE_ACCESSIBILITY)) {
    *changes |=
        motion_changes(true, old->pose, next->pose, DESKTOP_WINDOW_FRAME, DESKTOP_WINDOW_SETTLED);
    return rect_cover(window_ink(old, scale), window_ink(next, scale));
  }
  return (FrameRect){0};
}

static uint32_t motion_changes(bool was_visible,
                               DesktopPose before,
                               DesktopPose after,
                               DesktopChange started,
                               DesktopChange settled) {
  if (after.opacity == UINT8_MAX && (!was_visible || before.opacity != UINT8_MAX)) {
    return (uint32_t)settled;
  }
  if (after.opacity != 0 && after.opacity < UINT8_MAX && (!was_visible || before.opacity == 0)) {
    return (uint32_t)started;
  }
  return 0;
}

// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/framebuffer.h"
#include "../graphics/desktop.h"
#include "../graphics/desktop_session.h"
#include "clock_service_startup.h"
#include "input_startup.h"
#include "lumira/boot.h"
#include "lumira/civil_time.h"
#include "lumira/clock.h"
#include "lumira/clock_service.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/framebuffer.h"
#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/input.h"
#include "lumira/irq_state.h"
#include "lumira/ps2.h"
#include "lumira/scheduler.h"
#include "lumira/session_clock.h"
#include "smp_startup.h"
#include "startup.h"

enum {
  DESKTOP_INPUT_BUDGET = 64
};

static const uint64_t k_frame_tick_ns = UINT64_C(10000000);
static DesktopSession* s_desktop;
static Framebuffer s_buffer;
static Framebuffer s_layer;
static uint64_t s_utc_seed;
static SessionClockView s_time = {.deadline_ns = SCHEDULER_NO_DEADLINE};
static KernelEvent* s_wake;
static bool s_logged_wait;

static bool allocate_surface(KernelHeap* heap, FrameLayout layout, Framebuffer* out_surface);
static void release_surface(KernelHeap* heap, Framebuffer* surface);
static void log_changes(uint32_t changes);
static void log_window_geometry(uint32_t changes);
static void log_overview(uint32_t changes);
static void log_motion(uint32_t changes);
static void log_launcher_search(uint32_t changes);
static void log_calendar(uint32_t changes);
static void log_clock(void);
static bool refresh_time(uint64_t now_ns);
static void create_wake_event(Scheduler* scheduler);
static bool wait_for_work(uint64_t deadline);
static void snapshot_processor(DesktopSystemInfo* system);
static bool present(uint64_t now_ns, bool time_changed);
static bool present_live(uint64_t now_ns, bool time_changed);
static void stop_desktop(KernelHeap* heap);
static bool desktop_step(void);
static bool drain_input(uint64_t now_ns, bool* out_empty);

void kernel_desktop_prepare(const BootInfo* info) {
  BootCpuTopology topology;
  if (!kernel_smp_copy_topology(&topology)) {
    static const char k_failure[] = "DESKTOP:FAIL:TOPOLOGY\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    return;
  }
  DesktopSystemInfo system = {.usable_bytes = info->usable_bytes,
                              .memory_ranges = info->memory_entries,
                              .logical_cpus = (unsigned int)topology.count};
  snapshot_processor(&system);
  KernelHeap* heap = kernel_heap_get();
  Scheduler* scheduler = kernel_scheduler_get();
  create_wake_event(scheduler);
  if (!kernel_input_start(scheduler, s_wake)) {
    stop_desktop(heap);
    return;
  }
  if (kernel_input_interrupt_driven()) {
    kernel_clock_service_watch(s_wake);
  }
  if (!allocate_surface(heap, kernel_framebuffer_target()->layout, &s_buffer)) {
    stop_desktop(heap);
    return;
  }
  uint16_t scale =
      desktop_pick_scale(&s_buffer.layout, info->framebuffer.monitor, info->desktop_scale);
  FrameLayout layer_layout;
  bool motion_available = (desktop_layer_layout(&s_buffer.layout, scale, &layer_layout) &&
                           allocate_surface(heap, layer_layout, &s_layer)) != 0;
  const FrameBgrImage* wallpaper = kernel_wallpaper_get();
  const Framebuffer* layer = motion_available ? &s_layer : NULL;
  uint64_t now_ns;
  s_utc_seed = info->utc_available ? info->utc_seconds : LUMIRA_CLOCK_SERVICE_NO_UTC;
  if (clock_now_ns(&now_ns) != CLOCK_OK ||
      !desktop_session_start(&s_buffer.layout,
                             scale,
                             wallpaper,
                             layer,
                             &system,
                             info->reduced_motion,
                             &s_desktop) ||
      !present(now_ns, refresh_time(now_ns))) {
    static const char k_failure[] = "DESKTOP:FAIL:INIT\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    stop_desktop(heap);
    return;
  }
  if (wallpaper != NULL) {
    static const char k_wallpaper[] = "DESKTOP:WALLPAPER:READY\r\n";
    diag_write(k_wallpaper, sizeof k_wallpaper - 1);
  }
  if (info->reduced_motion || !motion_available) {
    log_motion(DESKTOP_MOTION_REDUCED);
  }
  static const char k_monitor_width[] = "DESKTOP:MONITOR:WIDTH_MM=";
  static const char k_monitor_height[] = "DESKTOP:MONITOR:HEIGHT_MM=";
  diag_value(k_monitor_width, sizeof k_monitor_width - 1, info->framebuffer.monitor.width_mm);
  diag_value(k_monitor_height, sizeof k_monitor_height - 1, info->framebuffer.monitor.height_mm);
  static const char k_scale[] = "DESKTOP:SCALE=";
  diag_value(k_scale, sizeof k_scale - 1, scale);
  static const char k_ready[] = "DESKTOP:READY\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
}

static void create_wake_event(Scheduler* scheduler) {
  SchedulerStatus status = scheduler_event_create_shared(scheduler, &s_wake);
  switch (status) {
    case SCHEDULER_OK:
      return;
    case SCHEDULER_OUT_OF_MEMORY:
    case SCHEDULER_NO_VIRTUAL_SPACE:
    case SCHEDULER_LIMIT: {
      static const char k_unavailable[] = "DESKTOP:WAKE:UNAVAILABLE=";
      diag_value(k_unavailable, sizeof k_unavailable - 1, (uint64_t)status);
      return;
    }
    default:
      hal_halt();
  }
}

static void snapshot_processor(DesktopSystemInfo* system) {
  char raw[CPU_BRAND_BYTES];
  if (!cpu_brand(raw)) {
    return;
  }
  size_t read = 0;
  while (raw[read] == ' ') {
    ++read;
  }
  size_t used = 0;
  while (raw[read] != '\0') {
    unsigned char byte = (unsigned char)raw[read++];
    system->processor[used++] = byte >= 0x20 && byte <= 0x7e ? (char)byte : '?';
  }
  while (used != 0 && system->processor[used - 1] == ' ') {
    --used;
  }
  system->processor[used] = '\0';
  if (used != 0) {
    static const char k_prefix[] = "DESKTOP:SYSTEM:CPU_BRAND=";
    diag_write(k_prefix, sizeof k_prefix - 1);
    diag_write(system->processor, used);
    diag_write("\r\n", 2);
  }
}

void kernel_desktop_run(void) {
  while (s_desktop != NULL && desktop_step()) {
  }
  stop_desktop(kernel_heap_get());
  hal_halt();
}

static bool desktop_step(void) {
  kernel_clock_service_collect();
  uint64_t now_ns;
  if (clock_now_ns(&now_ns) != CLOCK_OK) {
    static const char k_clock[] = "DESKTOP:FAIL:CLOCK\r\n";
    diag_write(k_clock, sizeof k_clock - 1);
    return false;
  }
  bool time_changed = refresh_time(now_ns);
  bool empty;
  bool changed = drain_input(now_ns, &empty);
  if ((changed || time_changed || desktop_session_animating(s_desktop)) &&
      !present_live(now_ns, time_changed)) {
    static const char k_failure[] = "DESKTOP:FAIL:PRESENT\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    return false;
  }
  if (!empty) {
    return true;
  }
  uint64_t deadline = s_time.deadline_ns;
  if (desktop_session_animating(s_desktop) && now_ns < SCHEDULER_NO_DEADLINE - k_frame_tick_ns &&
      now_ns + k_frame_tick_ns < deadline) {
    deadline = now_ns + k_frame_tick_ns;
  }
  return wait_for_work(deadline);
}

static bool wait_for_work(uint64_t deadline) {
  if (!kernel_input_interrupt_driven()) {
    cpu_irq_idle_once();
    return true;
  }
  if (!s_logged_wait) {
    static const char k_wait[] = "DESKTOP:WAIT\r\n";
    diag_write(k_wait, sizeof k_wait - 1);
    s_logged_wait = true;
  }
  SchedulerStatus status = scheduler_wait_until(kernel_scheduler_get(), s_wake, deadline);
  if (status == SCHEDULER_OK || status == SCHEDULER_TIMED_OUT) {
    return true;
  }
  static const char k_failure[] = "DESKTOP:FAIL:WAIT=";
  diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
  return false;
}

static bool drain_input(uint64_t now_ns, bool* out_empty) {
  bool changed = false;
  *out_empty = false;
  for (unsigned int i = 0; i < DESKTOP_INPUT_BUDGET; ++i) {
    InputEvent event;
    Ps2ReadResult result = kernel_input_read(&event);
    if (result == PS2_EMPTY) {
      *out_empty = true;
      break;
    }
    if (result == PS2_EVENT) {
      desktop_session_consume(s_desktop, &event, now_ns);
      changed = true;
    }
  }
  return changed;
}

static bool allocate_surface(KernelHeap* heap, FrameLayout layout, Framebuffer* out_surface) {
  size_t bytes;
  if (!framebuffer_footprint(&layout, &bytes)) {
    return false;
  }
  void* pixels;
  HeapStatus status = heap_allocate(heap, bytes, &pixels);
  if (status != HEAP_OK) {
    static const char k_unavailable[] = "DESKTOP:SURFACE:UNAVAILABLE=";
    diag_value(k_unavailable, sizeof k_unavailable - 1, (uint64_t)status);
    return false;
  }
  *out_surface = (Framebuffer){pixels, bytes, layout};
  return true;
}

static bool present(uint64_t now_ns, bool time_changed) {
  uint32_t changes;
  if (!desktop_session_present(s_desktop,
                               &s_buffer,
                               kernel_framebuffer_target(),
                               now_ns,
                               &changes)) {
    return false;
  }
  x64_framebuffer_flush();
  log_changes(changes);
  log_window_geometry(changes);
  log_motion(changes);
  log_launcher_search(changes);
  log_overview(changes);
  if (time_changed) {
    log_clock();
  }
  log_calendar(changes);
  return true;
}

static bool refresh_time(uint64_t now_ns) {
  // Both publishers and readers run on the BSP with IF=0. The renderer uses
  // the copied value after enabling IRQs. A newer sample leaves a wake pending.
  SessionClockView next = session_clock_resolve(kernel_clock_service_sample(), s_utc_seed, now_ns);
  bool changed = (next.source != s_time.source || next.unix_minute != s_time.unix_minute) != 0;
  s_time = next;
  if (changed) {
    desktop_session_set_time(s_desktop,
                             next.source == SESSION_CLOCK_UNAVAILABLE ? NULL : &next.utc);
  }
  return changed;
}

static void log_clock(void) {
  if (s_time.source == SESSION_CLOCK_UNAVAILABLE) {
    static const char k_unavailable[] = "DESKTOP:CLOCK:UNAVAILABLE\r\n";
    diag_write(k_unavailable, sizeof k_unavailable - 1);
    return;
  }
  if (s_time.source == SESSION_CLOCK_NATIVE) {
    static const char k_native[] = "DESKTOP:CLOCK:NATIVE=";
    diag_value(k_native, sizeof k_native - 1, s_time.unix_minute);
  } else {
    static const char k_kernel[] = "DESKTOP:CLOCK:FALLBACK=";
    diag_value(k_kernel, sizeof k_kernel - 1, s_time.unix_minute);
  }
  static const char k_minute[] = "DESKTOP:CLOCK:MINUTE=";
  diag_value(k_minute, sizeof k_minute - 1, s_time.unix_minute);
}

static void log_calendar(uint32_t changes) {
  if ((changes & (uint32_t)DESKTOP_CALENDAR_FRAME) != 0) {
    static const char k_frame[] = "DESKTOP:CALENDAR:FRAME\r\n";
    diag_write(k_frame, sizeof k_frame - 1);
  }
  if ((changes & (uint32_t)DESKTOP_CALENDAR_CLOSE) != 0) {
    static const char k_close[] = "DESKTOP:CALENDAR:CLOSE\r\n";
    diag_write(k_close, sizeof k_close - 1);
  }
  CivilMonth month;
  if ((changes & (uint32_t)DESKTOP_CALENDAR_MONTH) != 0 &&
      desktop_session_calendar_month(s_desktop, &month)) {
    static const char k_month[] = "DESKTOP:CALENDAR:MONTH=";
    diag_value(k_month, sizeof k_month - 1, ((uint64_t)month.year * 100U) + month.month);
  }
}

static bool present_live(uint64_t now_ns, bool time_changed) {
  // Input IRQs update their own queue while this thread owns the renderer.
  CpuIrqState irq = cpu_irq_save();
  cpu_irq_enable();
  bool rendered = present(now_ns, time_changed);
  cpu_irq_restore(irq);
  return rendered;
}

static void stop_desktop(KernelHeap* heap) {
  kernel_input_stop();
  kernel_clock_service_watch(NULL);
  if (s_wake != NULL) {
    if (scheduler_event_destroy(kernel_scheduler_get(), s_wake) != SCHEDULER_OK) {
      hal_halt();
    }
    s_wake = NULL;
  }
  release_surface(heap, &s_layer);
  release_surface(heap, &s_buffer);
  s_desktop = NULL;
}

static void release_surface(KernelHeap* heap, Framebuffer* surface) {
  if (surface->pixels == NULL) {
    return;
  }
  void* pixels = (void*)(uintptr_t)surface->pixels;
  HeapStatus status = heap_free(heap, pixels);
  if (status != HEAP_OK) {
    static const char k_failure[] = "DESKTOP:SURFACE:FAIL=";
    diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
  }
  *surface = (Framebuffer){0};
}

static void log_changes(uint32_t changes) {
  const uint32_t window_state =
      (uint32_t)DESKTOP_WINDOW_OPEN | (uint32_t)DESKTOP_WINDOW_CLOSE |
      (uint32_t)DESKTOP_WINDOW_FOCUS | (uint32_t)DESKTOP_WORKSPACE_SWITCH |
      (uint32_t)DESKTOP_WINDOW_MINIMIZE | (uint32_t)DESKTOP_WINDOW_RESTORE;
  if ((changes & window_state) != 0) {
    static const char k_count[] = "DESKTOP:WINDOW:COUNT=";
    diag_value(k_count, sizeof k_count - 1, desktop_session_window_count(s_desktop));
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_FOCUS) != 0) {
    static const char k_focus[] = "DESKTOP:WINDOW:FOCUS\r\n";
    diag_write(k_focus, sizeof k_focus - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_MINIMIZE) != 0) {
    static const char k_window[] = "DESKTOP:WINDOW:MINIMIZE\r\n";
    diag_write(k_window, sizeof k_window - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_RESTORE) != 0) {
    static const char k_window[] = "DESKTOP:WINDOW:RESTORE\r\n";
    diag_write(k_window, sizeof k_window - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WORKSPACE_SWITCH) != 0) {
    static const char k_workspace[] = "DESKTOP:WORKSPACE:ACTIVE=";
    diag_value(k_workspace, sizeof k_workspace - 1, desktop_session_workspace(s_desktop));
  }
  if ((changes & (uint32_t)DESKTOP_TILING_ENABLED) != 0) {
    static const char k_tiling[] = "DESKTOP:TILING:ON\r\n";
    diag_write(k_tiling, sizeof k_tiling - 1);
  }
  if ((changes & (uint32_t)DESKTOP_TILING_DISABLED) != 0) {
    static const char k_floating[] = "DESKTOP:TILING:OFF\r\n";
    diag_write(k_floating, sizeof k_floating - 1);
  }
  if ((changes & (uint32_t)DESKTOP_LAUNCHER_OPEN) != 0) {
    static const char k_launcher[] = "DESKTOP:LAUNCHER:OPEN\r\n";
    diag_write(k_launcher, sizeof k_launcher - 1);
  }
  if ((changes & (uint32_t)DESKTOP_LAUNCHER_CLOSE) != 0) {
    static const char k_launcher[] = "DESKTOP:LAUNCHER:CLOSE\r\n";
    diag_write(k_launcher, sizeof k_launcher - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_OPEN) != 0) {
    static const char k_window[] = "DESKTOP:WINDOW:OPEN\r\n";
    diag_write(k_window, sizeof k_window - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_CLOSE) != 0) {
    static const char k_window[] = "DESKTOP:WINDOW:CLOSE\r\n";
    diag_write(k_window, sizeof k_window - 1);
  }
}

static void log_window_geometry(uint32_t changes) {
  if ((changes & (uint32_t)DESKTOP_SNAP_GUIDE) != 0) {
    static const char k_preview[] = "DESKTOP:SNAP:PREVIEW\r\n";
    diag_write(k_preview, sizeof k_preview - 1);
  }
  if ((changes & (uint32_t)DESKTOP_SNAP_GUIDE_HIDDEN) != 0) {
    static const char k_hidden[] = "DESKTOP:SNAP:HIDDEN\r\n";
    diag_write(k_hidden, sizeof k_hidden - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_SNAPPED_LEFT) != 0) {
    static const char k_left[] = "DESKTOP:SNAP:LEFT\r\n";
    diag_write(k_left, sizeof k_left - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_SNAPPED_RIGHT) != 0) {
    static const char k_right[] = "DESKTOP:SNAP:RIGHT\r\n";
    diag_write(k_right, sizeof k_right - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_MAXIMIZED) != 0) {
    static const char k_maximized[] = "DESKTOP:WINDOW:MAXIMIZED\r\n";
    diag_write(k_maximized, sizeof k_maximized - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_FLOATING) != 0) {
    static const char k_floating[] = "DESKTOP:WINDOW:FLOATING\r\n";
    diag_write(k_floating, sizeof k_floating - 1);
  }
  const uint32_t geometry = (uint32_t)DESKTOP_WINDOW_MOVE | (uint32_t)DESKTOP_WINDOW_RESIZE;
  FrameRect panel;
  if ((changes & geometry) == 0 || !desktop_session_window(s_desktop, &panel)) {
    return;
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_MOVE) != 0) {
    static const char k_window[] = "DESKTOP:WINDOW:MOVE\r\n";
    static const char k_position[] = "DESKTOP:WINDOW:POSITION=";
    diag_write(k_window, sizeof k_window - 1);
    diag_value(k_position, sizeof k_position - 1, ((uint64_t)panel.x << 32U) | panel.y);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_RESIZE) != 0) {
    static const char k_size[] = "DESKTOP:WINDOW:SIZE=";
    diag_value(k_size, sizeof k_size - 1, ((uint64_t)panel.width << 32U) | panel.height);
  }
}

static void log_overview(uint32_t changes) {
  if ((changes & (uint32_t)DESKTOP_OVERVIEW_CLOSE) != 0) {
    static const char k_close[] = "DESKTOP:OVERVIEW:CLOSE\r\n";
    diag_write(k_close, sizeof k_close - 1);
  }
  DesktopOverviewInfo info;
  const uint32_t visible = (uint32_t)DESKTOP_OVERVIEW_OPEN | (uint32_t)DESKTOP_OVERVIEW_SELECT;
  if ((changes & visible) == 0 || !desktop_session_overview_info(s_desktop, &info)) {
    return;
  }
  if ((changes & (uint32_t)DESKTOP_OVERVIEW_OPEN) != 0) {
    static const char k_open[] = "DESKTOP:OVERVIEW:OPEN\r\n";
    static const char k_tasks[] = "DESKTOP:OVERVIEW:TASKS=";
    diag_write(k_open, sizeof k_open - 1);
    diag_value(k_tasks, sizeof k_tasks - 1, info.tasks);
  }
  static const char k_selected[] = "DESKTOP:OVERVIEW:SELECTED=";
  diag_value(k_selected, sizeof k_selected - 1, info.selected_slot);
}

static void log_launcher_search(uint32_t changes) {
  DesktopLauncherInfo info;
  if ((changes & (uint32_t)DESKTOP_LAUNCHER_SEARCH) != 0 &&
      desktop_session_launcher_info(s_desktop, &info)) {
    static const char k_query[] = "DESKTOP:LAUNCHER:QUERY_BYTES=";
    static const char k_matches[] = "DESKTOP:LAUNCHER:MATCHES=";
    diag_value(k_query, sizeof k_query - 1, info.query_bytes);
    diag_value(k_matches, sizeof k_matches - 1, info.matches);
  }
}

static void log_motion(uint32_t changes) {
  if ((changes & (uint32_t)DESKTOP_MOTION_REDUCED) != 0) {
    static const char k_reduced[] = "DESKTOP:MOTION:REDUCED\r\n";
    diag_write(k_reduced, sizeof k_reduced - 1);
  }
  if ((changes & (uint32_t)DESKTOP_MOTION_ANIMATED) != 0) {
    static const char k_animated[] = "DESKTOP:MOTION:ANIMATED\r\n";
    diag_write(k_animated, sizeof k_animated - 1);
  }
  if ((changes & (uint32_t)DESKTOP_LAUNCHER_FRAME) != 0) {
    static const char k_frame[] = "DESKTOP:LAUNCHER:FRAME\r\n";
    diag_write(k_frame, sizeof k_frame - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_FRAME) != 0) {
    static const char k_frame[] = "DESKTOP:WINDOW:FRAME\r\n";
    diag_write(k_frame, sizeof k_frame - 1);
  }
  if ((changes & (uint32_t)DESKTOP_LAUNCHER_SETTLED) != 0) {
    static const char k_settled[] = "DESKTOP:LAUNCHER:SETTLED\r\n";
    diag_write(k_settled, sizeof k_settled - 1);
  }
  if ((changes & (uint32_t)DESKTOP_WINDOW_SETTLED) != 0) {
    static const char k_settled[] = "DESKTOP:WINDOW:SETTLED\r\n";
    diag_write(k_settled, sizeof k_settled - 1);
  }
}

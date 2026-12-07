// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../kernel/graphics/desktop.h"
#include "../kernel/graphics/desktop_launcher.h"
#include "../kernel/graphics/desktop_motion.h"
#include "../kernel/graphics/desktop_overview.h"
#include "../kernel/graphics/desktop_session.h"
#include "../kernel/graphics/keyboard_es.h"
#include "../kernel/hal/x86_64/ps2_decode.h"
#include "lumira/civil_time.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "lumira/input.h"

enum {
  TEST_WIDTH = 640,
  TEST_HEIGHT = 360,
  TEST_BPP = 32,
  TEST_PITCH = TEST_WIDTH * (TEST_BPP / 8),
  TEST_BYTES = TEST_PITCH * TEST_HEIGHT,
};

static int s_failures;
static uint8_t s_target[TEST_BYTES];
static uint8_t s_buffer[TEST_BYTES];
static uint8_t s_layer[TEST_BYTES];
static uint64_t s_now_ns;

static void check(bool condition, const char* test);
static void test_keyboard(void);
static void test_launcher_search(void);
static void
test_search_session(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_system_panel(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_calendar(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void test_pointer(void);
static void test_session(void);
static void test_curves(void);
static void test_scale_geometry(void);
static void test_tile_layout(void);
static void test_overview_geometry(void);
static void
test_launcher_motion(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void test_motion_preference(DesktopSession* session,
                                   const Framebuffer* buffer,
                                   const Framebuffer* target);
static void key(DesktopSession* session, InputKey code, bool pressed);
static void tap(DesktopSession* session, InputKey code);
static void
test_workspaces(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void test_multiple_windows(DesktopSession* session,
                                  const Framebuffer* buffer,
                                  const Framebuffer* target);
static void
test_window_focus(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void test_overlapping_openings(DesktopSession* session,
                                      const Framebuffer* buffer,
                                      const Framebuffer* target);
static void test_minimize_restore(DesktopSession* session,
                                  const Framebuffer* buffer,
                                  const Framebuffer* target);
static void
test_minimized_stack(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_empty_overview(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_overview(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_resize(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_maximize(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void test_maximized_gestures(DesktopSession* session,
                                    const Framebuffer* buffer,
                                    const Framebuffer* target);
static void
test_largest_window(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_snap(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_tiling_session(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void
test_overview_hover(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target);
static void click_at(DesktopSession* session, int16_t x, int16_t y);
static void workspace_shortcut(DesktopSession* session, InputKey alt, InputKey digit);
static void start(DesktopSession* session);
static void pointer(DesktopSession* session, int16_t dx, int16_t dy, bool left);
static uint32_t scanout_pixel(uint32_t x, uint32_t y);

int main(void) {
  test_keyboard();
  test_launcher_search();
  test_pointer();
  test_curves();
  test_scale_geometry();
  test_tile_layout();
  test_overview_geometry();
  test_session();
  printf("desktop: %s (PS/2, Bézier, DPI, grouped fades, damage, drag bounds, motion preferences, "
         "launcher search, workspaces, minimization, overview, resizing, snap and tiling)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void test_keyboard(void) {
  Ps2Decoder decoder = {0};
  InputEvent event = {.kind = INPUT_RESET};
  static const uint8_t k_pause[] = {0xe1, 0x14, 0x77, 0xe1, 0xf0, 0x14, 0xf0, 0x77};
  for (size_t i = 0; i < sizeof k_pause; ++i) {
    check((!ps2_decode_byte(&decoder, false, k_pause[i], &event) && event.kind == INPUT_RESET) != 0,
          "Pause does not leak a Control event");
  }
  check((!ps2_decode_byte(&decoder, false, 0xe0, &event)) != 0, "extended prefix");
  check((!ps2_decode_byte(&decoder, true, 0x08, &event)) != 0, "interleaved mouse header");
  check((!ps2_decode_byte(&decoder, false, 0xf0, &event)) != 0, "break prefix");
  check((ps2_decode_byte(&decoder, false, 0x14, &event) && event.kind == INPUT_KEY &&
         event.key.code == INPUT_KEY_CONTROL_RIGHT && !event.key.pressed) != 0,
        "right Control release survives an interleaved packet");
  check((ps2_decode_byte(&decoder, false, 0x29, &event) && event.kind == INPUT_KEY &&
         event.key.code == INPUT_KEY_SPACE && event.key.pressed) != 0,
        "a make byte after a break is pressed");
  check((ps2_decode_byte(&decoder, false, 0x0d, &event) && event.kind == INPUT_KEY &&
         event.key.code == INPUT_KEY_TAB && event.key.pressed) != 0,
        "Tab make");
  check((!ps2_decode_byte(&decoder, false, 0xf0, &event)) != 0, "Tab break prefix");
  check((ps2_decode_byte(&decoder, false, 0x0d, &event) && event.kind == INPUT_KEY &&
         event.key.code == INPUT_KEY_TAB && !event.key.pressed) != 0,
        "Tab break");
  check((ps2_decode_byte(&decoder, false, 0x52, &event) &&
         event.key.code == INPUT_KEY_DEAD_ACCENT && event.key.pressed) != 0,
        "acute key position");
  check((!ps2_decode_byte(&decoder, false, 0xe0, &event)) != 0, "arrow extended prefix");
  check((ps2_decode_byte(&decoder, false, 0x75, &event) && event.key.code == INPUT_KEY_UP &&
         event.key.pressed) != 0,
        "extended Up event");
  check((ps2_decode_byte(&decoder, false, 0x11, &event) && event.key.code == INPUT_KEY_ALT_LEFT &&
         event.key.pressed) != 0,
        "left Alt make");
  check((!ps2_decode_byte(&decoder, false, 0xe0, &event) &&
         !ps2_decode_byte(&decoder, false, 0xf0, &event) &&
         ps2_decode_byte(&decoder, false, 0x11, &event) && event.key.code == INPUT_KEY_ALT_RIGHT &&
         !event.key.pressed) != 0,
        "right Alt extended release");
}

static void test_launcher_search(void) {
  DesktopLauncher launch = {0};
  desktop_launcher_reset(&launch);
  check(launch.count == 3, "list the three implemented panels");
  desktop_launcher_move(&launch, true);
  check(launch.matches[launch.selected] == DESKTOP_PAGE_SYSTEM, "previous wraps to system info");
  desktop_launcher_move(&launch, false);
  check(launch.matches[launch.selected] == DESKTOP_PAGE_DISPLAY, "next wraps to display");

  uint32_t pending = 0;
  KeyboardEsText text = keyboard_es_text(INPUT_KEY_DEAD_ACCENT, false, false, &pending);
  check((text.count == 0 && pending != 0) != 0, "acute waits for its letter");
  text = keyboard_es_text(INPUT_KEY_O, false, true, &pending);
  check((text.count == 1 && text.scalars[0] == 0xd3U && pending == 0) != 0,
        "Caps Lock composes capital Ó");
  text = keyboard_es_text(INPUT_KEY_N_TILDE, true, false, &pending);
  check((text.count == 1 && text.scalars[0] == 0xd1U) != 0, "Shift Ñ");
  text = keyboard_es_text(INPUT_KEY_DEAD_ACCENT, true, false, &pending);
  check(text.count == 0, "diaeresis waits for its letter");
  text = keyboard_es_text(INPUT_KEY_U, false, false, &pending);
  check((text.count == 1 && text.scalars[0] == 0xfcU) != 0, "diaeresis composes ü");

  static const uint32_t k_query[] = {' ', 'T', 'A', 'M', 'A', 0xf1, 'O', ' '};
  for (size_t i = 0; i < sizeof k_query / sizeof *k_query; ++i) {
    desktop_launcher_insert(&launch, &k_query[i], 1);
  }
  check((launch.count == 1 && launch.matches[0] == DESKTOP_PAGE_DISPLAY && launch.used == 9) != 0,
        "trim spaces and match the Spanish description");
  desktop_launcher_erase(&launch);
  desktop_launcher_erase(&launch);
  desktop_launcher_erase(&launch);
  check((launch.used == 5 && launch.query[5] == '\0') != 0, "erase ñ as one UTF-8 character");

  desktop_launcher_reset(&launch);
  uint32_t x = 'x';
  for (size_t i = 0; i < DESKTOP_QUERY_BYTES - 1; ++i) {
    desktop_launcher_insert(&launch, &x, 1);
  }
  uint64_t previous = launch.revision;
  static const uint32_t k_overflow[] = {0xb4, 'x'};
  desktop_launcher_insert(&launch, k_overflow, 2);
  check((launch.used == DESKTOP_QUERY_BYTES - 1 && launch.revision == previous) != 0,
        "an overlong composition is rejected atomically");
  desktop_launcher_insert(&launch, &x, 1);
  desktop_launcher_insert(&launch, &x, 1);
  check((launch.used == DESKTOP_QUERY_BYTES && launch.query[DESKTOP_QUERY_BYTES] == '\0' &&
         launch.count == 0) != 0,
        "bounded query and no invented matches");
}

static void test_pointer(void) {
  Ps2Decoder decoder = {0};
  InputEvent event = {.kind = INPUT_RESET};
  check((!ps2_decode_byte(&decoder, true, 0, &event)) != 0, "discard a misaligned byte");
  check((!ps2_decode_byte(&decoder, true, 0x39, &event)) != 0, "valid signed header");
  check((!ps2_decode_byte(&decoder, true, 0, &event)) != 0, "partial packet");
  check(event.kind == INPUT_RESET, "partial packet leaves output unchanged");
  check((ps2_decode_byte(&decoder, true, 1, &event) && event.kind == INPUT_POINTER &&
         event.pointer.dx == -256 && event.pointer.dy == 255 && event.pointer.left) != 0,
        "signed nine-bit displacement");
  check((!ps2_decode_byte(&decoder, true, 0xc8, &event)) != 0, "overflow header");
  check((!ps2_decode_byte(&decoder, true, 1, &event)) != 0, "partial overflowing packet");
  check((ps2_decode_byte(&decoder, true, 1, &event) && event.kind == INPUT_POINTER &&
         event.pointer.dx == 0 && event.pointer.dy == 0 && !event.pointer.left) != 0,
        "overflow does not swallow button release");
}

static void test_scale_geometry(void) {
  FrameLayout mode = {1600, 900, 6400, 32, {8, 16}, {8, 8}, {8, 0}};
  DisplaySize monitor = {300, 170};
  DisplaySize absent = {0};
  check(desktop_pick_scale(&mode, monitor, DISPLAY_SCALE_AUTO) == 150, "estimate DPI on both axes");
  check(desktop_pick_scale(&mode, absent, DISPLAY_SCALE_AUTO) == 100, "missing EDID falls back");
  check(desktop_pick_scale(&mode, monitor, 175) == 175, "override automatic scale");
  DesktopGeometry geometry = {0};
  check((desktop_geometry(&mode, 150, &geometry) && geometry.work.y == 65 &&
         geometry.start.x == 24 && geometry.start.width == 126 && geometry.initial_panel.y == 279 &&
         geometry.initial_panel.width == 960 && geometry.initial_panel.height == 324 &&
         geometry.system_panel.x == 215 && geometry.system_panel.y == 80 &&
         geometry.system_panel.width == 1170 && geometry.system_panel.height == 722 &&
         geometry.maximized_panel.x == 14 && geometry.maximized_panel.y == 79 &&
         geometry.maximized_panel.width == 1572 && geometry.maximized_panel.height == 724) != 0,
        "scaled content and hit layout");
  FrameRect left = desktop_placement_rect(&geometry, DESKTOP_PLACEMENT_LEFT);
  FrameRect right = desktop_placement_rect(&geometry, DESKTOP_PLACEMENT_RIGHT);
  check((left.x == 14 && right.x == 806 && left.y == 79 && right.y == 79 && left.width == 780 &&
         right.width == 780 && left.height == 724 && right.height == 724) != 0,
        "scaled snap halves preserve both gaps and share the preview bounds");
  check((desktop_workspace_at(&geometry, 198, 12) == 0 &&
         desktop_workspace_at(&geometry, 260, 50) == 1 &&
         desktop_workspace_at(&geometry, 321, 23) == 2 &&
         desktop_workspace_at(&geometry, 256, 12) == DESKTOP_WORKSPACE_COUNT &&
         desktop_workspace_at(&geometry, 199, 51) == DESKTOP_WORKSPACE_COUNT) != 0,
        "scaled workspace hit bounds exclude gaps");
  FrameLayout layer = {0};
  check((desktop_layer_layout(&mode, 150, &layer) && layer.width == 1600 && layer.height == 752 &&
         layer.pitch == 6400) != 0,
        "scaled animation layer covers the work area");
  mode.width = 1024;
  mode.height = 768;
  check(desktop_pick_scale(&mode, monitor, 200) == 150, "fit scale to viewport");
  check((!desktop_geometry(&mode, 200, &geometry) && geometry.scale == 150) != 0,
        "reject overflowing geometry without changing it");
}

static void test_tile_layout(void) {
  FrameLayout layout = {.width = 1601, .height = 900};
  DesktopGeometry geometry;
  const DesktopPage pages[] = {DESKTOP_PAGE_SYSTEM,
                               DESKTOP_PAGE_DISPLAY,
                               DESKTOP_PAGE_ACCESSIBILITY};
  FrameRect tiles[DESKTOP_PAGE_COUNT];
  check((desktop_geometry(&layout, 100, &geometry) &&
         desktop_tile_layout(&geometry, pages, DESKTOP_PAGE_COUNT, tiles) && tiles[0].x == 9 &&
         tiles[0].width == 787 && tiles[0].height == 388 && tiles[1].x == 804 &&
         tiles[1].width == 788 && tiles[2].x == 9 && tiles[2].y == 448) != 0,
        "three tiles with odd width preserve the gap and allocate the last pixel");

  layout.width = 1024;
  layout.height = 768;
  check((desktop_geometry(&layout, 100, &geometry) &&
         desktop_tile_layout(&geometry, pages, DESKTOP_PAGE_COUNT, tiles) && tiles[0].x == 9 &&
         tiles[0].y == 382 && tiles[0].width == 1006 && tiles[1].x == 9 && tiles[1].y == 52 &&
         tiles[2].x == 516 && tiles[2].y == 52) != 0,
        "system information spans the lower row when a half is too narrow");
  check((desktop_tile_layout(&geometry, pages, 2, tiles) && tiles[0].width == 1006 &&
         tiles[0].y == 52 && tiles[1].width == 1006 && tiles[1].y == 382) != 0,
        "two windows can use rows when the halves do not meet the minimum");

  layout.width = TEST_WIDTH;
  layout.height = TEST_HEIGHT;
  check((desktop_geometry(&layout, 100, &geometry) &&
         !desktop_tile_layout(&geometry, pages, 2, tiles) && tiles[0].width == 1006) != 0,
        "a narrow layout reports that two tiles cannot fit and preserves the output");
}

static void test_overview_geometry(void) {
  DesktopOverview full = {.visible = true};
  for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
    full.tasks[i].serial = i + 1U;
  }
  for (unsigned int percent = DISPLAY_SCALE_DEFAULT; percent <= DISPLAY_SCALE_MAX;
       percent += DISPLAY_SCALE_STEP) {
    uint16_t scale = (uint16_t)percent;
    uint32_t width = display_pixels(scale, TEST_WIDTH);
    uint32_t height = display_pixels(scale, TEST_HEIGHT);
    FrameLayout mode = {width, height, width * 4U, 32, {8, 16}, {8, 8}, {8, 0}};
    DesktopGeometry layout = {0};
    if (!desktop_geometry(&mode, scale, &layout)) {
      check(false, "overview fits minimum scaled desktop");
      continue;
    }
    const DesktopOverviewGeometry* overview = &layout.overview;
    check((overview->task_button.x + overview->task_button.width <= layout.calendar.task_clock.x &&
           desktop_overview_footer(overview, &full) < layout.work.y + layout.work.height) != 0,
          "all nine tasks, footer and controls fit without overlap");
    for (unsigned int i = 0; i < DESKTOP_OVERVIEW_SLOTS; ++i) {
      FrameRect card = desktop_overview_card(overview, i);
      check(desktop_overview_at(overview, &full, card.x, card.y) == i,
            "each scaled card retains its own hit target");
    }
  }
}

static void test_curves(void) {
  DesktopPose launcher = desktop_motion_sample(DESKTOP_MOTION_LAUNCHER, 20000000, 100);
  DesktopPose window = desktop_motion_sample(DESKTOP_MOTION_WINDOW, 20000000, 100);
  DesktopPose large = desktop_motion_sample(DESKTOP_MOTION_LAUNCHER, 0, 150);
  check((large.opacity == 0 && large.down == 12) != 0, "scale opening displacement");
  check((launcher.opacity == 123 && launcher.down == 4 && launcher.scale == 10000) != 0,
        "launcher easing at 20 ms");
  check((window.opacity == 119 && window.down == 4 && window.scale == 9957) != 0,
        "window easing at 20 ms");
  launcher = desktop_motion_sample(DESKTOP_MOTION_LAUNCHER, 160000000, 100);
  window = desktop_motion_sample(DESKTOP_MOTION_WINDOW, 169999999, 100);
  check((launcher.opacity == 255 && window.opacity < 255) != 0, "independent finish times");
  window = desktop_motion_sample(DESKTOP_MOTION_WINDOW, 170000000, 100);
  check((window.opacity == 255 && window.down == 0 && window.scale == 10000) != 0,
        "window at 170 ms");
}

static void test_session(void) {
  FrameLayout layout = {TEST_WIDTH, TEST_HEIGHT, TEST_PITCH, TEST_BPP, {8, 16}, {8, 8}, {8, 0}};
  Framebuffer target = {s_target, sizeof s_target, layout};
  Framebuffer buffer = {s_buffer, sizeof s_buffer, layout};
  FrameLayout staging;
  if (!desktop_layer_layout(&layout, 100, &staging)) {
    check(false, "size the work-area staging surface");
    return;
  }
  Framebuffer layer = {s_layer, sizeof s_layer, staging};
  DesktopSession* session = NULL;
  const DesktopSystemInfo system = {.usable_bytes = UINT64_C(535822336),
                                    .memory_ranges = 34,
                                    .logical_cpus = 4,
                                    .processor = "QEMU Test CPU"};
  if (!desktop_session_start(&layout, 100, NULL, &layer, &system, false, &session)) {
    check(false, "start a session");
    return;
  }
  uint32_t changes = UINT32_MAX;
  check((desktop_session_present(session, &buffer, &target, s_now_ns, &changes) && changes == 0) !=
            0,
        "initial clean desktop");
  test_empty_overview(session, &buffer, &target);
  test_launcher_motion(session, &buffer, &target);
  key(session, INPUT_KEY_SPACE, false);
  key(session, INPUT_KEY_SPACE, true);
  key(session, INPUT_KEY_ENTER, true);
  uint32_t empty = scanout_pixel(128, 66);
  s_now_ns += 20000000;
  changes = UINT32_MAX;
  check((!desktop_session_present(session, &target, &target, s_now_ns, &changes) &&
         changes == UINT32_MAX && scanout_pixel(128, 66) == empty) != 0,
        "failed presentation preserves the visible scene");
  check((desktop_session_present(session, &buffer, &target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_OPEN | (uint32_t)DESKTOP_WINDOW_FRAME) &&
         scanout_pixel(128, 66) == empty && scanout_pixel(129, 70) == 0x2f3b63) != 0,
        "retry presents the transformed, grouped fade at 20 ms");
  check((scanout_pixel(137, 80) == 0x222b50 && scanout_pixel(512, 79) == 0x223066 &&
         scanout_pixel(512, 80) == 0x242b5a) != 0,
        "a single blend for the title, shadow and clear corner");
  s_now_ns += 150000000;
  check((desktop_session_present(session, &buffer, &target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_SETTLED && scanout_pixel(128, 66) == 0x40465f &&
         !desktop_session_animating(session)) != 0,
        "window settles at its final bounds");

  pointer(session, -20, -95, true);
  pointer(session, 1000, 1000, true);
  check((desktop_session_present(session, &buffer, &target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MOVE && scanout_pixel(128, 66) == empty &&
         scanout_pixel(248, 79) == 0x40465f && scanout_pixel(639, 359) == 0x171b29) != 0,
        "drag clamps to work area and cursor clips at the screen edge");
  desktop_session_consume(session, &(InputEvent){.kind = INPUT_RESET}, s_now_ns);
  pointer(session, -60, -60, false);
  check((desktop_session_present(session, &buffer, &target, s_now_ns, &changes) && changes == 0 &&
         scanout_pixel(248, 79) == 0x40465f) != 0,
        "transport reset ends a drag");
  test_motion_preference(session, &buffer, &target);
  test_search_session(session, &buffer, &target);
  test_system_panel(session, &buffer, &target);
  test_calendar(session, &buffer, &target);
  test_workspaces(session, &buffer, &target);
  test_multiple_windows(session, &buffer, &target);
  test_window_focus(session, &buffer, &target);
  test_overlapping_openings(session, &buffer, &target);
  test_minimize_restore(session, &buffer, &target);
  test_minimized_stack(session, &buffer, &target);
  test_overview(session, &buffer, &target);
  test_resize(session, &buffer, &target);
  test_maximize(session, &buffer, &target);
  test_largest_window(session, &buffer, &target);
  test_snap(session, &buffer, &target);
  test_tiling_session(session, &buffer, &target);
}

static void test_launcher_motion(DesktopSession* session,
                                 const Framebuffer* buffer,
                                 const Framebuffer* target) {
  uint32_t changes;
  uint32_t background = scanout_pixel(16, 47);
  key(session, INPUT_KEY_CONTROL_RIGHT, true);
  key(session, INPUT_KEY_SPACE, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_LAUNCHER_OPEN | (uint32_t)DESKTOP_LAUNCHER_SEARCH) &&
         scanout_pixel(16, 47) == background) != 0,
        "right Control opens Start at zero opacity");
  s_now_ns += 20000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_LAUNCHER_FRAME && scanout_pixel(16, 47) == 0x2f3c64 &&
         desktop_session_animating(session)) != 0,
        "launcher translates and blends at 20 ms");
  key(session, INPUT_KEY_ESCAPE, true);
  key(session, INPUT_KEY_SPACE, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_LAUNCHER_CLOSE && scanout_pixel(16, 47) == background &&
         !desktop_session_animating(session)) != 0,
        "Escape cancels a running transition");
}

static void test_motion_preference(DesktopSession* session,
                                   const Framebuffer* buffer,
                                   const Framebuffer* target) {
  uint32_t changes;
  tap(session, INPUT_KEY_ESCAPE);
  start(session);
  key(session, INPUT_KEY_TAB, true);
  key(session, INPUT_KEY_TAB, true);
  key(session, INPUT_KEY_TAB, false);
  s_now_ns += 170000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         scanout_pixel(248, 147) == 0x9aa7fb && scanout_pixel(33, 147) == 0x222637) != 0,
        "Tab moves the visible launcher focus and ignores repeat");
  key(session, INPUT_KEY_ENTER, true);
  key(session, INPUT_KEY_ENTER, true);
  key(session, INPUT_KEY_ENTER, false);
  s_now_ns += 20000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_LAUNCHER_CLOSE | (uint32_t)DESKTOP_WINDOW_OPEN |
                     (uint32_t)DESKTOP_WINDOW_FRAME) &&
         desktop_session_animating(session)) != 0,
        "keyboard opens Configuración with its usual animation");

  key(session, INPUT_KEY_SPACE, true);
  key(session, INPUT_KEY_SPACE, true);
  key(session, INPUT_KEY_SPACE, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_MOTION_REDUCED | (uint32_t)DESKTOP_WINDOW_SETTLED) &&
         !desktop_session_animating(session) && scanout_pixel(449, 215) == 0x9aa7fb) != 0,
        "Space settles the in-flight window and turns on its switch once");
  tap(session, INPUT_KEY_TAB);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0 &&
         scanout_pixel(478, 104) == 0x9aa7fb && scanout_pixel(152, 184) == 0x40465f) != 0,
        "Tab moves focus from the switch to the close control");
  tap(session, INPUT_KEY_ENTER);
  start(session);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_CLOSE | (uint32_t)DESKTOP_LAUNCHER_OPEN |
                     (uint32_t)DESKTOP_LAUNCHER_SETTLED | (uint32_t)DESKTOP_LAUNCHER_SEARCH) &&
         !desktop_session_animating(session)) != 0,
        "reduced preference carries over to an immediate launcher");
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_LAUNCHER_CLOSE | (uint32_t)DESKTOP_WINDOW_OPEN |
                     (uint32_t)DESKTOP_WINDOW_SETTLED) &&
         scanout_pixel(152, 184) == 0x9aa7fb) != 0,
        "reduced preference carries over to an immediate window");

  pointer(session, -125, -84, true);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_MOTION_ANIMATED && scanout_pixel(450, 215) == 0xe9ebf7 &&
         scanout_pixel(466, 215) == 0x34384b && !desktop_session_animating(session)) != 0,
        "the clicked switch re-enables motion for future openings");
  tap(session, INPUT_KEY_ESCAPE);
  start(session);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_CLOSE | (uint32_t)DESKTOP_LAUNCHER_OPEN |
                     (uint32_t)DESKTOP_LAUNCHER_SEARCH) &&
         desktop_session_animating(session)) != 0,
        "re-enabled launcher animates on the next open");
}

static void
test_search_session(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  DesktopLauncherInfo info;
  s_now_ns += 170000000;
  tap(session, INPUT_KEY_DOWN);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         scanout_pixel(248, 147) == 0x9aa7fb) != 0,
        "Down moves to the next result");
  tap(session, INPUT_KEY_UP);
  key(session, INPUT_KEY_SHIFT_RIGHT, true);
  tap(session, INPUT_KEY_P);
  key(session, INPUT_KEY_SHIFT_RIGHT, false);
  tap(session, INPUT_KEY_DEAD_ACCENT);
  tap(session, INPUT_KEY_A);
  tap(session, INPUT_KEY_N);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_LAUNCHER_SEARCH && desktop_session_launcher_info(session, &info) &&
         info.query_bytes == 4 && info.matches == 1 && scanout_pixel(248, 147) == 0x1b1e2d) != 0,
        "Pán retains only Pantalla and clears the second tile");
  tap(session, INPUT_KEY_X);
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_LAUNCHER_SEARCH && desktop_session_launcher_info(session, &info) &&
         info.matches == 0 && scanout_pixel(33, 147) == 0x1b1e2d) != 0,
        "Enter with no results leaves the launcher open");
  tap(session, INPUT_KEY_BACKSPACE);
  tap(session, INPUT_KEY_BACKSPACE);
  tap(session, INPUT_KEY_BACKSPACE);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_launcher_info(session, &info) && info.query_bytes == 1 &&
         info.matches == 1) != 0,
        "Backspace removes a complete accented glyph");
  tap(session, INPUT_KEY_ESCAPE);
  start(session);
  s_now_ns += 170000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_launcher_info(session, &info) && info.query_bytes == 0 &&
         info.matches == 3) != 0,
        "a reopened launcher clears the query");
}

static void
test_system_panel(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  tap(session, INPUT_KEY_UP);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         scanout_pixel(33, 221) == 0x9aa7fb) != 0,
        "selection wraps to the third tile");
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 20000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_LAUNCHER_CLOSE | (uint32_t)DESKTOP_WINDOW_OPEN |
                     (uint32_t)DESKTOP_WINDOW_FRAME)) != 0,
        "system info animates in the staging layer");
  s_now_ns += 150000000;
  FrameRect shown = {0};
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_SETTLED && desktop_session_window(session, &shown) &&
         shown.x == 24 && shown.y == 53 && shown.width == 592 && shown.height == 242 &&
         scanout_pixel(60, 123) == 0x9aa7fb && scanout_pixel(50, 159) == 0x40465f) != 0,
        "compact system window and its card composition");
  pointer(session, -1000, -1000, false);
  pointer(session, 608, 287, true);
  pointer(session, -100, -100, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_RESIZE && desktop_session_window(session, &shown) &&
         shown.x == 24 && shown.y == 53 && shown.width == 576 && shown.height == 242 &&
         scanout_pixel(599, 150) == 0x40465f && scanout_pixel(50, 159) == 0x40465f) != 0,
        "system window uses its own minimum and redraws compact cards");
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_CLOSE && !desktop_session_window(session, &shown)) != 0,
        "Enter closes the system window");
}

static void
test_calendar(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  CivilMinute before = {{2024, 2}, 29, 23, 59};
  CivilMinute after = {{2024, 3}, 1, 0, 0};
  CivilMonth shown = {0};
  uint32_t changes;
  desktop_session_set_time(session, &before);
  // Place the pointer on the real top-bar control without relying on prior tests.
  pointer(session, -1000, -1000, false);
  pointer(session, 545, 20, true);
  pointer(session, 0, 0, false);
  s_now_ns += 20000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_CALENDAR_FRAME && desktop_session_animating(session)) != 0,
        "the top clock opens an animated calendar");
  s_now_ns += 140000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_CALENDAR_MONTH && desktop_session_calendar_month(session, &shown) &&
         shown.year == 2024 && shown.month == 2 && scanout_pixel(418, 229) == 0x353f65) != 0,
        "February's leap day highlighted in its Thursday slot");
  pointer(session, 47, 52, true);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_CALENDAR_MONTH && desktop_session_calendar_month(session, &shown) &&
         shown.month == 3) != 0,
        "next-month button uses the painted bounds");
  tap(session, INPUT_KEY_LEFT);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_CALENDAR_MONTH && desktop_session_calendar_month(session, &shown) &&
         shown.month == 2) != 0,
        "left arrow goes back one month");
  desktop_session_set_time(session, &after);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_CALENDAR_MONTH && desktop_session_calendar_month(session, &shown) &&
         shown.month == 3 && scanout_pixel(466, 129) == 0x353f65) != 0,
        "midnight follows the current month and highlights March 1");
  desktop_session_set_time(session, NULL);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_CALENDAR_CLOSE && !desktop_session_calendar_month(session, &shown)) !=
            0,
        "unavailable clock closes the calendar");
}

static void
test_workspaces(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  desktop_session_consume(session, &(InputEvent){.kind = INPUT_RESET}, s_now_ns);
  tap(session, INPUT_KEY_ESCAPE);
  start(session);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 160000000;
  uint32_t changes;
  FrameRect moved = {0};
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 1 && scanout_pixel(136, 21) == 0x2b2e40) != 0,
        "workspace 01 selected on startup");
  pointer(session, -1000, -1000, false);
  pointer(session, 160, 80, true);
  pointer(session, 36, 12, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_window(session, &moved) && moved.x == 164 && moved.y == 78) != 0,
        "place a window in workspace 01");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  changes = UINT32_MAX;
  check((!desktop_session_present(session, target, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 1 && changes == UINT32_MAX) != 0,
        "failed presentation leaves the visible workspace unchanged");
  pointer(session, 40, 2, true);
  pointer(session, 0, 0, false);
  FrameRect shown;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WORKSPACE_SWITCH && desktop_session_workspace(session) == 2 &&
         !desktop_session_window(session, &shown) && scanout_pixel(177, 21) == 0x2b2e40) != 0,
        "keyboard switches to empty workspace 02 and cancels the drag");

  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  tap(session, INPUT_KEY_TAB);  // Focus Close in Configuration.
  s_now_ns += 160000000;
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes),
        "present Configuration in workspace 02");
  pointer(session, -1000, -1000, false);
  pointer(session, 233, 21, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 2 && scanout_pixel(218, 21) == 0x222637) != 0,
        "hover repaints the whole inactive button");
  pointer(session, 0, 0, true);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 3 && !desktop_session_window(session, &shown)) != 0,
        "click switches to empty workspace 03");

  workspace_shortcut(session, INPUT_KEY_ALT_RIGHT, INPUT_KEY_DIGIT_1);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WORKSPACE_SWITCH && !desktop_session_animating(session) &&
         desktop_session_window(session, &shown) && shown.x == moved.x && shown.y == moved.y &&
         scanout_pixel(shown.x, shown.y) == 0x40465f) != 0,
        "return restores window position and settles the presentation");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 2 && desktop_session_window(session, &shown) &&
         shown.x == 128 && shown.y == 66) != 0,
        "workspace 02 retains its own window");
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_CLOSE) != 0,
        "restored window keeps its keyboard focus");
}

static void test_multiple_windows(DesktopSession* session,
                                  const Framebuffer* buffer,
                                  const Framebuffer* target) {
  desktop_session_consume(session, &(InputEvent){.kind = INPUT_RESET}, s_now_ns);
  start(session);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 170000000;
  uint32_t changes;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_window_count(session) == 1) != 0,
        "open Pantalla in the empty second workspace");

  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 170000000;
  FrameRect front = {0};
  check((!desktop_session_present(session, target, target, s_now_ns, &changes) &&
         desktop_session_window_count(session) == 1) != 0,
        "failed composition cannot expose a new window");
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_window_count(session) == 2 && desktop_session_window(session, &front) &&
         front.x == 152 && front.y == 79 && scanout_pixel(128, 66) == 0x40465f &&
         scanout_pixel(front.x, front.y) == 0x7279b2 && scanout_pixel(174, 348) == 0xa9b0c8 &&
         scanout_pixel(302, 348) == 0x9aa7fb) != 0,
        "compose two windows and mark the foreground task");

  key(session, INPUT_KEY_ALT_LEFT, true);
  tap(session, INPUT_KEY_TAB);
  key(session, INPUT_KEY_ALT_LEFT, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FOCUS && scanout_pixel(128, 66) == 0x7279b2 &&
         scanout_pixel(535, 82) == 0x40465f && scanout_pixel(174, 348) == 0x9aa7fb) != 0,
        "Alt+Tab changes the foreground and paints the newly exposed edge");

  pointer(session, -1000, -1000, false);
  pointer(session, 280, 335, true);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FOCUS && scanout_pixel(302, 348) == 0x9aa7fb) != 0,
        "the second task button raises its window");
}

static void
test_window_focus(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  FrameRect front = {0};
  pointer(session, -1000, -1000, false);
  pointer(session, 135, 74, true);  // Exposed part of the rear title bar.
  pointer(session, -23, -15, true);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_FOCUS | (uint32_t)DESKTOP_WINDOW_MOVE) &&
         desktop_session_window(session, &front) && front.x == 105 && front.y == 51) != 0,
        "dragging an exposed title raises and moves that window alone");

  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_3);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 3 && desktop_session_window_count(session) == 0 &&
         scanout_pixel(174, 348) == 0x171b29) != 0,
        "the third workspace hides the old stack and task buttons");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WORKSPACE_SWITCH && desktop_session_window_count(session) == 2 &&
         scanout_pixel(105, 51) == 0x7279b2) != 0,
        "return restores both windows and their order");

  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FOCUS && desktop_session_window_count(session) == 2 &&
         !desktop_session_animating(session)) != 0,
        "reopening an app raises its existing window immediately");
  tap(session, INPUT_KEY_ESCAPE);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_CLOSE && desktop_session_window_count(session) == 1 &&
         desktop_session_window(session, &front) && front.x == 105 && front.y == 51) != 0,
        "closing the foreground preserves the other window");
}

static void test_overlapping_openings(DesktopSession* session,
                                      const Framebuffer* buffer,
                                      const Framebuffer* target) {
  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 100000000;
  start(session);
  tap(session, INPUT_KEY_UP);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 20000000;
  uint32_t changes;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_OPEN | (uint32_t)DESKTOP_WINDOW_FRAME) &&
         desktop_session_window_count(session) == 3 && desktop_session_animating(session)) != 0,
        "the System Information and Configuration windows can overlap while animating");

  s_now_ns += 50000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_SETTLED && desktop_session_animating(session)) != 0,
        "settling Configuration leaves the System Information animation running");
  s_now_ns += 100000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_SETTLED && !desktop_session_animating(session) &&
         scanout_pixel(430, 348) == 0x9aa7fb) != 0,
        "the third window settles with the third task button selected");
}

static void test_minimize_restore(DesktopSession* session,
                                  const Framebuffer* buffer,
                                  const Framebuffer* target) {
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_3);
  uint32_t changes;
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes), "start in space 03");
  const uint32_t background = scanout_pixel(84, 76);
  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 170000000;
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes), "show Configuration");

  pointer(session, -1000, -1000, false);
  pointer(session, 149, 77, true);
  pointer(session, -44, 10, false);
  tap(session, INPUT_KEY_TAB);  // Retain Close as the focused control.
  FrameRect window = {0};
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_window(session, &window) && window.x == 84 && window.y == 76) != 0,
        "move Configuration before minimizing");
  click_at(session, 383, 94);
  check((!desktop_session_present(session, target, target, s_now_ns, &changes) &&
         desktop_session_window_count(session) == 1) != 0,
        "failed presentation preserves the visible window");
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MINIMIZE && desktop_session_window_count(session) == 0 &&
         scanout_pixel(84, 76) == background && scanout_pixel(174, 348) == 0x40465f) != 0,
        "the title button erases only the window and keeps the task entry");
  click_at(session, 105, 88);
  tap(session, INPUT_KEY_ESCAPE);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0 &&
         !desktop_session_window(session, &window)) != 0,
        "the pointer and Escape ignore the hidden window");

  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes), "park space 03");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_3);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WORKSPACE_SWITCH && desktop_session_window_count(session) == 0 &&
         scanout_pixel(174, 348) == 0x40465f) != 0,
        "return preserves the minimized task");
  click_at(session, 136, 328);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_RESTORE && scanout_pixel(84, 76) == background &&
         desktop_session_animating(session)) != 0,
        "the task starts a restoration from zero opacity");
  s_now_ns += 20000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FRAME) != 0,
        "restoration produces an intermediate frame");
  s_now_ns += 150000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_SETTLED && desktop_session_window(session, &window) &&
         window.x == 84 && window.y == 76 && scanout_pixel(434, 114) == 0x9aa7fb) != 0,
        "restoration keeps the original position and focused control");
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_CLOSE) != 0,
        "the restored Close retains keyboard focus");
}

static void test_minimized_stack(DesktopSession* session,
                                 const Framebuffer* buffer,
                                 const Framebuffer* target) {
  uint32_t changes;
  start(session);
  tap(session, INPUT_KEY_ENTER);
  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  tap(session, INPUT_KEY_SPACE);  // Configuration enables reduced motion.
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes), "stack two windows");
  click_at(session, 268, 328);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MINIMIZE && desktop_session_window_count(session) == 1 &&
         scanout_pixel(174, 348) == 0x9aa7fb && scanout_pixel(302, 348) == 0x40465f) != 0,
        "clicking the active task minimizes it and exposes the task behind it");

  key(session, INPUT_KEY_ALT_LEFT, true);
  tap(session, INPUT_KEY_TAB);
  key(session, INPUT_KEY_ALT_LEFT, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "Alt+Tab excludes minimized windows");
  tap(session, INPUT_KEY_ESCAPE);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_CLOSE && desktop_session_window_count(session) == 0 &&
         scanout_pixel(174, 348) == 0x40465f) != 0,
        "closing the foreground keeps the minimized task");

  start(session);
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_RESTORE | (uint32_t)DESKTOP_WINDOW_SETTLED) &&
         !desktop_session_animating(session)) != 0,
        "opening the same app restores it immediately with reduced motion");
  tap(session, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_TAB);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         scanout_pixel(468, 117) == 0x9aa7fb) != 0,
        "Tab can focus the maximize control");
  tap(session, INPUT_KEY_TAB);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         scanout_pixel(434, 117) == 0x9aa7fb) != 0,
        "Tab focuses the minimize control");
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MINIMIZE) != 0,
        "the keyboard can minimize the focused window");
}

static void
test_empty_overview(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  const uint32_t background = scanout_pixel(15, 200);
  DesktopOverviewInfo info;
  uint32_t changes;
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_TAB);
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_OPEN && desktop_session_overview_info(session, &info) &&
         info.tasks == 0 && info.selected_slot == DESKTOP_OVERVIEW_SLOTS &&
         scanout_pixel(15, 200) != background) != 0,
        "empty overview remains open with no selection");
  tap(session, INPUT_KEY_ESCAPE);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_CLOSE && scanout_pixel(15, 200) == background) != 0,
        "Escape clears the shade");
}

static void
test_overview(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  DesktopOverviewInfo info;
  FrameRect front = {0};
  workspace_shortcut(session, INPUT_KEY_ALT_RIGHT, INPUT_KEY_TAB);
  check((!desktop_session_present(session, target, target, s_now_ns, &changes) &&
         !desktop_session_overview_info(session, &info)) != 0,
        "failed rendering cannot expose the task view");
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_OPEN && desktop_session_overview_info(session, &info) &&
         info.tasks == 5 && info.selected_slot == 6 && scanout_pixel(426, 144) == 0xa5afff &&
         scanout_pixel(24, 144) == 0x566082) != 0,
        "overview contains all workspaces and selects the local minimized task");
  test_overview_hover(session, buffer, target);

  tap(session, INPUT_KEY_TAB);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_SELECT && desktop_session_overview_info(session, &info) &&
         info.selected_slot == 0 && scanout_pixel(24, 144) == 0xa5afff &&
         scanout_pixel(426, 144) == 0x566082) != 0,
        "Tab wraps across workspaces and updates the card outlines");
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_OVERVIEW_CLOSE | (uint32_t)DESKTOP_WORKSPACE_SWITCH) &&
         desktop_session_workspace(session) == 1 && desktop_session_window(session, &front) &&
         front.x == 164 && front.y == 78) != 0,
        "keyboard activation switches to the selected window");

  click_at(session, 506, 332);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_OPEN) != 0,
        "taskbar opens the global view");
  click_at(session, 450, 144);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 3 && desktop_session_window(session, &front) &&
         front.x == 152 && front.y == 79 && !desktop_session_animating(session)) != 0,
        "click restores the minimized task in its workspace");

  click_at(session, 278, 20);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_OPEN) != 0,
        "top bar opens the view");
  click_at(session, 601, 83);
  click_at(session, 521, 90);  // The now-hidden view still covers the window close button.
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_OVERVIEW_CLOSE && desktop_session_window_count(session) == 1) != 0,
        "the close button cannot send an extra click through the displayed view");
}

static void
test_overview_hover(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  pointer(session, -1000, -1000, false);
  pointer(session, 50, 135, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0 &&
         scanout_pixel(130, 144) == 0x2d354e) != 0,
        "moving over a card repaints beyond the cursor");
  pointer(session, 0, 60, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0 &&
         scanout_pixel(130, 144) == 0x252b42) != 0,
        "leaving the card restores its surface");
}

static void click_at(DesktopSession* session, int16_t x, int16_t y) {
  pointer(session, -1000, -1000, false);
  pointer(session, x, y, true);
  pointer(session, 0, 0, false);
}

static void
test_resize(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  FrameRect front = {0};
  pointer(session, -1000, -1000, false);
  pointer(session, 172, 87, true);
  pointer(session, -35, -29, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MOVE) != 0,
        "make space for a vertical resize");

  pointer(session, 321, 201, false);  // (458, 259), away from the lower-right corner.
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes),
        "sample the untouched area below the original window");
  uint32_t exposed = scanout_pixel(240, 280);
  pointer(session, 35, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         scanout_pixel(496, 262) == 0xe9ebf7) != 0,
        "hover over the resize corner shows the diagonal pointer");
  pointer(session, 0, 0, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0 &&
         desktop_session_window(session, &front) && front.x == 117 && front.y == 50 &&
         front.width == 384 && front.height == 216) != 0,
        "pressing inside the grip preserves both dimensions");
  pointer(session, 40, 25, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_RESIZE && desktop_session_window(session, &front) &&
         front.x == 117 && front.y == 50 && front.width == 424 && front.height == 241 &&
         scanout_pixel(240, 280) != exposed) != 0,
        "the release packet can resize both dimensions");

  pointer(session, 0, 0, true);
  pointer(session, -500, -500, true);
  desktop_session_consume(session, &(InputEvent){.kind = INPUT_RESET}, s_now_ns);
  pointer(session, 35, 40, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_RESIZE && desktop_session_window(session, &front) &&
         front.x == 117 && front.y == 50 && front.width == 360 && front.height == 196 &&
         scanout_pixel(240, 280) == exposed) != 0,
        "shrinking respects the minimum and repaints exposed pixels after input reset");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_workspace(session) == 2) != 0,
        "switch away from the resized window");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_3);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         desktop_session_window(session, &front) && front.width == 360 && front.height == 196) != 0,
        "workspace retains resized bounds");
}

static void
test_maximize(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  FrameRect front = {0};
  click_at(session, 426, 70);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MAXIMIZED && desktop_session_window(session, &front) &&
         front.x == 9 && front.y == 52 && front.width == 622 && front.height == 244 &&
         scanout_pixel(9, 52) == 0x40465f && scanout_pixel(619, 294) == 0x1b1e2d &&
         scanout_pixel(60, 305) == 0x40465f) != 0,
        "maximize fills the inset area, hides the grip and leaves the taskbar clear");
  test_maximized_gestures(session, buffer, target);

  click_at(session, 136, 328);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MINIMIZE) != 0,
        "minimize a maximized window");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_3);
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes),
        "return to the workspace with the hidden maximized window");
  click_at(session, 136, 328);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_RESTORE | (uint32_t)DESKTOP_WINDOW_SETTLED) &&
         desktop_session_window(session, &front) && front.x == 9 && front.y == 52 &&
         front.width == 622 && front.height == 244) != 0,
        "restore the maximized mode after minimizing and switching space");

  click_at(session, 210, 66);
  s_now_ns += 180000000;
  pointer(session, 0, 0, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "the second title press waits for release");
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FLOATING && desktop_session_window(session, &front) &&
         front.x == 117 && front.y == 50 && front.width == 360 && front.height == 196) != 0,
        "a double click restores the exact floating rectangle");

  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MAXIMIZED) != 0,
        "Enter activates the focused maximize control");
  tap(session, INPUT_KEY_ENTER);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FLOATING && desktop_session_window(session, &front) &&
         front.x == 117 && front.y == 50 && front.width == 360 && front.height == 196) != 0,
        "Enter restores the original floating rectangle");
}

static void test_maximized_gestures(DesktopSession* session,
                                    const Framebuffer* buffer,
                                    const Framebuffer* target) {
  uint32_t changes;
  pointer(session, -1000, -1000, false);
  pointer(session, 623, 288, true);
  pointer(session, -80, -40, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "a maximized window cannot be resized from the corner");
  click_at(session, 210, 66);
  pointer(session, 0, 0, true);
  pointer(session, 40, 35, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "dragging the title is not a double click or a move while maximized");
  click_at(session, 210, 66);
  s_now_ns += 501000000;
  pointer(session, 0, 0, true);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "clicks more than 500 ms apart do not toggle maximization");
}

static void
test_largest_window(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  FrameRect front = {0};
  pointer(session, -1000, -1000, false);
  pointer(session, 137, 70, true);
  pointer(session, -500, -16, false);  // Clamp the window at y=43 without entering the snap zone.
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MOVE) != 0,
        "move the window to the top-left work-area boundary");
  pointer(session, 352, 177, true);  // (352, 231), 8 pixels inside the lower-right corner.
  pointer(session, 500, 500, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_RESIZE && desktop_session_window(session, &front) &&
         front.x == 0 && front.y == 43 && front.width == 632 && front.height == 252) != 0,
        "resize clamps the shadow inside the work area");

  click_at(session, 530, 197);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_MOTION_ANIMATED) != 0,
        "enable animation in the resized configuration panel");
  click_at(session, 136, 328);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MINIMIZE) != 0,
        "minimize the largest window");
  click_at(session, 136, 328);
  s_now_ns += 20000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == ((uint32_t)DESKTOP_WINDOW_RESTORE | (uint32_t)DESKTOP_WINDOW_FRAME) &&
         desktop_session_animating(session)) != 0,
        "the largest window fits the animation layer on restore");
  s_now_ns += 150000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_SETTLED && desktop_session_window(session, &front) &&
         front.x == 0 && front.y == 43 && front.width == 632 && front.height == 252) != 0,
        "restored window keeps its final dimensions");
}

static void
test_snap(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  FrameRect front = {0};
  uint32_t before = scanout_pixel(320, 52);
  pointer(session, -1000, -1000, false);
  pointer(session, 40, 65, true);
  pointer(session, -40, -65, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_SNAP_GUIDE && scanout_pixel(320, 52) == 0x9aa7fb &&
         desktop_session_window(session, &front) && front.width == 632) != 0,
        "a held title drag at the top corner previews maximization");

  desktop_session_consume(session, &(InputEvent){.kind = INPUT_RESET}, s_now_ns);
  pointer(session, 0, 0, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_SNAP_GUIDE_HIDDEN && scanout_pixel(320, 52) == before) != 0,
        "input reset clears the guide without placing the window");

  pointer(session, 40, 65, true);
  pointer(session, -40, 10, true);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "the side guide is unavailable when the half is narrower than the window minimum");
  pointer(session, 0, -75, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_MAXIMIZED && desktop_session_window(session, &front) &&
         front.x == 9 && front.y == 52 && front.width == 622) != 0,
        "motion in the release packet applies the top placement");

  click_at(session, 210, 66);
  s_now_ns += 180000000;
  click_at(session, 210, 66);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         changes == DESKTOP_WINDOW_FLOATING && desktop_session_window(session, &front) &&
         front.x == 0 && front.y == 43 && front.width == 632 && front.height == 252) != 0,
        "restoring from an edge maximize recovers the pre-drag rectangle");
}

static void
test_tiling_session(DesktopSession* session, const Framebuffer* buffer, const Framebuffer* target) {
  uint32_t changes;
  FrameRect front = {0};
  key(session, INPUT_KEY_CONTROL_LEFT, true);
  key(session, INPUT_KEY_ALT_LEFT, true);
  key(session, INPUT_KEY_F, true);
  key(session, INPUT_KEY_F, true);  // Typematic repeats must leave tiling on.
  key(session, INPUT_KEY_F, false);
  key(session, INPUT_KEY_ALT_LEFT, false);
  key(session, INPUT_KEY_CONTROL_LEFT, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_TILING_ENABLED) != 0 &&
         desktop_session_window(session, &front) && front.x == 9 && front.y == 52 &&
         front.width == 622 && front.height == 244 && scanout_pixel(407, 8) == 0x9aa7fb) != 0,
        "the shortcut enables a full single tile and updates the mode control");

  start(session);
  tap(session, INPUT_KEY_ENTER);
  s_now_ns += 170000000;
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_WINDOW_OPEN) != 0 &&
         desktop_session_window_count(session) == 2 && desktop_session_window(session, &front) &&
         front.width == 622) != 0,
        "an additional window can use the full area in the compact tiled stack");
  key(session, INPUT_KEY_ALT_LEFT, true);
  tap(session, INPUT_KEY_TAB);
  key(session, INPUT_KEY_ALT_LEFT, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_WINDOW_FOCUS) != 0 &&
         desktop_session_window(session, &front) && front.width == 622) != 0,
        "focus switches between full-size tiles in the compact layout");

  pointer(session, -1000, -1000, false);
  pointer(session, 210, 66, true);
  pointer(session, -210, -66, false);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) && changes == 0) != 0,
        "a tiled title drag leaves the layout and preview unchanged");

  click_at(session, 580, 73);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_WINDOW_MAXIMIZED) != 0) != 0,
        "maximize zooms a tile inside tiling mode");
  click_at(session, 580, 73);
  check(desktop_session_present(session, buffer, target, s_now_ns, &changes),
        "restore zoom inside tiling mode");

  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_2);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_TILING_DISABLED) != 0 &&
         desktop_session_workspace(session) == 2) != 0,
        "a different workspace retains its floating mode");
  workspace_shortcut(session, INPUT_KEY_ALT_LEFT, INPUT_KEY_DIGIT_3);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_TILING_ENABLED) != 0 &&
         desktop_session_workspace(session) == 3) != 0,
        "returning to the workspace restores its tiled mode");
  click_at(session, 367, 20);
  check((desktop_session_present(session, buffer, target, s_now_ns, &changes) &&
         (changes & (uint32_t)DESKTOP_TILING_DISABLED) != 0 &&
         desktop_session_window(session, &front) && front.x == 0 && front.y == 43 &&
         front.width == 632 && front.height == 252 && scanout_pixel(407, 8) == 0x40465f) != 0,
        "the mode button returns to the exact floating rectangle");
}

static void workspace_shortcut(DesktopSession* session, InputKey alt, InputKey digit) {
  key(session, INPUT_KEY_CONTROL_LEFT, true);
  key(session, alt, true);
  tap(session, digit);
  key(session, alt, false);
  key(session, INPUT_KEY_CONTROL_LEFT, false);
}

static void key(DesktopSession* session, InputKey code, bool pressed) {
  desktop_session_consume(session,
                          &(InputEvent){.kind = INPUT_KEY, .key = {code, pressed}},
                          s_now_ns);
}

static void tap(DesktopSession* session, InputKey code) {
  key(session, code, true);
  key(session, code, false);
}

static void start(DesktopSession* session) {
  key(session, INPUT_KEY_CONTROL_LEFT, true);
  tap(session, INPUT_KEY_SPACE);
  key(session, INPUT_KEY_CONTROL_LEFT, false);
}

static void pointer(DesktopSession* session, int16_t dx, int16_t dy, bool left) {
  desktop_session_consume(session,
                          &(InputEvent){.kind = INPUT_POINTER, .pointer = {dx, dy, left}},
                          s_now_ns);
}

static uint32_t scanout_pixel(uint32_t x, uint32_t y) {
  const uint8_t* pixel = s_target + ((size_t)y * TEST_PITCH) + ((size_t)x * 4U);
  return ((uint32_t)pixel[2] << 16U) | ((uint32_t)pixel[1] << 8U) | (uint32_t)pixel[0];
}

static void check(bool condition, const char* test) {
  if (!condition) {
    fputs(test, stderr);
    fputc('\n', stderr);
    ++s_failures;
  }
}

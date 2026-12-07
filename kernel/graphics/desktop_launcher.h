// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
  DESKTOP_QUERY_BYTES = 48
};

typedef enum DesktopPage {
  DESKTOP_PAGE_DISPLAY,
  DESKTOP_PAGE_ACCESSIBILITY,
  DESKTOP_PAGE_SYSTEM,
  DESKTOP_PAGE_COUNT,
} DesktopPage;

typedef struct DesktopApp {
  const char* name;
  const char* detail;
} DesktopApp;

typedef struct DesktopLauncher {
  char query[DESKTOP_QUERY_BYTES + 1];
  size_t used;
  uint64_t revision;
  DesktopPage matches[DESKTOP_PAGE_COUNT];
  unsigned int count;
  unsigned int selected;
} DesktopLauncher;

// Includes only pages the native desktop can open.
[[nodiscard]] const DesktopApp* desktop_app(DesktopPage page);
void desktop_launcher_reset(DesktopLauncher* launcher);
// Feed one or two printable Latin-1 scalars from the keyboard layout. A
// composed gesture is accepted in full or discarded if it exceeds the limit.
void desktop_launcher_insert(DesktopLauncher* launcher, const uint32_t* text, size_t count);
void desktop_launcher_erase(DesktopLauncher* launcher);
void desktop_launcher_move(DesktopLauncher* launcher, bool backward);

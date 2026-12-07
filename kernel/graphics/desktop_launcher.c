// SPDX-License-Identifier: MIT
#include "desktop_launcher.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/utf8.h"

static const DesktopApp k_apps[DESKTOP_PAGE_COUNT] = {
    [DESKTOP_PAGE_DISPLAY] = {"Pantalla", "Tamaño y resolución"},
    [DESKTOP_PAGE_ACCESSIBILITY] = {"Configuración", "Accesibilidad"},
    [DESKTOP_PAGE_SYSTEM] = {"Información del sistema", "Hardware y arquitectura"},
};

static void filter(DesktopLauncher* launcher);
static bool contains(const char* text, const uint32_t* query, size_t count);
static uint32_t folded(uint32_t scalar);

const DesktopApp* desktop_app(DesktopPage page) {
  return (unsigned int)page < DESKTOP_PAGE_COUNT ? &k_apps[page] : NULL;
}

void desktop_launcher_reset(DesktopLauncher* launcher) {
  launcher->query[0] = '\0';
  launcher->used = 0;
  filter(launcher);
}

void desktop_launcher_insert(DesktopLauncher* launcher, const uint32_t* text, size_t count) {
  if (text == NULL || count > 2) {
    return;
  }
  size_t needed = 0;
  for (size_t i = 0; i < count; ++i) {
    if (text[i] < 0x20 || (text[i] >= 0x7f && text[i] < 0xa0) || text[i] > 0xff) {
      return;
    }
    needed += text[i] < 0x80 ? 1U : 2U;
  }
  if (needed == 0 || needed > DESKTOP_QUERY_BYTES - launcher->used) {
    return;
  }
  for (size_t i = 0; i < count; ++i) {
    uint32_t scalar = text[i];
    if (scalar < 0x80) {
      launcher->query[launcher->used++] = (char)scalar;
    } else {
      launcher->query[launcher->used++] = (char)(0xc0U | (scalar >> 6U));
      launcher->query[launcher->used++] = (char)(0x80U | (scalar & 0x3fU));
    }
  }
  launcher->query[launcher->used] = '\0';
  filter(launcher);
}

void desktop_launcher_erase(DesktopLauncher* launcher) {
  if (launcher->used == 0) {
    return;
  }
  // Every insertion contains complete UTF-8 scalars.
  do {
    --launcher->used;
  } while (((unsigned char)launcher->query[launcher->used] & 0xc0U) == 0x80U);
  launcher->query[launcher->used] = '\0';
  filter(launcher);
}

void desktop_launcher_move(DesktopLauncher* launcher, bool backward) {
  if (launcher->count > 1) {
    unsigned int step = backward ? launcher->count - 1U : 1;
    launcher->selected = (launcher->selected + step) % launcher->count;
  }
}

static void filter(DesktopLauncher* launcher) {
  uint32_t query[DESKTOP_QUERY_BYTES];
  size_t count = 0;
  size_t start = 0;
  size_t end = launcher->used;
  while (start < end && launcher->query[start] == ' ') {
    ++start;
  }
  while (end > start && launcher->query[end - 1] == ' ') {
    --end;
  }
  for (size_t i = start; i < end;) {
    uint32_t scalar;
    i += utf8_next(launcher->query + i, end - i, &scalar);
    query[count++] = folded(scalar);
  }
  launcher->selected = 0;
  launcher->count = 0;
  for (unsigned int i = 0; i < DESKTOP_PAGE_COUNT; ++i) {
    const DesktopApp* app = &k_apps[i];
    if (count == 0 || contains(app->name, query, count) || contains(app->detail, query, count)) {
      launcher->matches[launcher->count++] = (DesktopPage)i;
    }
  }
  ++launcher->revision;
}

static bool contains(const char* text, const uint32_t* query, size_t count) {
  size_t bytes = 0;
  while (text[bytes] != '\0') {
    ++bytes;
  }
  for (size_t start = 0; start < bytes;) {
    uint32_t scalar;
    start += utf8_next(text + start, bytes - start, &scalar);
    if (folded(scalar) != query[0]) {
      continue;
    }
    size_t at = start;
    size_t matched = 1;
    while (at < bytes && matched < count) {
      at += utf8_next(text + at, bytes - at, &scalar);
      if (folded(scalar) != query[matched]) {
        break;
      }
      ++matched;
    }
    if (matched == count) {
      return true;
    }
  }
  return false;
}

static uint32_t folded(uint32_t scalar) {
  if ((scalar >= 'A' && scalar <= 'Z') || (scalar >= 0xc0 && scalar <= 0xde && scalar != 0xd7)) {
    scalar += 0x20;
  }
  switch (scalar) {
    case 0xe1:
      return 'a';
    case 0xe9:
      return 'e';
    case 0xed:
      return 'i';
    case 0xf3:
      return 'o';
    case 0xfa:
    case 0xfc:
      return 'u';
    default:
      return scalar;  // Preserve the distinct Spanish letter ñ.
  }
}

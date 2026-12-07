// SPDX-License-Identifier: MIT
#include "desktop_calendar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/civil_time.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "rect.h"
#include "text.h"

enum {
  CALENDAR_WIDTH = 362,
  CALENDAR_HEIGHT = 244,
  CALENDAR_MARGIN = 16,
  CALENDAR_BOTTOM_GAP = 10,
  CALENDAR_INSET = 12,
  CALENDAR_BUTTON = 31,
};

static const uint32_t k_surface = 0x1b1e2dU;
static const uint32_t k_button = 0x222637U;
static const uint32_t k_border = 0x40465fU;
static const uint32_t k_text = 0xe9ebf7U;
static const uint32_t k_muted = 0xa9b0c8U;
static const uint32_t k_accent = 0x9aa7fbU;
static const uint32_t k_today = 0x353f65U;
static const char* const k_months[] = {
    "Enero",
    "Febrero",
    "Marzo",
    "Abril",
    "Mayo",
    "Junio",
    "Julio",
    "Agosto",
    "Septiembre",
    "Octubre",
    "Noviembre",
    "Diciembre",
};
static const char* const k_short[] = {
    "ENE",
    "FEB",
    "MAR",
    "ABR",
    "MAY",
    "JUN",
    "JUL",
    "AGO",
    "SEP",
    "OCT",
    "NOV",
    "DIC",
};
static const char* const k_weekday[CIVIL_WEEK_DAYS] = {"L", "M", "X", "J", "V", "S", "D"};

typedef struct CalendarCanvas {
  const Framebuffer* frame;
  FrameRect clip;
  uint16_t scale;
} CalendarCanvas;

static bool fill(const CalendarCanvas* canvas, FrameRect bounds, uint32_t color);
static bool text(const CalendarCanvas* canvas,
                 const char* label,
                 FrameRect line,
                 uint32_t baseline,
                 UiFontSize size,
                 uint32_t color,
                 bool centered);
static bool draw_days(const CalendarCanvas* canvas,
                      FrameRect panel,
                      const DesktopCalendar* calendar,
                      CivilMonthGrid grid);
static bool draw_panel_title(const CalendarCanvas* canvas, FrameRect panel, CivilMonth month);
static void two_digits(char* dest, uint8_t number);
static void year_digits(char* dest, uint16_t year);

DesktopCalendarGeometry
desktop_calendar_geometry(FrameRect screen, FrameRect work, uint16_t scale) {
  uint32_t right = screen.width - display_pixels(scale, CALENDAR_MARGIN);
  uint32_t task_y = work.y + work.height;
  uint32_t width = display_pixels(scale, CALENDAR_WIDTH);
  uint32_t top_width = display_pixels(scale, 154);
  uint32_t task_width = display_pixels(scale, 106);
  return (DesktopCalendarGeometry){
      .top_clock = {right - top_width,
                    display_pixels(scale, 7),
                    top_width,
                    display_pixels(scale, 29)},
      .task_clock = {right - task_width,
                     task_y + display_pixels(scale, 5),
                     task_width,
                     display_pixels(scale, 45)},
      .panel = {right - width,
                task_y - display_pixels(scale, CALENDAR_HEIGHT + CALENDAR_BOTTOM_GAP),
                width,
                display_pixels(scale, CALENDAR_HEIGHT)},
  };
}

FrameRect desktop_calendar_button(FrameRect panel, uint16_t scale, bool next) {
  uint32_t width = display_pixels(scale, CALENDAR_BUTTON);
  uint32_t right = panel.x + panel.width - display_pixels(scale, CALENDAR_INSET);
  uint32_t offset = next ? width : (2U * width) + display_pixels(scale, 6);
  return (FrameRect){right - offset,
                     panel.y + display_pixels(scale, 10),
                     width,
                     display_pixels(scale, 28)};
}

bool desktop_calendar_clocks(const Framebuffer* frame,
                             FrameRect clip,
                             uint16_t scale,
                             const DesktopCalendarGeometry* geometry,
                             const DesktopCalendar* calendar) {
  CalendarCanvas canvas = {frame, clip, scale};
  uint32_t border = calendar->visible ? k_accent : k_border;
  FrameRect top = geometry->top_clock;
  FrameRect task = geometry->task_clock;
  if (!fill(&canvas, top, border) || !fill(&canvas, task, border) ||
      !fill(&canvas, (FrameRect){top.x + 1, top.y + 1, top.width - 2, top.height - 2}, k_button) ||
      !fill(&canvas,
            (FrameRect){task.x + 1, task.y + 1, task.width - 2, task.height - 2},
            k_button)) {
    return false;
  }
  char time[] = "--:--";
  char date[] = "--/--/----";
  char abbreviated[] = "-- ---";
  if (calendar->available) {
    CivilMinute now = calendar->now;
    two_digits(time, now.hour);
    two_digits(time + 3, now.minute);
    two_digits(date, now.day);
    two_digits(date + 3, now.month.month);
    year_digits(date + 6, now.month.year);
    two_digits(abbreviated, now.day);
    const char* name = k_short[now.month.month - 1U];
    for (size_t i = 0; i < 3; ++i) {
      abbreviated[3 + i] = name[i];
    }
  }
  FrameRect left = {top.x, top.y, display_pixels(scale, 65), top.height};
  FrameRect right = {top.x + left.width, top.y, top.width - left.width, top.height};
  uint32_t baseline = top.y + display_pixels(scale, 20);
  return (text(&canvas, time, left, baseline, UI_FONT_LABEL, k_text, true) &&
          text(&canvas, abbreviated, right, baseline, UI_FONT_CAPTION, k_muted, true) &&
          text(&canvas,
               time,
               task,
               task.y + display_pixels(scale, 19),
               UI_FONT_LABEL,
               k_text,
               true) &&
          text(&canvas,
               date,
               task,
               task.y + display_pixels(scale, 36),
               UI_FONT_CAPTION,
               k_muted,
               true)) != 0;
}

bool desktop_calendar_panel(const Framebuffer* frame,
                            FrameRect clip,
                            uint16_t scale,
                            FrameRect panel,
                            const DesktopCalendar* calendar) {
  CalendarCanvas canvas = {frame, clip, scale};
  CivilMonthGrid grid;
  if (!civil_month_grid(calendar->month, &grid)) {
    return false;
  }
  FrameRect content = {panel.x + 1, panel.y + 1, panel.width - 2, panel.height - 2};
  return (fill(&canvas, panel, k_border) && fill(&canvas, content, k_surface) &&
          draw_panel_title(&canvas, panel, calendar->month) &&
          draw_days(&canvas, panel, calendar, grid)) != 0;
}

static bool draw_panel_title(const CalendarCanvas* canvas, FrameRect panel, CivilMonth month) {
  uint16_t scale = canvas->scale;
  char title[24];
  const char* name = k_months[month.month - 1U];
  size_t length = 0;
  while (name[length] != '\0') {
    title[length] = name[length];
    ++length;
  }
  title[length++] = ' ';
  title[length++] = 'd';
  title[length++] = 'e';
  title[length++] = ' ';
  year_digits(title + length, month.year);
  title[length + 4] = '\0';
  FrameRect row = {panel.x + display_pixels(scale, CALENDAR_INSET),
                   panel.y,
                   panel.width,
                   panel.height};
  FrameRect previous = desktop_calendar_button(panel, scale, false);
  FrameRect next = desktop_calendar_button(panel, scale, true);
  uint32_t baseline = panel.y + display_pixels(scale, 29);
  return (text(canvas, title, row, baseline, UI_FONT_LABEL, k_text, false) &&
          text(canvas,
               "UTC",
               row,
               panel.y + display_pixels(scale, 47),
               UI_FONT_CAPTION,
               k_muted,
               false) &&
          fill(canvas, previous, k_button) && fill(canvas, next, k_button) &&
          text(canvas, "<", previous, baseline, UI_FONT_LABEL, k_text, true) &&
          text(canvas, ">", next, baseline, UI_FONT_LABEL, k_text, true)) != 0;
}

static bool draw_days(const CalendarCanvas* canvas,
                      FrameRect panel,
                      const DesktopCalendar* calendar,
                      CivilMonthGrid grid) {
  uint16_t scale = canvas->scale;
  uint32_t inset = display_pixels(scale, CALENDAR_INSET);
  uint32_t width = (panel.width - (2U * inset)) / CIVIL_WEEK_DAYS;
  FrameRect base = {panel.x + inset,
                    panel.y + display_pixels(scale, 78),
                    width,
                    display_pixels(scale, 23)};
  for (uint32_t column = 0; column < CIVIL_WEEK_DAYS; ++column) {
    FrameRect cell = base;
    cell.x += column * width;
    if (!text(canvas,
              k_weekday[column],
              cell,
              panel.y + display_pixels(scale, 67),
              UI_FONT_CAPTION,
              k_muted,
              true)) {
      return false;
    }
  }
  for (uint8_t day = 1; day <= grid.days; ++day) {
    uint32_t slot = (uint32_t)grid.first + day - 1U;
    FrameRect cell = base;
    cell.x += (slot % CIVIL_WEEK_DAYS) * width;
    cell.y += (slot / CIVIL_WEEK_DAYS) * display_pixels(scale, 25);
    bool today =
        (calendar->now.month.year == calendar->month.year &&
         calendar->now.month.month == calendar->month.month && calendar->now.day == day) != 0;
    char number[3] = {0};
    two_digits(number, day);
    if ((today && !fill(canvas, cell, k_today)) || !text(canvas,
                                                         day < 10 ? number + 1 : number,
                                                         cell,
                                                         cell.y + display_pixels(scale, 16),
                                                         UI_FONT_LABEL,
                                                         today ? k_accent : k_text,
                                                         true)) {
      return false;
    }
  }
  return true;
}

static bool text(const CalendarCanvas* canvas,
                 const char* label,
                 FrameRect line,
                 uint32_t baseline,
                 UiFontSize size,
                 uint32_t color,
                 bool centered) {
  size_t bytes = 0;
  while (label[bytes] != '\0') {
    ++bytes;
  }
  uint32_t x = line.x;
  if (centered) {
    uint32_t width;
    if (!text_measure(size, canvas->scale, label, bytes, &width) || width > line.width) {
      return false;
    }
    x += (line.width - width) / 2U;
  }
  UiText run = {label, bytes, (int32_t)x, (int32_t)baseline, color, size, canvas->scale};
  return text_draw(canvas->frame, canvas->clip, &run);
}

static bool fill(const CalendarCanvas* canvas, FrameRect bounds, uint32_t color) {
  FrameRect area = rect_intersection(canvas->clip, bounds);
  return (area.width == 0 || framebuffer_fill(canvas->frame, area, color)) != 0;
}

static void two_digits(char* dest, uint8_t number) {
  dest[0] = (char)('0' + (number / 10U));
  dest[1] = (char)('0' + (number % 10U));
}

static void year_digits(char* dest, uint16_t year) {
  two_digits(dest, (uint8_t)(year / 100U));
  two_digits(dest + 2, (uint8_t)(year % 100U));
}

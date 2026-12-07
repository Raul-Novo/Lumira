// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define CIVIL_LAST_SECOND UINT64_C(253402300799)

enum {
  CIVIL_FIRST_YEAR = 1970,
  CIVIL_LAST_YEAR = 9999,
  CIVIL_SECONDS_PER_MINUTE = 60,
  CIVIL_WEEK_DAYS = 7,
};

typedef struct CivilMonth {
  uint16_t year;
  uint8_t month;  // January is 1.
} CivilMonth;

typedef struct CivilMinute {
  CivilMonth month;
  uint8_t day;
  uint8_t hour;
  uint8_t minute;
} CivilMinute;

typedef struct CivilMonthGrid {
  uint8_t first;  // Monday is 0.
  uint8_t days;
} CivilMonthGrid;

typedef struct WallTime {
  uint64_t unix_minute;
  uint64_t next_minute_ns;  // On the same monotonic clock as elapsed_ns.
  CivilMinute utc;
} WallTime;

// Proleptic Gregorian UTC, from 1970 through 9999. Outputs are value
// records and remain unchanged on failure. Elapsed time starts at HPET init.
[[nodiscard]] bool civil_at(uint64_t unix_seconds, CivilMinute* out);
[[nodiscard]] bool civil_month_grid(CivilMonth month, CivilMonthGrid* out);
[[nodiscard]] bool civil_adjacent_month(CivilMonth month, bool earlier, CivilMonth* out);
[[nodiscard]] bool wall_time_at(uint64_t boot_seconds, uint64_t elapsed_ns, WallTime* out);

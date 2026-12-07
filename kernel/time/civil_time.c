// SPDX-License-Identifier: MIT
#include "lumira/civil_time.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
  CIVIL_MONTHS = 12,
  CIVIL_HOURS = 24,
  CIVIL_MINUTES_PER_DAY = CIVIL_SECONDS_PER_MINUTE * CIVIL_HOURS,
  CIVIL_SECONDS_PER_DAY = CIVIL_MINUTES_PER_DAY * CIVIL_SECONDS_PER_MINUTE,
  CIVIL_CYCLE_YEARS = 400,
  CIVIL_CYCLE_DAYS = 146097,
};

static const uint64_t k_ns_per_second = UINT64_C(1000000000);
static const uint8_t k_month_days[CIVIL_MONTHS] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

static bool leap(uint32_t year);
static bool valid_month(CivilMonth month);
static uint32_t days_in_month(uint32_t year, uint32_t month);
static uint32_t leaps_through(uint32_t year);

bool civil_at(uint64_t unix_seconds, CivilMinute* out) {
  if (out == NULL || unix_seconds > CIVIL_LAST_SECOND) {
    return false;
  }
  uint32_t days = (uint32_t)(unix_seconds / CIVIL_SECONDS_PER_DAY);
  uint32_t year = CIVIL_FIRST_YEAR + ((days / CIVIL_CYCLE_DAYS) * CIVIL_CYCLE_YEARS);
  days %= CIVIL_CYCLE_DAYS;
  for (;;) {
    uint32_t span = leap(year) ? 366U : 365U;
    if (days < span) {
      break;
    }
    days -= span;
    ++year;
  }
  uint32_t month = 1;
  for (;;) {
    uint32_t span = days_in_month(year, month);
    if (days < span) {
      break;
    }
    days -= span;
    ++month;
  }
  uint64_t minute = (unix_seconds / CIVIL_SECONDS_PER_MINUTE) % CIVIL_MINUTES_PER_DAY;
  *out = (CivilMinute){.month = {(uint16_t)year, (uint8_t)month},
                       .day = (uint8_t)(days + 1U),
                       .hour = (uint8_t)(minute / CIVIL_SECONDS_PER_MINUTE),
                       .minute = (uint8_t)(minute % CIVIL_SECONDS_PER_MINUTE)};
  return true;
}

bool civil_month_grid(CivilMonth month, CivilMonthGrid* out) {
  if (out == NULL || !valid_month(month)) {
    return false;
  }
  uint32_t year = month.year;
  uint32_t days = ((year - CIVIL_FIRST_YEAR) * 365U) + leaps_through(year - 1U) -
                  leaps_through(CIVIL_FIRST_YEAR - 1U);
  for (uint32_t index = 1; index < month.month; ++index) {
    days += days_in_month(year, index);
  }
  // The epoch was Thursday, the fourth day of a Monday-first week.
  *out = (CivilMonthGrid){(uint8_t)((days + 3U) % CIVIL_WEEK_DAYS),
                          (uint8_t)days_in_month(year, month.month)};
  return true;
}

bool civil_adjacent_month(CivilMonth month, bool earlier, CivilMonth* out) {
  if (out == NULL || !valid_month(month)) {
    return false;
  }
  uint32_t index = ((uint32_t)month.year * CIVIL_MONTHS) + month.month - 1U;
  index = earlier ? index - 1U : index + 1U;
  CivilMonth result = {(uint16_t)(index / CIVIL_MONTHS), (uint8_t)((index % CIVIL_MONTHS) + 1U)};
  if (!valid_month(result)) {
    return false;
  }
  *out = result;
  return true;
}

bool wall_time_at(uint64_t boot_seconds, uint64_t elapsed_ns, WallTime* out) {
  uint64_t elapsed_seconds = elapsed_ns / k_ns_per_second;
  if (out == NULL || boot_seconds > CIVIL_LAST_SECOND ||
      elapsed_seconds > CIVIL_LAST_SECOND - boot_seconds) {
    return false;
  }
  uint64_t seconds = boot_seconds + elapsed_seconds;
  WallTime sample = {.unix_minute = seconds / CIVIL_SECONDS_PER_MINUTE,
                     .next_minute_ns = UINT64_MAX};
  if (!civil_at(seconds, &sample.utc)) {
    return false;
  }
  uint64_t phase =
      ((seconds % CIVIL_SECONDS_PER_MINUTE) * k_ns_per_second) + (elapsed_ns % k_ns_per_second);
  uint64_t wait = (CIVIL_SECONDS_PER_MINUTE * k_ns_per_second) - phase;
  if (wait < UINT64_MAX - elapsed_ns) {
    sample.next_minute_ns = elapsed_ns + wait;
  }
  *out = sample;
  return true;
}

static bool leap(uint32_t year) {
  return (year % 4U == 0 && (year % 100U != 0 || year % 400U == 0)) != 0;
}

static bool valid_month(CivilMonth month) {
  return (month.year >= CIVIL_FIRST_YEAR && month.year <= CIVIL_LAST_YEAR && month.month != 0 &&
          month.month <= CIVIL_MONTHS) != 0;
}

static uint32_t days_in_month(uint32_t year, uint32_t month) {
  return (month == 2 && leap(year)) ? 29U : k_month_days[month - 1U];
}

static uint32_t leaps_through(uint32_t year) {
  return (year / 4U) - (year / 100U) + (year / 400U);
}

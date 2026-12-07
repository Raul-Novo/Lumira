// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "lumira/civil_time.h"
#include "lumira/clock_service.h"
#include "lumira/session_clock.h"

static int s_failures;

static void check(bool condition, const char* detail);
static void test_civil_dates(void);
static void test_months(void);
static void test_wall_projection(void);
static void test_session_clock(void);
static void test_clock_wire(void);

int main(void) {
  test_civil_dates();
  test_months();
  test_wall_projection();
  test_session_clock();
  test_clock_wire();
  printf("Civil UTC: %s (dates, month navigation, midnight and session source expiry)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void check(bool condition, const char* detail) {
  if (!condition) {
    fputs(detail, stderr);
    fputc('\n', stderr);
    ++s_failures;
  }
}

static void test_civil_dates(void) {
  static const struct {
    uint64_t unix_seconds;
    CivilMinute expected;
  } k_dates[] = {
      {0, {{1970, 1}, 1, 0, 0}},
      {UINT64_C(951827696), {{2000, 2}, 29, 12, 34}},
      {UINT64_C(4107542400), {{2100, 3}, 1, 0, 0}},
      {UINT64_C(13574563200), {{2400, 2}, 29, 0, 0}},
      {CIVIL_LAST_SECOND, {{9999, 12}, 31, 23, 59}},
  };
  for (size_t i = 0; i < sizeof k_dates / sizeof k_dates[0]; ++i) {
    const CivilMinute* expected = &k_dates[i].expected;
    CivilMinute date = {0};
    check((civil_at(k_dates[i].unix_seconds, &date) && date.month.year == expected->month.year &&
           date.month.month == expected->month.month && date.day == expected->day &&
           date.hour == expected->hour && date.minute == expected->minute) != 0,
          "UTC conversion disagrees with a known date");
  }
  CivilMinute preserved = {.day = 13};
  check((!civil_at(CIVIL_LAST_SECOND + 1U, &preserved) && preserved.day == 13) != 0,
        "out-of-domain UTC conversion leaves output unchanged");
}

static void test_months(void) {
  CivilMonthGrid grid = {0};
  check((civil_month_grid((CivilMonth){1970, 1}, &grid) && grid.first == 3 && grid.days == 31) != 0,
        "January 1970 starts Thursday");
  check((civil_month_grid((CivilMonth){2024, 2}, &grid) && grid.first == 3 && grid.days == 29) != 0,
        "February 2024 starts Thursday and has 29 days");
  check((civil_month_grid((CivilMonth){2020, 8}, &grid) && grid.first == 5 && grid.days == 31) != 0,
        "August 2020 spans six calendar weeks");
  check((civil_month_grid((CivilMonth){2100, 2}, &grid) && grid.days == 28) != 0,
        "2100 is not a leap year");
  check((!civil_month_grid((CivilMonth){2024, 13}, &grid) && grid.days == 28) != 0,
        "invalid month leaves grid unchanged");
  CivilMonth month = {0};
  check((civil_adjacent_month((CivilMonth){2024, 1}, true, &month) && month.year == 2023 &&
         month.month == 12) != 0,
        "previous year");
  check((civil_adjacent_month(month, false, &month) && month.year == 2024 && month.month == 1) != 0,
        "following year");
  check((!civil_adjacent_month((CivilMonth){1970, 1}, true, &month) &&
         !civil_adjacent_month((CivilMonth){9999, 12}, false, &month) && month.year == 2024 &&
         month.month == 1) != 0,
        "calendar bounds preserve output");
}

static void test_wall_projection(void) {
  const uint64_t boot = UINT64_C(1709251198);
  WallTime wall = {0};
  check((wall_time_at(boot, UINT64_C(1999999999), &wall) && wall.utc.day == 29 &&
         wall.utc.hour == 23 && wall.utc.minute == 59 &&
         wall.next_minute_ns == UINT64_C(2000000000)) != 0,
        "fractional sample before UTC midnight");
  uint64_t previous = wall.unix_minute;
  check((wall_time_at(boot, UINT64_C(2000000000), &wall) && wall.unix_minute == previous + 1 &&
         wall.utc.month.month == 3 && wall.utc.day == 1 && wall.utc.hour == 0 &&
         wall.utc.minute == 0 && wall.next_minute_ns == UINT64_C(62000000000)) != 0,
        "exact UTC midnight advances the next absolute deadline");
  check((!wall_time_at(CIVIL_LAST_SECOND, UINT64_C(1000000000), &wall) &&
         wall.unix_minute == previous + 1) != 0,
        "elapsed time cannot exceed the supported date");
  check((wall_time_at(0, UINT64_MAX, &wall) && wall.next_minute_ns == UINT64_MAX) != 0,
        "the next deadline cannot wrap the monotonic clock");
}

static void test_session_clock(void) {
  const uint64_t boot = UINT64_C(1709251198);
  const uint64_t now = UINT64_C(1000000000);
  const uint64_t expiry = UINT64_C(3500000000);
  const uint64_t different_day = UINT64_C(1709337600) / CIVIL_SECONDS_PER_MINUTE;
  const LumiraClockReport report = {different_day, UINT64_C(500000000)};
  SessionClockSample sample = {0};
  check((session_clock_accept(report, now, &sample) && sample.expires_ns == expiry) != 0,
        "clock report age uses the request stamp, including delivery latency");
  SessionClockView view = session_clock_resolve(sample, boot, now);
  check((view.source == SESSION_CLOCK_NATIVE && view.utc.month.month == 3 && view.utc.day == 2 &&
         view.unix_minute == different_day && view.deadline_ns == expiry) != 0,
        "fresh native UTC controls the calendar even when the kernel projects another day");
  view = session_clock_resolve(sample, boot, expiry);
  check((view.source == SESSION_CLOCK_KERNEL && view.utc.month.month == 3 && view.utc.day == 1 &&
         view.deadline_ns == UINT64_C(62000000000)) != 0,
        "an expired report restores the projected clock at the exact deadline");
  check((!session_clock_accept(report, expiry, &sample) &&
         !session_clock_accept((LumiraClockReport){different_day, now + 1U}, now, &sample) &&
         !session_clock_accept((LumiraClockReport){UINT64_MAX - 1U, now}, now, &sample) &&
         !session_clock_accept((LumiraClockReport){0, UINT64_MAX - 1U}, UINT64_MAX - 1U, &sample) &&
         sample.unix_minute == different_day && sample.expires_ns == expiry) != 0,
        "expired, future, out-of-range and overflowing reports preserve the current sample");
  check(
      (session_clock_accept((LumiraClockReport){LUMIRA_CLOCK_SERVICE_NO_UTC, now}, now, &sample) &&
       sample.expires_ns == 0) != 0,
      "a fresh report with no UTC revokes the native sample");
  view = session_clock_resolve(sample, LUMIRA_CLOCK_SERVICE_NO_UTC, now);
  check((view.source == SESSION_CLOCK_UNAVAILABLE && view.deadline_ns == UINT64_MAX) != 0,
        "without either source the calendar has no UTC deadline");
}

static void test_clock_wire(void) {
  // One leading byte deliberately places both fields at an unaligned address.
  static const unsigned char k_wire[] =
      {0, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0x21, 0x43, 0x65, 0x87, 0, 0, 0, 0};
  const unsigned char* payload = k_wire + 1;
  LumiraClockReport decoded = {0};
  check((session_clock_decode(payload, 16, &decoded) == SESSION_CLOCK_REPORT_TIMESTAMPED &&
         decoded.unix_minute == UINT64_C(0x12345678) &&
         decoded.requested_ns == UINT64_C(0x87654321)) != 0,
        "clock reports decode two little-endian words at unaligned addresses");
  check((session_clock_decode(payload, 15, &decoded) == SESSION_CLOCK_REPORT_INVALID &&
         decoded.requested_ns == UINT64_C(0x87654321)) != 0,
        "a truncated clock report preserves the previous output");
  check((session_clock_decode(payload, 8, &decoded) == SESSION_CLOCK_REPORT_SCALAR &&
         decoded.unix_minute == UINT64_C(0x12345678) && decoded.requested_ns == 0) != 0,
        "the older scalar report carries a minute without a freshness stamp");
}

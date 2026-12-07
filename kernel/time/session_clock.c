// SPDX-License-Identifier: MIT
#include "lumira/session_clock.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/bytes.h"
#include "lumira/civil_time.h"
#include "lumira/clock_service.h"

static const uint64_t k_sample_lifetime_ns = UINT64_C(3000000000);

static_assert((sizeof(LumiraClockReport) == 16 && offsetof(LumiraClockReport, requested_ns) == 8) !=
                  0,
              "Clock report ABI");

static bool supported_minute(uint64_t minute);

SessionClockReportFormat
session_clock_decode(const void* data, size_t bytes, LumiraClockReport* out) {
  if (data == NULL || out == NULL || (bytes != sizeof(uint64_t) && bytes != sizeof *out)) {
    return SESSION_CLOCK_REPORT_INVALID;
  }
  const unsigned char* payload = data;
  uint64_t minute = bytes_read_le(payload, sizeof minute);
  if (minute != LUMIRA_CLOCK_SERVICE_NO_UTC && !supported_minute(minute)) {
    return SESSION_CLOCK_REPORT_INVALID;
  }
  bool timestamped = (bytes == sizeof *out) != 0;
  uint64_t requested = timestamped ? bytes_read_le(payload + sizeof minute, sizeof requested) : 0;
  *out = (LumiraClockReport){minute, requested};
  return timestamped ? SESSION_CLOCK_REPORT_TIMESTAMPED : SESSION_CLOCK_REPORT_SCALAR;
}

bool session_clock_accept(LumiraClockReport report, uint64_t now_ns, SessionClockSample* out) {
  if (out == NULL || report.requested_ns > now_ns ||
      now_ns - report.requested_ns >= k_sample_lifetime_ns ||
      report.requested_ns >= UINT64_MAX - k_sample_lifetime_ns) {
    return false;
  }
  if (report.unix_minute == LUMIRA_CLOCK_SERVICE_NO_UTC) {
    *out = (SessionClockSample){0};
    return true;
  }
  if (!supported_minute(report.unix_minute)) {
    return false;
  }
  *out = (SessionClockSample){report.unix_minute, report.requested_ns + k_sample_lifetime_ns};
  return true;
}

SessionClockView
session_clock_resolve(SessionClockSample sample, uint64_t boot_seconds, uint64_t now_ns) {
  CivilMinute utc;
  if (sample.expires_ns > now_ns && supported_minute(sample.unix_minute) &&
      civil_at(sample.unix_minute * CIVIL_SECONDS_PER_MINUTE, &utc)) {
    return (SessionClockView){utc, sample.unix_minute, sample.expires_ns, SESSION_CLOCK_NATIVE};
  }
  WallTime fallback;
  if (wall_time_at(boot_seconds, now_ns, &fallback)) {
    return (SessionClockView){fallback.utc,
                              fallback.unix_minute,
                              fallback.next_minute_ns,
                              SESSION_CLOCK_KERNEL};
  }
  return (SessionClockView){.deadline_ns = UINT64_MAX};
}

static bool supported_minute(uint64_t minute) {
  return (minute <= CIVIL_LAST_SECOND / CIVIL_SECONDS_PER_MINUTE) != 0;
}

// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/civil_time.h"
#include "lumira/clock_service.h"

typedef enum SessionClockReportFormat {
  SESSION_CLOCK_REPORT_INVALID,
  SESSION_CLOCK_REPORT_SCALAR,
  SESSION_CLOCK_REPORT_TIMESTAMPED,
} SessionClockReportFormat;

typedef struct SessionClockSample {
  uint64_t unix_minute;
  uint64_t expires_ns;  // Zero means no native time is available.
} SessionClockSample;

typedef enum SessionClockSource {
  SESSION_CLOCK_UNAVAILABLE,
  SESSION_CLOCK_KERNEL,
  SESSION_CLOCK_NATIVE,
} SessionClockSource;

typedef struct SessionClockView {
  CivilMinute utc;
  uint64_t unix_minute;
  uint64_t deadline_ns;
  SessionClockSource source;
} SessionClockView;

// Decode the timestamped report or its older scalar form. Outputs are
// unchanged on malformed data. Scalar reports have no freshness guarantee.
[[nodiscard]] SessionClockReportFormat
session_clock_decode(const void* data, size_t bytes, LumiraClockReport* out);
// Accept a recent report on the system monotonic clock. NO_UTC clears the
// sample. Invalid or stale input leaves the output unchanged.
[[nodiscard]] bool
session_clock_accept(LumiraClockReport report, uint64_t now_ns, SessionClockSample* out);
// A fresh native sample supplies the displayed minute. Otherwise use the
// boot UTC seed and the monotonic clock. An out-of-range seed is unavailable.
// The deadline is absolute, or UINT64_MAX when neither source can advance.
[[nodiscard]] SessionClockView
session_clock_resolve(SessionClockSample sample, uint64_t boot_seconds, uint64_t now_ns);

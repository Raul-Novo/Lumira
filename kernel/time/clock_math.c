// SPDX-License-Identifier: MIT
#include "clock_math.h"

#include <stddef.h>
#include <stdint.h>

static const uint64_t k_femtoseconds_per_ns = UINT64_C(1000000);

bool clock_ticks_to_ns(uint64_t ticks, uint32_t period_fs, uint64_t* out_ns) {
  if (out_ns == NULL || period_fs == 0 || period_fs > CLOCK_HPET_MAX_PERIOD_FS) {
    return false;
  }
  // Divide first to keep the product within 64 bits without losing the fraction.
  uint64_t whole = ticks / k_femtoseconds_per_ns;
  uint64_t fraction = ((ticks % k_femtoseconds_per_ns) * period_fs) / k_femtoseconds_per_ns;
  if (whole > (UINT64_MAX - fraction) / period_fs) {
    return false;
  }
  *out_ns = (whole * period_fs) + fraction;
  return true;
}

bool clock_frequency_hz(uint32_t ticks, uint64_t elapsed_ns, uint32_t* out_hz) {
  if (out_hz == NULL || ticks == 0 || elapsed_ns == 0) {
    return false;
  }
  uint64_t rate = ((uint64_t)ticks * CLOCK_NANOSECONDS_PER_SECOND) / elapsed_ns;
  if (rate == 0 || rate > UINT32_MAX) {
    return false;
  }
  *out_hz = (uint32_t)rate;
  return true;
}

bool clock_interval_count(uint32_t hz, uint64_t interval_ns, uint32_t* out_count) {
  if (out_count == NULL || hz == 0 || interval_ns == 0 || interval_ns > UINT64_MAX / hz) {
    return false;
  }
  uint64_t product = interval_ns * hz;
  // Round up to avoid programming an interval shorter than requested.
  uint64_t count = (product / CLOCK_NANOSECONDS_PER_SECOND) +
                   (product % CLOCK_NANOSECONDS_PER_SECOND == 0 ? 0U : 1U);
  if (count > UINT32_MAX) {
    return false;
  }
  *out_count = (uint32_t)count;
  return true;
}

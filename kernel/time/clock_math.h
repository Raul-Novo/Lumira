// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
  CLOCK_NANOSECONDS_PER_SECOND = 1000000000,
  CLOCK_HPET_MAX_PERIOD_FS = 100000000,
};

// Pure integer conversions with unchanged output on failure.
[[nodiscard]] bool clock_ticks_to_ns(uint64_t ticks, uint32_t period_fs, uint64_t* out_ns);
[[nodiscard]] bool clock_frequency_hz(uint32_t ticks, uint64_t elapsed_ns, uint32_t* out_hz);
[[nodiscard]] bool clock_interval_count(uint32_t hz, uint64_t interval_ns, uint32_t* out_count);

// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

typedef enum ClockStatus {
  CLOCK_OK,
  CLOCK_INVALID_ARGUMENT,
  CLOCK_NOT_READY,
  CLOCK_UNSUPPORTED,
  CLOCK_SOURCE_FAILURE,
  CLOCK_OVERFLOW,
} ClockStatus;

// BSP, once, IF=0. Borrows a persistent, page-aligned, strong-UC HPET mapping.
// The ACPI block ID is checked against the hardware before changing state.
[[nodiscard]] ClockStatus clock_initialize(uintptr_t mapping, uint32_t block_id);
// Nanoseconds since initialization. After publication, any CPU can read
// with IF=0. Each CPU checks against its own previous reading. Equal values
// are allowed. Output remains unchanged on failure.
[[nodiscard]] ClockStatus clock_now_ns(uint64_t* out_ns);
// Stateless sample on any CPU after clock initialization is published.
// For calibration and interval measurement. Does not update BSP history.
[[nodiscard]] ClockStatus clock_sample_ns(uint64_t* out_ns);
[[nodiscard]] ClockStatus clock_period_fs(uint32_t* out_fs);

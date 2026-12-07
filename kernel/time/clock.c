// SPDX-License-Identifier: MIT
#include "lumira/clock.h"

#include <stddef.h>
#include <stdint.h>

#include "clock_math.h"
#include "lumira/cpu.h"
#include "lumira/hpet.h"
#include "lumira/pmm.h"

static uint32_t s_period_fs;
static uint64_t s_epoch;
// Only the corresponding CPU touches each history slot, with IF=0.
static uint64_t s_last_ticks[UINT8_MAX];

static ClockStatus sample_ns(uint64_t minimum, uint64_t* out_ns, uint64_t* out_ticks);

ClockStatus clock_initialize(uintptr_t mapping, uint32_t block_id) {
  if (mapping == 0 || mapping % PMM_PAGE_SIZE != 0 || s_period_fs != 0) {
    return CLOCK_INVALID_ARGUMENT;
  }
  uint32_t period;
  if (!hal_hpet_initialize(mapping, block_id, &period)) {
    return CLOCK_UNSUPPORTED;
  }
  if (!hal_hpet_read(&s_epoch)) {
    return CLOCK_SOURCE_FAILURE;
  }
  s_period_fs = period;
  return CLOCK_OK;
}

ClockStatus clock_now_ns(uint64_t* out_ns) {
  if (out_ns == NULL) {
    return CLOCK_INVALID_ARGUMENT;
  }
  if (s_period_fs == 0) {
    return CLOCK_NOT_READY;
  }
  uint32_t id = cpu_xapic_id();
  if (id >= UINT8_MAX) {
    return CLOCK_UNSUPPORTED;
  }
  uint64_t* last = &s_last_ticks[id];
  return sample_ns(*last < s_epoch ? s_epoch : *last, out_ns, last);
}

ClockStatus clock_sample_ns(uint64_t* out_ns) {
  uint64_t ticks;
  return sample_ns(s_epoch, out_ns, &ticks);
}

static ClockStatus sample_ns(uint64_t minimum, uint64_t* out_ns, uint64_t* out_ticks) {
  if (out_ns == NULL) {
    return CLOCK_INVALID_ARGUMENT;
  }
  if (s_period_fs == 0) {
    return CLOCK_NOT_READY;
  }
  uint64_t ticks;
  if (!hal_hpet_read(&ticks) || ticks < minimum) {
    return CLOCK_SOURCE_FAILURE;
  }
  if (!clock_ticks_to_ns(ticks - s_epoch, s_period_fs, out_ns)) {
    return CLOCK_OVERFLOW;
  }
  *out_ticks = ticks;
  return CLOCK_OK;
}

ClockStatus clock_period_fs(uint32_t* out_fs) {
  if (out_fs == NULL) {
    return CLOCK_INVALID_ARGUMENT;
  }
  if (s_period_fs == 0) {
    return CLOCK_NOT_READY;
  }
  *out_fs = s_period_fs;
  return CLOCK_OK;
}

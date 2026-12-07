// SPDX-License-Identifier: MIT
#include "lumira/timer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "clock_math.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/irq_state.h"
#include "lumira/local_timer.h"

typedef struct TimerSource {
  uint32_t divided_hz;
  bool periodic;
} TimerSource;

// Owned by the CPU with the corresponding xAPIC ID, with IF=0.
static TimerSource s_sources[UINT8_MAX];

static TimerSource* local_source(void);

bool timer_initialize(uint32_t divided_hz) {
  TimerSource* source = local_source();
  if (source == NULL || divided_hz == 0 || source->divided_hz != 0 || cpu_irq_enabled()) {
    return false;
  }
  source->divided_hz = divided_hz;
  return true;
}

bool timer_start_periodic(uint64_t period_ns, TimerTickHandler handler, void* argument) {
  TimerSource* source = local_source();
  uint32_t count;
  if (source == NULL || source->periodic || cpu_irq_enabled() ||
      !clock_interval_count(source->divided_hz, period_ns, &count) ||
      !hal_local_timer_start_periodic(count, handler, argument)) {
    return false;
  }
  source->periodic = true;
  return true;
}

bool timer_stop_periodic(void) {
  TimerSource* source = local_source();
  if (source == NULL || !source->periodic || cpu_irq_enabled()) {
    return false;
  }
  hal_local_timer_stop();
  source->periodic = false;
  return true;
}

bool timer_idle_until(uint64_t deadline_ns) {
  const TimerSource* source = local_source();
  uint64_t now;
  if (source == NULL || source->divided_hz == 0 || cpu_irq_enabled() ||
      clock_now_ns(&now) != CLOCK_OK) {
    return false;
  }
  if (deadline_ns <= now) {
    return true;
  }
  if (source->periodic) {
    cpu_irq_idle_once();
    return true;
  }
  uint64_t interval = deadline_ns - now;
  uint64_t maximum = ((uint64_t)UINT32_MAX * CLOCK_NANOSECONDS_PER_SECOND) / source->divided_hz;
  uint32_t count;
  if (!clock_interval_count(source->divided_hz, interval > maximum ? maximum : interval, &count) ||
      !hal_local_timer_start_once(count)) {
    return false;
  }
  cpu_irq_idle_once();
  // Disarm before returning ownership, even on an early wake.
  hal_local_timer_stop();
  return true;
}

static TimerSource* local_source(void) {
  uint32_t id = cpu_xapic_id();
  return id < UINT8_MAX ? &s_sources[id] : NULL;
}

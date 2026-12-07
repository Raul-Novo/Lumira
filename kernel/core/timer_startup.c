// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/smp_state.h"
#include "../time/clock_math.h"
#include "lumira/boot.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"
#include "lumira/local_timer.h"
#include "lumira/timer.h"
#include "smp_startup.h"
#include "smp_work.h"
#include "startup.h"

static const uint64_t k_interval_ns = UINT64_C(10000000);
static const uint64_t k_max_bracket_ns = UINT64_C(100000);
static const uint64_t k_max_window_ns = UINT64_C(100000000);
static bool s_calibrated;

typedef struct TimerSample {
  uint64_t time_ns;
  uint32_t remaining;
} TimerSample;

static bool sample_timer(TimerSample* out_sample);
static bool wait_for_sample(uint64_t start);
static bool measure_frequency(uint32_t* out_hz);
static bool calibrate_local(bool allow_irq, uint32_t* out_hz);
static void calibrate_ap(void* argument);

bool kernel_timer_initialize(void) {
  if (!hal_local_apic_initialize(cpu_xapic_id()) || !hal_local_timer_bind() ||
      !hal_local_timer_initialize()) {
    return false;
  }
  static const char k_phys[] = "TIMER:XAPIC:PHYS=";
  static const char k_ready[] = "TIMER:XAPIC:READY\r\n";
  diag_value(k_phys, sizeof k_phys - 1, hal_local_apic_physical());
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

bool kernel_timer_calibrate(void) {
  uint32_t rate;
  if (s_calibrated || !calibrate_local(false, &rate)) {
    return false;
  }
  s_calibrated = true;
  static const char k_rate[] = "TIMER:DIVIDED_HZ=";
  static const char k_clock_ready[] = "CLOCK:READY\r\n";
  diag_value(k_rate, sizeof k_rate - 1, rate);
  diag_write(k_clock_ready, sizeof k_clock_ready - 1);
  return true;
}

bool kernel_timer_calibrate_secondaries(void) {
  BootCpuTopology topology;
  if (!s_calibrated || cpu_irq_enabled() || !kernel_smp_copy_topology(&topology)) {
    return false;
  }
  static const char k_id[] = "TIMER:AP:ID=";
  static const char k_rate[] = "TIMER:AP:DIVIDED_HZ=";
  static const char k_failure[] = "TIMER:AP:FAIL=";
  for (size_t i = 0; i < topology.count; ++i) {
    if (i == topology.bsp_index) {
      continue;
    }
    uint32_t id = topology.lapic_ids[i];
    volatile uint32_t rate = 0;
    if (!smp_work_submit(id, calibrate_ap, (void*)&rate)) {
      return false;
    }
    while (!smp_work_collect(id)) {
      x64_cpu_relax();
    }
    if (rate == 0) {
      diag_value(k_failure, sizeof k_failure - 1, id);
      return false;
    }
    diag_value(k_id, sizeof k_id - 1, id);
    diag_value(k_rate, sizeof k_rate - 1, rate);
  }
  return true;
}

static void calibrate_ap(void* argument) {
  volatile uint32_t* result = argument;
  uint32_t rate;
  if (hal_local_timer_initialize() && calibrate_local(true, &rate)) {
    *result = rate;
  }
}

static bool calibrate_local(bool allow_irq, uint32_t* out_hz) {
  enum {
    CALIBRATION_SAMPLES = 3
  };
  if (!hal_local_timer_begin_measurement()) {
    return false;
  }
  if (allow_irq) {
    cpu_irq_enable();
  }
  uint32_t minimum = UINT32_MAX;
  uint32_t maximum = 0;
  uint64_t sum = 0;
  unsigned int samples = 0;
  for (; samples < CALIBRATION_SAMPLES; ++samples) {
    uint32_t hz;
    if (!measure_frequency(&hz)) {
      break;
    }
    minimum = hz < minimum ? hz : minimum;
    maximum = hz > maximum ? hz : maximum;
    sum += hz;
  }
  (void)cpu_irq_save();
  hal_local_timer_stop();
  if (samples != CALIBRATION_SAMPLES) {
    return false;
  }
  uint32_t median = (uint32_t)(sum - minimum - maximum);
  if (maximum - minimum > median / 10U || !timer_initialize(median)) {
    return false;
  }
  *out_hz = median;
  return true;
}

bool kernel_timer_test(void) {
  enum {
    TEST_DELIVERIES = 8,
  };
  uint64_t started;
  uint64_t initial = hal_local_timer_ticks();
  if (clock_now_ns(&started) != CLOCK_OK || !timer_start_periodic(k_interval_ns, NULL, NULL)) {
    return false;
  }
  uint64_t previous = initial;
  bool passed = true;
  for (unsigned int i = 0; i < TEST_DELIVERIES; ++i) {
    bool resumed = cpu_probe_interrupt_return();
    uint64_t current = hal_local_timer_ticks();
    if (!resumed || current == previous) {
      passed = false;
      break;
    }
    previous = current;
  }
  if (!timer_stop_periodic() || !passed) {
    return false;
  }
  uint64_t finished;
  uint64_t nominal_duration = TEST_DELIVERIES * k_interval_ns;
  if (clock_now_ns(&finished) != CLOCK_OK ||
      finished - started < nominal_duration - k_interval_ns ||
      finished - started > nominal_duration * 3U) {
    return false;
  }
  static const char k_ticks[] = "TIMER:IRQ:COUNT=";
  static const char k_elapsed[] = "TIMER:IRQ:ELAPSED_NS=";
  static const char k_return[] = "TIMER:IRQ:RETURN:OK\r\n";
  diag_value(k_ticks, sizeof k_ticks - 1, previous - initial);
  diag_value(k_elapsed, sizeof k_elapsed - 1, finished - started);
  diag_write(k_return, sizeof k_return - 1);
  return true;
}

static bool sample_timer(TimerSample* out_sample) {
  enum {
    BRACKET_ATTEMPTS = 8
  };
  for (unsigned int i = 0; i < BRACKET_ATTEMPTS; ++i) {
    uint64_t before;
    uint64_t after;
    uint32_t remaining;
    if (clock_sample_ns(&before) != CLOCK_OK || !hal_local_timer_remaining(&remaining) ||
        clock_sample_ns(&after) != CLOCK_OK || remaining == 0 || after < before) {
      return false;
    }
    // Bracket the APIC read with HPET to bound skew from device access or a pause.
    if (after - before <= k_max_bracket_ns) {
      *out_sample = (TimerSample){before + ((after - before) / 2), remaining};
      return true;
    }
  }
  return false;
}

static bool wait_for_sample(uint64_t start) {
  enum {
    HPET_POLL_BUDGET = 2000000
  };
  for (unsigned int i = 0; i < HPET_POLL_BUDGET; ++i) {
    uint64_t now;
    if (clock_sample_ns(&now) != CLOCK_OK || now < start) {
      return false;
    }
    if (now - start >= k_interval_ns) {
      return true;
    }
  }
  return false;
}

static bool measure_frequency(uint32_t* out_hz) {
  TimerSample start;
  TimerSample end;
  if (!sample_timer(&start) || !wait_for_sample(start.time_ns) || !sample_timer(&end) ||
      end.remaining >= start.remaining || end.time_ns - start.time_ns > k_max_window_ns) {
    return false;
  }
  return clock_frequency_hz(start.remaining - end.remaining, end.time_ns - start.time_ns, out_hz);
}

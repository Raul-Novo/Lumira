// SPDX-License-Identifier: MIT
#include "ap_wait_probe.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/irq_state.h"
#include "lumira/local_timer.h"
#include "lumira/scheduler.h"
#include "smp_execution_probe.h"

enum {
  AP_WAIT_STACK_BYTES = 16384,
  AP_WAIT_WORKERS = 2,
};

typedef struct ApWaitTrial {
  const SmpExecutionTarget* target;
  KernelThread* threads[AP_WAIT_WORKERS];
  uint64_t started_ticks;
  uint64_t idle_ticks;
  unsigned int woken;
  bool passed;
} ApWaitTrial;

static const uint64_t k_short_ns = UINT64_C(15000000);
static const uint64_t k_long_ns = UINT64_C(80000000);

static bool run_trial(const SmpExecutionTarget* target, uint64_t period_ns, uint64_t* out_ticks);
static void sleep_long(void* argument);
static void sleep_short(void* argument);
static void sleep_worker(ApWaitTrial* trial, uint64_t duration, unsigned int order);

bool kernel_ap_wait_probe(const SmpExecutionTarget* targets, size_t count, uint64_t period_ns) {
  if (cpu_irq_enabled() || period_ns == 0) {
    return false;
  }
  uint64_t bsp_ticks = hal_local_timer_ticks();
  for (size_t i = 0; i < count; ++i) {
    uint64_t one_shot;
    uint64_t periodic;
    if (!run_trial(&targets[i], 0, &one_shot) || !run_trial(&targets[i], period_ns, &periodic)) {
      static const char k_failure[] = "SCHEDULER:AP-WAIT:FAIL=";
      diag_value(k_failure, sizeof k_failure - 1, targets[i].id);
      return false;
    }
    static const char k_id[] = "SCHEDULER:AP-WAIT:ID=";
    static const char k_once[] = "SCHEDULER:AP-WAIT:ONESHOT_TICKS=";
    static const char k_periodic[] = "SCHEDULER:AP-WAIT:PERIODIC_TICKS=";
    diag_value(k_id, sizeof k_id - 1, targets[i].id);
    diag_value(k_once, sizeof k_once - 1, one_shot);
    diag_value(k_periodic, sizeof k_periodic - 1, periodic);
  }
  if (hal_local_timer_ticks() != bsp_ticks) {
    return false;
  }
  static const char k_ok[] = "SCHEDULER:AP-WAIT:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
  return true;
}

static bool run_trial(const SmpExecutionTarget* target, uint64_t period_ns, uint64_t* out_ticks) {
  ApWaitTrial trial = {.target = target, .passed = true};
  Scheduler* scheduler = target->scheduler;
  SchedulerBatch batch;
  // Put the longer sleeper first. Only the two sleepers can run this batch.
  if (scheduler_spawn(scheduler, AP_WAIT_STACK_BYTES, sleep_long, &trial, &trial.threads[0]) !=
          SCHEDULER_OK ||
      scheduler_spawn(scheduler, AP_WAIT_STACK_BYTES, sleep_short, &trial, &trial.threads[1]) !=
          SCHEDULER_OK ||
      scheduler_submit_secondary(scheduler, period_ns, &batch) != SCHEDULER_OK ||
      scheduler_wait_secondary(scheduler, batch) != SCHEDULER_OK || !trial.passed ||
      trial.woken != AP_WAIT_WORKERS || trial.idle_ticks < AP_WAIT_WORKERS) {
    return false;
  }
  for (size_t i = 0; i < AP_WAIT_WORKERS; ++i) {
    if (scheduler_reap(scheduler, trial.threads[i]) != SCHEDULER_OK) {
      return false;
    }
  }
  *out_ticks = trial.idle_ticks;
  return true;
}

static void sleep_long(void* argument) {
  ApWaitTrial* trial = argument;
  trial->started_ticks = hal_local_timer_ticks();
  sleep_worker(trial, k_long_ns, 1);
}

static void sleep_short(void* argument) {
  sleep_worker(argument, k_short_ns, 0);
}

static void sleep_worker(ApWaitTrial* trial, uint64_t duration, unsigned int order) {
  Scheduler* scheduler = trial->target->scheduler;
  uint64_t start;
  CpuIrqState irq = cpu_irq_save();
  ClockStatus clock_status = clock_now_ns(&start);
  uint64_t ticks = hal_local_timer_ticks();
  cpu_irq_restore(irq);
  if (!cpu_irq_enabled() || cpu_xapic_id() != trial->target->id || clock_status != CLOCK_OK ||
      duration >= SCHEDULER_NO_DEADLINE - start ||
      scheduler_wait_until(scheduler, NULL, SCHEDULER_NO_DEADLINE) != SCHEDULER_INVALID_ARGUMENT ||
      scheduler_wait_until(scheduler, NULL, 0) != SCHEDULER_OK) {
    trial->passed = false;
    return;
  }

  uint64_t deadline = start + duration;
  SchedulerStatus status = scheduler_wait_until(scheduler, NULL, deadline);
  bool resumed_with_if = cpu_irq_enabled();
  irq = cpu_irq_save();
  uint64_t now;
  uint64_t current_ticks = hal_local_timer_ticks();
  if (status != SCHEDULER_OK || !resumed_with_if || clock_now_ns(&now) != CLOCK_OK ||
      now < deadline || current_ticks == ticks || trial->woken != order) {
    trial->passed = false;
  }
  if (order == 0) {
    KernelThreadInfo info;
    // The longer sleeper must remain queued when the short timer wakes us.
    if (scheduler_thread_info(scheduler, trial->threads[0], &info) != SCHEDULER_OK ||
        info.state != THREAD_WAITING) {
      trial->passed = false;
    }
  } else {
    trial->idle_ticks = current_ticks - trial->started_ticks;
  }
  ++trial->woken;
  cpu_irq_restore(irq);
}

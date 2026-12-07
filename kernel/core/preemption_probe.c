// SPDX-License-Identifier: MIT
#include "preemption_probe.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/preemption_state_probe.h"
#include "lumira/clock.h"
#include "lumira/diagnostic.h"
#include "lumira/irq_state.h"
#include "lumira/local_timer.h"
#include "lumira/scheduler.h"

enum {
  PREEMPTION_TEST_STACK = 65536,
  PREEMPTION_MIN_SWITCHES = 4,
};

typedef struct PreemptionWorker {
  KernelThread* thread;
  const volatile uint32_t* release;
  volatile uint32_t arrived;
  uint64_t seed;
  bool passed;
} PreemptionWorker;

static const uint64_t k_sleep_ns = UINT64_C(35000000);

static bool run_trial(Scheduler* scheduler,
                      PreemptionWorker* workers,
                      volatile uint32_t* release,
                      uint64_t initial_switches);
static bool check_masked_timer(Scheduler* scheduler, uint64_t initial_switches);
static bool sleep_on_clock(Scheduler* scheduler);
static bool read_clock(uint64_t* out_now);
static bool collect(Scheduler* scheduler, const PreemptionWorker* worker);
static void busy_worker(void* argument);

bool kernel_preemption_probe(Scheduler* scheduler, uint64_t period_ns) {
  volatile uint32_t release = 0;
  PreemptionWorker workers[] = {
      {.release = &release, .seed = UINT64_C(0x400231abc7290010)},
      {.release = &release, .seed = UINT64_C(0x600345abc5582091)},
  };
  if (cpu_irq_enabled() || scheduler_stop_preemption(scheduler) != SCHEDULER_NOT_RUNNING ||
      scheduler_start_preemption(scheduler, 0) != SCHEDULER_INVALID_ARGUMENT ||
      scheduler_start_preemption(scheduler, UINT64_MAX) != SCHEDULER_TIMER_UNAVAILABLE ||
      scheduler_spawn(scheduler,
                      PREEMPTION_TEST_STACK,
                      busy_worker,
                      &workers[0],
                      &workers[0].thread) != SCHEDULER_OK ||
      scheduler_spawn(scheduler,
                      PREEMPTION_TEST_STACK,
                      busy_worker,
                      &workers[1],
                      &workers[1].thread) != SCHEDULER_OK ||
      scheduler_start_preemption(scheduler, period_ns) != SCHEDULER_OK ||
      scheduler_start_preemption(scheduler, period_ns) != SCHEDULER_IN_USE || cpu_irq_enabled()) {
    return false;
  }
  uint64_t initial_switches;
  if (scheduler_preemption_count(scheduler, &initial_switches) != SCHEDULER_OK ||
      !check_masked_timer(scheduler, initial_switches) || workers[0].arrived != 0 ||
      workers[1].arrived != 0) {
    return false;
  }
  static const char k_masked[] = "SCHEDULER:PREEMPT:MASKED:OK\r\n";
  diag_write(k_masked, sizeof k_masked - 1);
  cpu_irq_enable();
  bool passed = run_trial(scheduler, workers, &release, initial_switches);
  (void)cpu_irq_save();
  return (scheduler_stop_preemption(scheduler) == SCHEDULER_OK && passed) != 0;
}

static bool run_trial(Scheduler* scheduler,
                      PreemptionWorker* workers,
                      volatile uint32_t* release,
                      uint64_t initial_switches) {
  // The BSP and both workers are runnable. Every arrival before release
  // requires an IRQ switch: none of the three threads has called yield.
  while (workers[0].arrived == 0 || workers[1].arrived == 0) {
  }
  uint64_t before_sleep;
  uint64_t after_sleep;
  if (scheduler_preemption_count(scheduler, &before_sleep) != SCHEDULER_OK ||
      before_sleep - initial_switches < 3 || !sleep_on_clock(scheduler) ||
      scheduler_preemption_count(scheduler, &after_sleep) != SCHEDULER_OK ||
      after_sleep == before_sleep) {
    return false;
  }
  // The deadline readied the BSP while the workers were still spinning.
  *release = 1;
  if (!collect(scheduler, &workers[0]) || !collect(scheduler, &workers[1])) {
    return false;
  }
  uint64_t switches;
  uint64_t after_idle;
  uint64_t ticks = hal_local_timer_ticks();
  // With the BSP as the only thread, the periodic source wakes idle without
  // switching away from a WAITING stack or trying to arm a second timer.
  if (scheduler_preemption_count(scheduler, &switches) != SCHEDULER_OK ||
      switches - initial_switches < PREEMPTION_MIN_SWITCHES || !sleep_on_clock(scheduler) ||
      hal_local_timer_ticks() == ticks ||
      scheduler_preemption_count(scheduler, &after_idle) != SCHEDULER_OK ||
      after_idle != switches) {
    return false;
  }
  static const char k_switches[] = "SCHEDULER:PREEMPT:SWITCHES=";
  static const char k_deadline[] = "SCHEDULER:PREEMPT:DEADLINE:OK\r\n";
  diag_value(k_switches, sizeof k_switches - 1, switches - initial_switches);
  diag_write(k_deadline, sizeof k_deadline - 1);
  return true;
}

static bool check_masked_timer(Scheduler* scheduler, uint64_t initial_switches) {
  uint64_t start;
  uint64_t now;
  uint64_t switches;
  uint64_t ticks = hal_local_timer_ticks();
  if (clock_now_ns(&start) != CLOCK_OK) {
    return false;
  }
  // Leave IF clear across several nominal periods. A pending timer IRQ may
  // accumulate, but neither a delivery nor a rotation can occur yet.
  do {
    if (clock_now_ns(&now) != CLOCK_OK) {
      return false;
    }
  } while (now - start < k_sleep_ns);
  return (hal_local_timer_ticks() == ticks &&
          scheduler_preemption_count(scheduler, &switches) == SCHEDULER_OK &&
          switches == initial_switches && !cpu_irq_enabled()) != 0;
}

static bool sleep_on_clock(Scheduler* scheduler) {
  uint64_t start;
  uint64_t finish;
  if (!read_clock(&start) || k_sleep_ns >= SCHEDULER_NO_DEADLINE - start) {
    return false;
  }
  uint64_t deadline = start + k_sleep_ns;
  return (scheduler_wait_until(scheduler, NULL, deadline) == SCHEDULER_OK && cpu_irq_enabled() &&
          read_clock(&finish) && finish >= deadline) != 0;
}

static bool read_clock(uint64_t* out_now) {
  CpuIrqState irq = cpu_irq_save();
  ClockStatus status = clock_now_ns(out_now);
  cpu_irq_restore(irq);
  return status == CLOCK_OK;
}

static bool collect(Scheduler* scheduler, const PreemptionWorker* worker) {
  KernelThreadInfo info;
  do {
    if (scheduler_thread_info(scheduler, worker->thread, &info) != SCHEDULER_OK) {
      return false;
    }
  } while (info.state != THREAD_FINISHED);
  return (worker->passed && scheduler_reap(scheduler, worker->thread) == SCHEDULER_OK) != 0;
}

static void busy_worker(void* argument) {
  PreemptionWorker* worker = argument;
  worker->passed = x64_preemption_probe(&worker->arrived, worker->release, worker->seed) != 0;
}

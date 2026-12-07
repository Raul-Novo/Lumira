// SPDX-License-Identifier: MIT
#include "ap_preemption_probe.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/preemption_state_probe.h"
#include "../arch/x86_64/smp_state.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/local_timer.h"
#include "lumira/scheduler.h"
#include "smp_execution_probe.h"

enum {
  PROBE_PARALLEL_APS = 2,
  PROBE_WORKERS = 2,
  PROBE_STACK_BYTES = 16384,
  PROBE_MIN_SWITCHES = 2,
  PROBE_HOLD_PERIODS = 3,
};

typedef struct ApWorker {
  KernelThread* thread;
  const uint32_t* release;
  uint64_t seed;
  uint32_t cpu;
  uint32_t arrived;
  bool passed;
} ApWorker;

typedef struct ApTrial {
  ApWorker workers[PROBE_WORKERS];
  const SmpExecutionTarget* target;
  SchedulerBatch batch;
  uint64_t switches_before;
} ApTrial;

static void run_group(const SmpExecutionTarget* targets, size_t count, uint64_t period_ns);
static void
prepare_trial(ApTrial* trial, const SmpExecutionTarget* target, const uint32_t* release);
static void verify_rejected_period(const ApTrial* trial);
static void wait_for_ticks(const ApTrial* trials, size_t count, uint64_t hold_ns);
static void finish_trial(const ApTrial* trial);
static void run_worker(void* argument);
[[noreturn]] static void fail(const char* reason, size_t length, uint32_t id);

bool kernel_ap_preemption_probe(const SmpExecutionTarget* targets,
                                size_t count,
                                uint64_t period_ns) {
  if (cpu_irq_enabled() || period_ns == 0 || period_ns > UINT64_MAX / PROBE_HOLD_PERIODS) {
    return false;
  }
  const uint64_t ticks = hal_local_timer_ticks();
  for (size_t i = 0; i < count; i += PROBE_PARALLEL_APS) {
    size_t remaining = count - i;
    run_group(&targets[i],
              remaining < PROBE_PARALLEL_APS ? remaining : PROBE_PARALLEL_APS,
              period_ns);
  }
  if (hal_local_timer_ticks() != ticks) {
    return false;
  }
  static const char k_ready[] = "SCHEDULER:AP-TICK:OK\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

static void run_group(const SmpExecutionTarget* targets, size_t count, uint64_t period_ns) {
  ApTrial trials[PROBE_PARALLEL_APS] = {0};
  uint32_t release = 0;
  // Keep this frame live on any fatal error until all workers are collected.
  for (size_t i = 0; i < count; ++i) {
    prepare_trial(&trials[i], &targets[i], &release);
    verify_rejected_period(&trials[i]);
    if (scheduler_submit_secondary(targets[i].scheduler, period_ns, &trials[i].batch) !=
        SCHEDULER_OK) {
      static const char k_submit[] = "SCHEDULER:AP-TICK:FAIL:SUBMIT=";
      fail(k_submit, sizeof k_submit - 1, targets[i].id);
    }
  }
  wait_for_ticks(trials, count, period_ns * PROBE_HOLD_PERIODS);
  x64_ap_store_state(&release, 1);
  for (size_t i = count; i > 0; --i) {
    finish_trial(&trials[i - 1]);
  }
}

static void
prepare_trial(ApTrial* trial, const SmpExecutionTarget* target, const uint32_t* release) {
  trial->target = target;
  static const char k_prepare[] = "SCHEDULER:AP-TICK:FAIL:PREPARE=";
  if (scheduler_preemption_count(target->scheduler, &trial->switches_before) != SCHEDULER_OK) {
    fail(k_prepare, sizeof k_prepare - 1, target->id);
  }
  for (size_t i = 0; i < PROBE_WORKERS; ++i) {
    ApWorker* worker = &trial->workers[i];
    *worker =
        (ApWorker){.release = release, .seed = UINT64_C(0x400231abc7290010) + i, .cpu = target->id};
    if (scheduler_spawn(target->scheduler,
                        PROBE_STACK_BYTES,
                        run_worker,
                        worker,
                        &worker->thread) != SCHEDULER_OK) {
      fail(k_prepare, sizeof k_prepare - 1, target->id);
    }
  }
}

static void verify_rejected_period(const ApTrial* trial) {
  const SmpExecutionTarget* target = trial->target;
  SchedulerBatch rejected;
  static const char k_period[] = "SCHEDULER:AP-TICK:FAIL:PERIOD=";
  if (scheduler_submit_secondary(target->scheduler, UINT64_MAX, &rejected) != SCHEDULER_OK ||
      scheduler_wait_secondary(target->scheduler, rejected) != SCHEDULER_TIMER_UNAVAILABLE) {
    fail(k_period, sizeof k_period - 1, target->id);
  }
  for (size_t i = 0; i < PROBE_WORKERS; ++i) {
    KernelThreadInfo info;
    if (scheduler_thread_info(target->scheduler, trial->workers[i].thread, &info) != SCHEDULER_OK ||
        info.state != THREAD_READY || x64_ap_load_state(&trial->workers[i].arrived) != 0) {
      fail(k_period, sizeof k_period - 1, target->id);
    }
  }
}

static void wait_for_ticks(const ApTrial* trials, size_t count, uint64_t hold_ns) {
  for (size_t i = 0; i < count; ++i) {
    const ApTrial* trial = &trials[i];
    // Neither worker calls yield. Arrival by both requires a timer switch.
    while (x64_ap_load_state(&trial->workers[0].arrived) == 0 ||
           x64_ap_load_state(&trial->workers[1].arrived) == 0) {
      if (scheduler_collect_secondary(trial->target->scheduler, trial->batch) != SCHEDULER_IN_USE) {
        static const char k_arrival[] = "SCHEDULER:AP-TICK:FAIL:ARRIVAL=";
        fail(k_arrival, sizeof k_arrival - 1, trial->target->id);
      }
      x64_cpu_relax();
    }
  }
  // Leave the registers live through additional hardware ticks on both CPUs.
  uint64_t start;
  uint64_t now;
  static const char k_clock[] = "SCHEDULER:AP-TICK:FAIL:CLOCK=";
  if (clock_now_ns(&start) != CLOCK_OK) {
    fail(k_clock, sizeof k_clock - 1, trials[0].target->id);
  }
  do {
    x64_cpu_relax();
    if (clock_now_ns(&now) != CLOCK_OK) {
      fail(k_clock, sizeof k_clock - 1, trials[0].target->id);
    }
  } while (now - start < hold_ns);
}

static void finish_trial(const ApTrial* trial) {
  const SmpExecutionTarget* target = trial->target;
  static const char k_switch[] = "SCHEDULER:AP-TICK:FAIL:SWITCH=";
  uint64_t switches;
  if (scheduler_wait_secondary(target->scheduler, trial->batch) != SCHEDULER_OK ||
      scheduler_preemption_count(target->scheduler, &switches) != SCHEDULER_OK ||
      switches - trial->switches_before < PROBE_MIN_SWITCHES) {
    fail(k_switch, sizeof k_switch - 1, target->id);
  }
  for (size_t i = 0; i < PROBE_WORKERS; ++i) {
    const ApWorker* worker = &trial->workers[i];
    if (!worker->passed || scheduler_reap(target->scheduler, worker->thread) != SCHEDULER_OK) {
      fail(k_switch, sizeof k_switch - 1, target->id);
    }
  }
  static const char k_id[] = "SCHEDULER:AP-TICK:ID=";
  static const char k_switches[] = "SCHEDULER:AP-TICK:SWITCHES=";
  diag_value(k_id, sizeof k_id - 1, target->id);
  diag_value(k_switches, sizeof k_switches - 1, switches - trial->switches_before);
}

static void run_worker(void* argument) {
  ApWorker* worker = argument;
  if (cpu_xapic_id() == worker->cpu && cpu_irq_enabled()) {
    worker->passed = x64_preemption_probe(&worker->arrived, worker->release, worker->seed) != 0;
  }
}

static void fail(const char* reason, size_t length, uint32_t id) {
  diag_value(reason, length, id);
  hal_halt();
}

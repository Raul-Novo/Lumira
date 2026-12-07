// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/context_probe.h"
#include "ap_preemption_probe.h"
#include "ap_wait_probe.h"
#include "breakpoint_probe.h"
#include "clock_service_startup.h"
#include "event_probe.h"
#include "lumira/boot.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/heap.h"
#include "lumira/irq_state.h"
#include "lumira/pmm.h"
#include "lumira/scheduler.h"
#include "lumira/user_image.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "preemption_probe.h"
#include "smp_execution_probe.h"
#include "smp_startup.h"
#include "smp_work.h"
#include "startup.h"
#include "wait_probe.h"

enum {
  EXECUTION_TEST_THREADS = 2,
  EXECUTION_TEST_ROUNDS = 6,
  EXECUTION_TEST_STACK = 65536,
  EXECUTION_SECONDARY_STACK = 16384,
};

typedef struct ExecutionResources {
  Scheduler* scheduler;
  VmArena* arena;
  KernelHeap* heap;
  Pmm* physical;
  Vmm* virtual_memory;
} ExecutionResources;

typedef struct ExecutionSnapshot {
  PmmStats physical;
  VmmStats virtual_memory;
  VmArenaStats arena;
  HeapStats heap;
} ExecutionSnapshot;

typedef struct Trial {
  SmpExecutionTarget queue;
  unsigned int visits;
  bool secondary;
  bool passed;
} Trial;

typedef struct Worker {
  Trial* trial;
  KernelThread* thread;
  KernelThreadInfo stack;
  unsigned int ordinal;
  uint64_t seed;
} Worker;

static ExecutionResources s_execution;
static SmpExecutionTarget s_secondary[BOOT_MAX_CPUS - 1];
static size_t s_secondary_count;
static bool s_smp_initialized;
static const uint64_t k_scheduler_period_ns = UINT64_C(10000000);

static bool snapshot(ExecutionSnapshot* out_snapshot);
static bool same_resources(const ExecutionSnapshot* before, const ExecutionSnapshot* after);
static bool start_worker(Worker* worker, size_t stack_size);
static bool prepare_trial(Trial* trial, Worker* workers, size_t stack_size);
static bool finish_worker(const Worker* worker);
static bool test_threads(void);
static bool test_secondary_threads(SmpExecutionTarget queue);
static bool test_spawn_rollback(void);
static void run_worker(void* argument);

bool kernel_execution_initialize(VmArena* arena,
                                 KernelHeap* heap,
                                 Pmm* physical,
                                 Vmm* virtual_memory) {
  Scheduler* scheduler;
  SchedulerStatus status = scheduler_initialize(arena, heap, &scheduler);
  if (status != SCHEDULER_OK) {
    static const char k_error[] = "SCHEDULER:INIT:FAIL=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)status);
    return false;
  }
  s_execution = (ExecutionResources){scheduler, arena, heap, physical, virtual_memory};
  static const char k_ready[] = "SCHEDULER:READY\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

Scheduler* kernel_scheduler_get(void) {
  return s_execution.scheduler;
}

void kernel_schedule_clock_service(uint64_t direct_map) {
  const UserImageMemory memory = {s_execution.heap,
                                  s_execution.physical,
                                  s_execution.virtual_memory,
                                  direct_map};
  kernel_clock_service_schedule(s_execution.scheduler, s_execution.arena, &memory);
}

bool kernel_execution_smp_initialize(void) {
  BootCpuTopology topology;
  if (s_execution.scheduler == NULL || s_smp_initialized || cpu_irq_enabled() ||
      !kernel_smp_copy_topology(&topology)) {
    return false;
  }
  const SchedulerProcessorWork work = {smp_work_submit, smp_work_collect};
  for (size_t i = 0; i < topology.count; ++i) {
    if (i == topology.bsp_index) {
      continue;
    }
    uint32_t id = topology.lapic_ids[i];
    Scheduler* scheduler;
    if (scheduler_enable_secondary(s_execution.scheduler, id, work, &scheduler) != SCHEDULER_OK) {
      return false;
    }
    s_secondary[s_secondary_count++] = (SmpExecutionTarget){scheduler, id};
  }
  s_smp_initialized = true;
  static const char k_ready[] = "SCHEDULER:PINNED:CPUS=";
  diag_value(k_ready, sizeof k_ready - 1, s_secondary_count);
  return true;
}

bool kernel_execution_test(void) {
  if (s_execution.scheduler == NULL || cpu_irq_enabled() || x64_irq_mask_probe() == 0 ||
      cpu_irq_enabled()) {
    return false;
  }
  static const char k_mask[] = "IRQ:MASK:OK\r\n";
  diag_write(k_mask, sizeof k_mask - 1);
  ExecutionSnapshot before;
  ExecutionSnapshot after;
  if (!test_spawn_rollback() || !snapshot(&before) || !test_threads() || !snapshot(&after) ||
      !same_resources(&before, &after)) {
    return false;
  }
  static const char k_breakpoint[] = "TRAP:BREAKPOINT:BSP:OK\r\n";
  diag_write(k_breakpoint, sizeof k_breakpoint - 1);
  static const char k_yields[] = "SCHEDULER:WORKER_YIELDS=";
  static const char k_switch[] = "SCHEDULER:SWITCH:OK\r\n";
  diag_value(k_yields,
             sizeof k_yields - 1,
             (uint64_t)EXECUTION_TEST_THREADS * EXECUTION_TEST_ROUNDS);
  diag_write(k_switch, sizeof k_switch - 1);
  return true;
}

bool kernel_execution_smp_test(void) {
  ExecutionSnapshot before;
  ExecutionSnapshot after;
  if (!s_smp_initialized || !snapshot(&before)) {
    return false;
  }
  for (size_t i = 0; i < s_secondary_count; ++i) {
    SmpExecutionTarget queue = s_secondary[i];
    if (!test_secondary_threads(queue)) {
      static const char k_failed[] = "SCHEDULER:PINNED:FAIL:CPU=";
      diag_value(k_failed, sizeof k_failed - 1, queue.id);
      return false;
    }
    static const char k_breakpoint[] = "TRAP:BREAKPOINT:AP=";
    diag_value(k_breakpoint, sizeof k_breakpoint - 1, queue.id);
    static const char k_cpu[] = "SCHEDULER:PINNED:CPU=";
    diag_value(k_cpu, sizeof k_cpu - 1, queue.id);
  }
  if (s_secondary_count != 0) {
    // A second batch on the first AP exercises reuse of its queue and mailbox.
    if (!test_secondary_threads(s_secondary[0])) {
      return false;
    }
    static const char k_reused[] = "SCHEDULER:PINNED:REUSED\r\n";
    diag_write(k_reused, sizeof k_reused - 1);
  }
  if (!kernel_smp_execution_probe(s_execution.virtual_memory,
                                  s_execution.arena,
                                  s_secondary,
                                  s_secondary_count) ||
      !snapshot(&after) || !same_resources(&before, &after)) {
    return false;
  }
  static const char k_ok[] = "SCHEDULER:PINNED:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
  return true;
}

bool kernel_wait_test(void) {
  ExecutionSnapshot before;
  ExecutionSnapshot after;
  if (!snapshot(&before) || !kernel_wait_probe(s_execution.scheduler) ||
      !kernel_ap_wait_probe(s_secondary, s_secondary_count, k_scheduler_period_ns) ||
      !kernel_event_probe(s_execution.scheduler, s_secondary, s_secondary_count) ||
      !snapshot(&after) || !same_resources(&before, &after)) {
    return false;
  }
  static const char k_reclaimed[] = "SCHEDULER:WAIT:RECLAIMED:OK\r\n";
  diag_write(k_reclaimed, sizeof k_reclaimed - 1);
  return true;
}

bool kernel_preemption_start(void) {
  if (scheduler_start_preemption(s_execution.scheduler, k_scheduler_period_ns) != SCHEDULER_OK) {
    return false;
  }
  static const char k_ready[] = "SCHEDULER:PREEMPT:READY\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

bool kernel_preemption_test(void) {
  ExecutionSnapshot before;
  ExecutionSnapshot after;
  if (!snapshot(&before) ||
      !kernel_preemption_probe(s_execution.scheduler, k_scheduler_period_ns) ||
      !kernel_ap_preemption_probe(s_secondary, s_secondary_count, k_scheduler_period_ns) ||
      cpu_irq_enabled() || !snapshot(&after) || !same_resources(&before, &after)) {
    return false;
  }
  static const char k_pass[] = "SCHEDULER:PREEMPT:OK\r\n";
  diag_write(k_pass, sizeof k_pass - 1);
  return true;
}

static bool snapshot(ExecutionSnapshot* out_snapshot) {
  return (pmm_get_stats(s_execution.physical, &out_snapshot->physical) == PMM_OK &&
          pmm_check(s_execution.physical) == PMM_OK &&
          vmm_get_stats(s_execution.virtual_memory, &out_snapshot->virtual_memory) == VMM_OK &&
          vm_arena_get_stats(s_execution.arena, &out_snapshot->arena) == VM_ARENA_OK &&
          heap_get_stats(s_execution.heap, &out_snapshot->heap) == HEAP_OK) != 0;
}

static bool same_resources(const ExecutionSnapshot* before, const ExecutionSnapshot* after) {
  return (after->physical.free_pages == before->physical.free_pages &&
          after->virtual_memory.table_pages == before->virtual_memory.table_pages &&
          after->virtual_memory.mapped_pages == before->virtual_memory.mapped_pages &&
          after->arena.committed_pages == before->arena.committed_pages &&
          after->arena.reserved_pages == before->arena.reserved_pages &&
          after->arena.allocations == before->arena.allocations &&
          after->arena.metadata_pages == before->arena.metadata_pages &&
          after->heap.allocations == before->heap.allocations &&
          after->heap.backing_bytes == before->heap.backing_bytes &&
          after->heap.metadata_bytes == before->heap.metadata_bytes) != 0;
}

static bool start_worker(Worker* worker, size_t stack_size) {
  Scheduler* scheduler = worker->trial->queue.scheduler;
  if (scheduler_spawn(scheduler, stack_size, run_worker, worker, &worker->thread) != SCHEDULER_OK ||
      scheduler_thread_info(scheduler, worker->thread, &worker->stack) != SCHEDULER_OK ||
      worker->stack.state != THREAD_READY || worker->stack.stack_bytes != stack_size ||
      scheduler_reap(scheduler, worker->thread) != SCHEDULER_IN_USE) {
    return false;
  }
  uint64_t base = worker->stack.stack_base;
  uint64_t end = base + worker->stack.stack_bytes;
  VmmMapping mapping;
  return (vmm_query(s_execution.virtual_memory, base - 1, &mapping) == VMM_NOT_MAPPED &&
          vmm_query(s_execution.virtual_memory, end, &mapping) == VMM_NOT_MAPPED &&
          vmm_query(s_execution.virtual_memory, base, &mapping) == VMM_OK &&
          mapping.access == VMM_READ_WRITE &&
          vmm_query(s_execution.virtual_memory, end - 1, &mapping) == VMM_OK &&
          mapping.access == VMM_READ_WRITE) != 0;
}

static bool finish_worker(const Worker* worker) {
  Scheduler* scheduler = worker->trial->queue.scheduler;
  KernelThreadInfo status;
  VmmMapping mapping;
  return (scheduler_thread_info(scheduler, worker->thread, &status) == SCHEDULER_OK &&
          status.state == THREAD_FINISHED &&
          scheduler_reap(scheduler, worker->thread) == SCHEDULER_OK &&
          vmm_query(s_execution.virtual_memory, worker->stack.stack_base, &mapping) ==
              VMM_NOT_MAPPED &&
          vmm_query(s_execution.virtual_memory,
                    worker->stack.stack_base + worker->stack.stack_bytes - 1,
                    &mapping) == VMM_NOT_MAPPED) != 0;
}

static bool prepare_trial(Trial* trial, Worker* workers, size_t stack_size) {
  for (unsigned int i = 0; i < EXECUTION_TEST_THREADS; ++i) {
    uint64_t offset = trial->secondary ? (2U * i) + 1U : i;
    workers[i] =
        (Worker){.trial = trial, .ordinal = i, .seed = UINT64_C(0x7885234a7de23000) + offset};
    if (!start_worker(&workers[i], stack_size)) {
      return false;
    }
  }
  return workers[0].stack.stack_base != workers[1].stack.stack_base;
}

static bool test_threads(void) {
  Trial trial = {.queue = {s_execution.scheduler, cpu_xapic_id()}, .passed = true};
  Worker workers[EXECUTION_TEST_THREADS];
  if (!prepare_trial(&trial, workers, EXECUTION_TEST_STACK)) {
    return false;
  }
  for (unsigned int round = 1; round <= EXECUTION_TEST_ROUNDS; ++round) {
    if (scheduler_yield(s_execution.scheduler) != SCHEDULER_OK || !trial.passed ||
        trial.visits != round * EXECUTION_TEST_THREADS || cpu_irq_enabled()) {
      return false;
    }
  }
  // Resume the final yield, then let both entries return through the trampoline.
  return (scheduler_yield(s_execution.scheduler) == SCHEDULER_OK && trial.passed &&
          finish_worker(&workers[0]) && finish_worker(&workers[1]) &&
          scheduler_yield(s_execution.scheduler) == SCHEDULER_OK && !cpu_irq_enabled()) != 0;
}

static bool test_secondary_threads(SmpExecutionTarget queue) {
  Trial trial = {.queue = queue, .secondary = true, .passed = true};
  Worker workers[EXECUTION_TEST_THREADS];
  SchedulerBatch batch = 0;
  return (scheduler_yield(queue.scheduler) == SCHEDULER_INVALID_ARGUMENT &&
          prepare_trial(&trial, workers, EXECUTION_SECONDARY_STACK) &&
          scheduler_submit_secondary(queue.scheduler, 0, &batch) == SCHEDULER_OK &&
          scheduler_wait_secondary(queue.scheduler, batch) == SCHEDULER_OK && !cpu_irq_enabled() &&
          trial.passed && trial.visits == EXECUTION_TEST_THREADS * EXECUTION_TEST_ROUNDS &&
          scheduler_collect_secondary(queue.scheduler, batch) == SCHEDULER_INVALID_BATCH &&
          finish_worker(&workers[0]) && finish_worker(&workers[1]) &&
          scheduler_submit_secondary(queue.scheduler, 0, &batch) == SCHEDULER_NOT_RUNNING) != 0;
}

static bool test_spawn_rollback(void) {
  ExecutionSnapshot before;
  ExecutionSnapshot after;
  KernelThread* thread = NULL;
  Scheduler* scheduler = s_execution.scheduler;
  // The metadata allocation can succeed, but the stack cannot fit in the arena.
  // A failed spawn must publish no handle and restore all allocator counters.
  if (!snapshot(&before) ||
      scheduler_spawn(scheduler, SIZE_MAX, run_worker, NULL, &thread) !=
          SCHEDULER_NO_VIRTUAL_SPACE ||
      thread != NULL || !snapshot(&after) || !same_resources(&before, &after)) {
    return false;
  }
  static const char k_rollback[] = "SCHEDULER:SPAWN:ROLLBACK:OK\r\n";
  diag_write(k_rollback, sizeof k_rollback - 1);
  return true;
}

static void run_worker(void* argument) {
  Worker* worker = argument;
  Trial* trial = worker->trial;
  Scheduler* scheduler = trial->queue.scheduler;
  SchedulerStatus reap_status = trial->secondary ? SCHEDULER_INVALID_ARGUMENT : SCHEDULER_IN_USE;
  volatile uint64_t canary = worker->seed;
  uintptr_t local = (uintptr_t)&canary;
  KernelThreadInfo state;
  if (local < worker->stack.stack_base ||
      local - worker->stack.stack_base >= worker->stack.stack_bytes ||
      cpu_irq_enabled() != trial->secondary || cpu_xapic_id() != trial->queue.id ||
      scheduler_thread_info(scheduler, worker->thread, &state) != SCHEDULER_OK ||
      state.state != THREAD_RUNNING || scheduler_reap(scheduler, worker->thread) != reap_status ||
      (trial->secondary && scheduler_yield(s_execution.scheduler) != SCHEDULER_INVALID_ARGUMENT)) {
    worker->trial->passed = false;
    return;
  }
  if (worker->ordinal == 0 && !kernel_breakpoint_probe_run()) {
    trial->passed = false;
    return;
  }
  for (unsigned int i = 0; i < EXECUTION_TEST_ROUNDS; ++i) {
    if (trial->visits != (i * EXECUTION_TEST_THREADS) + worker->ordinal) {
      trial->passed = false;
      return;
    }
    ++trial->visits;
    CpuIrqState irq = cpu_irq_save();
    unsigned int restored = x64_context_probe(scheduler, worker->seed);
    cpu_irq_restore(irq);
    if (restored == 0 || canary != worker->seed || cpu_irq_enabled() != trial->secondary ||
        cpu_xapic_id() != trial->queue.id) {
      worker->trial->passed = false;
      return;
    }
  }
}

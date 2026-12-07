// SPDX-License-Identifier: MIT
#include "smp_execution_probe.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/smp_state.h"
#include "address_windows.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/pmm.h"
#include "lumira/scheduler.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "smp_tlb.h"

enum {
  PROBE_APS = 2,
  PROBE_STACK_BYTES = 16384,
};

typedef enum ProbePhase {
  PROBE_START,
  PROBE_WARM,
  PROBE_RESUME,
  PROBE_FAILED,
} ProbePhase;

typedef struct OverlapProbe {
  const SmpExecutionTarget* target;
  KernelThread* thread;
  SchedulerBatch batch;
  volatile uint64_t observed;
  uint32_t phase;
} OverlapProbe;

// Dedicated test VA, outside every memory arena and device window.
static const uint64_t k_alias = KERNEL_WINDOW_SMP_TEST;
static const uint64_t k_first = UINT64_C(0x13579bdf2468ace0);
static const uint64_t k_second = UINT64_C(0x9abcdef012345678);
static const uint64_t k_retired = UINT64_C(0xfeed16deadbeef00);

static bool map_probe_pages(Vmm* vmm, VmRegion backing, uint64_t* out_second);
static bool probe_owned(const OverlapProbe* probe);
static void run_probe(void* argument);
static void start_probe(OverlapProbe* probe);
static void wait_warm(const OverlapProbe* probe);
static void finish_probe(OverlapProbe* probe);
static void report(size_t active, uint64_t acks);
[[noreturn]] static void fail(const char* reason, size_t length, uint64_t detail);

bool kernel_smp_execution_probe(Vmm* vmm,
                                VmArena* arena,
                                const SmpExecutionTarget* targets,
                                size_t count) {
  if (count == 0) {
    report(0, 0);
    return true;
  }
  VmRegion backing;
  uint64_t second;
  if (vm_arena_allocate(arena, (size_t)2 * PMM_PAGE_SIZE, &backing) != VM_ARENA_OK ||
      !map_probe_pages(vmm, backing, &second)) {
    return false;  // The smoke boot terminates without publishing any probe.
  }

  OverlapProbe probes[PROBE_APS] = {0};
  size_t active = count < PROBE_APS ? count : PROBE_APS;
  for (size_t i = 0; i < active; ++i) {
    probes[i].target = &targets[i];
    start_probe(&probes[i]);
  }
  // After submission the APs borrow this frame. Failures below stop the BSP
  // on this stack until every submitted batch has been collected.
  static const char k_owner[] = "SCHEDULER:ASYNC:FAIL:OWNER=";
  for (size_t i = 0; i < active; ++i) {
    wait_warm(&probes[i]);
    if (!probe_owned(&probes[i])) {
      fail(k_owner, sizeof k_owner - 1, targets[i].id);
    }
  }
  if (active == PROBE_APS && scheduler_collect_secondary(targets[0].scheduler, probes[1].batch) !=
                                 SCHEDULER_INVALID_BATCH) {
    fail(k_owner, sizeof k_owner - 1, targets[0].id);
  }

  // Both workers stay on their guarded stacks until the BSP publishes RESUME.
  // They must service the shootdown there while keeping the old TLB translation
  // resident until INVLPG executes.
  uint64_t before = smp_tlb_receipts();
  if (vmm_unmap(vmm, k_alias) != VMM_OK || smp_tlb_receipts() - before != count ||
      vmm_map(vmm, k_alias, second, VMM_READ_ONLY) != VMM_OK) {
    static const char k_mapping[] = "SCHEDULER:ASYNC:FAIL:MAPPING=";
    fail(k_mapping, sizeof k_mapping - 1, k_alias);
  }
  *(volatile uint64_t*)(uintptr_t)backing.address = k_retired;
  for (size_t i = 0; i < active; ++i) {
    x64_ap_store_state(&probes[i].phase, PROBE_RESUME);
  }
  // Collect in reverse order to exercise independent per-AP receipts.
  for (size_t i = active; i > 0; --i) {
    finish_probe(&probes[i - 1]);
  }

  if (vmm_unmap(vmm, k_alias) != VMM_OK || vmm_unmap(vmm, k_alias + PMM_PAGE_SIZE) != VMM_OK ||
      vm_arena_free(arena, backing) != VM_ARENA_OK) {
    return false;
  }
  report(active, count);
  return true;
}

static bool map_probe_pages(Vmm* vmm, VmRegion backing, uint64_t* out_second) {
  VmmMapping first;
  VmmMapping second;
  const uint64_t next = backing.address + PMM_PAGE_SIZE;
  if (vmm_query(vmm, backing.address, &first) != VMM_OK ||
      vmm_query(vmm, next, &second) != VMM_OK || first.physical == second.physical) {
    return false;
  }
  *(volatile uint64_t*)(uintptr_t)backing.address = k_first;
  *(volatile uint64_t*)(uintptr_t)next = k_second;
  // Keep the leaf page table live across the unmap and the replacement.
  if (vmm_map(vmm, k_alias + PMM_PAGE_SIZE, second.physical, VMM_READ_ONLY) != VMM_OK ||
      vmm_map(vmm, k_alias, first.physical, VMM_READ_ONLY) != VMM_OK) {
    return false;
  }
  *out_second = second.physical;
  return true;
}

static void start_probe(OverlapProbe* probe) {
  const SmpExecutionTarget* target = probe->target;
  if (scheduler_spawn(target->scheduler, PROBE_STACK_BYTES, run_probe, probe, &probe->thread) !=
          SCHEDULER_OK ||
      scheduler_submit_secondary(target->scheduler, 0, &probe->batch) != SCHEDULER_OK) {
    static const char k_post[] = "SCHEDULER:ASYNC:FAIL:SUBMIT=";
    fail(k_post, sizeof k_post - 1, target->id);
  }
}

static void wait_warm(const OverlapProbe* probe) {
  const SmpExecutionTarget* target = probe->target;
  for (;;) {
    uint32_t phase = x64_ap_load_state(&probe->phase);
    if (phase == PROBE_WARM) {
      return;
    }
    // Collection checks the transport deadline even if the AP never starts.
    if (phase != PROBE_START ||
        scheduler_collect_secondary(target->scheduler, probe->batch) != SCHEDULER_IN_USE) {
      static const char k_wait[] = "SCHEDULER:ASYNC:FAIL:START=";
      fail(k_wait, sizeof k_wait - 1, target->id);
    }
    x64_cpu_relax();
  }
}

static bool probe_owned(const OverlapProbe* probe) {
  Scheduler* scheduler = probe->target->scheduler;
  SchedulerBatch untouched_batch = 0;
  KernelThread* untouched_thread = NULL;
  KernelThreadInfo untouched_info = {.stack_bytes = 1};
  return (scheduler_collect_secondary(scheduler, probe->batch) == SCHEDULER_IN_USE &&
          scheduler_submit_secondary(scheduler, 0, &untouched_batch) == SCHEDULER_IN_USE &&
          untouched_batch == 0 &&
          scheduler_thread_info(scheduler, probe->thread, &untouched_info) == SCHEDULER_IN_USE &&
          untouched_info.stack_bytes == 1 &&
          scheduler_reap(scheduler, probe->thread) == SCHEDULER_IN_USE &&
          scheduler_spawn(scheduler, PROBE_STACK_BYTES, run_probe, NULL, &untouched_thread) ==
              SCHEDULER_IN_USE &&
          untouched_thread == NULL) != 0;
}

static void finish_probe(OverlapProbe* probe) {
  const SmpExecutionTarget* target = probe->target;
  if (scheduler_wait_secondary(target->scheduler, probe->batch) != SCHEDULER_OK ||
      probe->observed != k_second) {
    static const char k_value[] = "SCHEDULER:ASYNC:OBSERVED=";
    static const char k_failed[] = "SCHEDULER:ASYNC:FAIL:VALUE=";
    diag_value(k_value, sizeof k_value - 1, probe->observed);
    fail(k_failed, sizeof k_failed - 1, target->id);
  }
  if (scheduler_reap(target->scheduler, probe->thread) != SCHEDULER_OK) {
    static const char k_reap[] = "SCHEDULER:ASYNC:FAIL:REAP=";
    fail(k_reap, sizeof k_reap - 1, target->id);
  }
  static const char k_reaped[] = "SCHEDULER:ASYNC:REAPED=";
  diag_value(k_reaped, sizeof k_reaped - 1, target->id);
}

static void run_probe(void* argument) {
  OverlapProbe* probe = argument;
  volatile const uint64_t* alias = (volatile const uint64_t*)(uintptr_t)k_alias;
  uintptr_t stack_probe = (uintptr_t)&probe;
  KernelThreadInfo info;
  if (cpu_xapic_id() != probe->target->id || !cpu_irq_enabled() ||
      scheduler_thread_info(probe->target->scheduler, probe->thread, &info) != SCHEDULER_OK ||
      info.state != THREAD_RUNNING || stack_probe < info.stack_base ||
      stack_probe - info.stack_base >= info.stack_bytes || *alias != k_first) {
    x64_ap_store_state(&probe->phase, PROBE_FAILED);
    return;
  }
  x64_ap_store_state(&probe->phase, PROBE_WARM);
  while (x64_ap_load_state(&probe->phase) == PROBE_WARM) {
    x64_cpu_relax();
  }
  probe->observed = *alias;
}

static void report(size_t active, uint64_t acks) {
  static const char k_active[] = "SCHEDULER:ASYNC:ACTIVE=";
  static const char k_acks[] = "SCHEDULER:ASYNC:ACKS=";
  static const char k_success[] = "SCHEDULER:ASYNC:OK\r\n";
  diag_value(k_active, sizeof k_active - 1, active);
  diag_value(k_acks, sizeof k_acks - 1, acks);
  diag_write(k_success, sizeof k_success - 1);
}

static void fail(const char* reason, size_t length, uint64_t detail) {
  diag_value(reason, length, detail);
  hal_halt();
}

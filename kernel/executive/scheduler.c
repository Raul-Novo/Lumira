// SPDX-License-Identifier: MIT
#include "lumira/scheduler.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/smp_state.h"
#include "lumira/boot.h"
#include "lumira/context.h"
#include "lumira/cpu.h"
#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/irq_state.h"
#include "lumira/timer.h"
#include "lumira/vm_arena.h"
#include "scheduler_internal.h"

// The BSP registers queues before first dispatch. Each AP reads only its own
// entry, after acquiring the request on its idle stack.
static Scheduler s_bsp;
static Scheduler s_secondary[BOOT_MAX_CPUS - 1];
static size_t s_secondary_count;
static SchedulerBatch s_last_batch;  // BSP, IF=0. Unique across queues.
static Scheduler* s_by_processor[UINT8_MAX];

static Scheduler* local_scheduler(void);
static bool managed_scheduler(const Scheduler* scheduler);
static void initialize_queue(Scheduler* scheduler,
                             VmArena* arena,
                             KernelHeap* heap,
                             uint32_t processor,
                             SchedulerProcessorWork work);
static void run_secondary(void* argument);
static void idle_for_waits(Scheduler* scheduler, uint64_t deadline);
static SchedulerStatus spawn_locked(Scheduler* scheduler,
                                    size_t stack_bytes,
                                    KernelThreadEntry entry,
                                    void* argument,
                                    KernelThread** out_thread);
static SchedulerStatus reap_locked(Scheduler* scheduler, KernelThread* thread);
static SchedulerStatus arena_status(VmArenaStatus status);
static KernelThread* take_ready(Scheduler* scheduler);
static void rotate_ready(Scheduler* scheduler, bool involuntary);
static void quantum_elapsed(void* argument, bool from_user);
static SchedulerStatus start_preemption(Scheduler* scheduler, uint64_t period_ns);
static SchedulerStatus stop_preemption(Scheduler* scheduler);
static void switch_to(Scheduler* scheduler, KernelThread* previous, KernelThread* next);
[[noreturn]] static void start_thread(void* argument);

SchedulerStatus scheduler_initialize(VmArena* arena, KernelHeap* heap, Scheduler** out_scheduler) {
  if (arena == NULL || heap == NULL || out_scheduler == NULL || cpu_irq_enabled()) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  if (s_bsp.current != NULL) {
    return SCHEDULER_ALREADY_INITIALIZED;
  }
  uint32_t processor = cpu_xapic_id();
  if (processor >= UINT8_MAX || !cpu_context_supported()) {
    return SCHEDULER_UNSUPPORTED;
  }
  initialize_queue(&s_bsp, arena, heap, processor, (SchedulerProcessorWork){0});
  *out_scheduler = &s_bsp;
  return SCHEDULER_OK;
}

SchedulerStatus scheduler_enable_secondary(Scheduler* primary,
                                           uint32_t processor,
                                           SchedulerProcessorWork work,
                                           Scheduler** out_scheduler) {
  if (!scheduler_is_bsp(primary) || cpu_irq_enabled() || processor >= UINT8_MAX ||
      processor == primary->processor || work.post == NULL || work.collect == NULL ||
      out_scheduler == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  if (s_by_processor[processor] != NULL) {
    return SCHEDULER_ALREADY_INITIALIZED;
  }
  if (s_secondary_count == BOOT_MAX_CPUS - 1) {
    return SCHEDULER_LIMIT;
  }
  Scheduler* scheduler = &s_secondary[s_secondary_count++];
  initialize_queue(scheduler, primary->arena, primary->heap, processor, work);
  *out_scheduler = scheduler;
  return SCHEDULER_OK;
}

SchedulerStatus
scheduler_submit_secondary(Scheduler* scheduler, uint64_t period_ns, SchedulerBatch* out_batch) {
  if (!managed_scheduler(scheduler) || scheduler == &s_bsp || out_batch == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = SCHEDULER_OK;
  if (scheduler->batch != 0) {
    status = SCHEDULER_IN_USE;
  } else if (scheduler->ready_head == NULL) {
    status = SCHEDULER_NOT_RUNNING;
  } else if (s_last_batch == UINT64_MAX) {
    status = SCHEDULER_LIMIT;
  } else {
    scheduler->batch_period_ns = period_ns;
    if (!scheduler->work.post(scheduler->processor, run_secondary, scheduler)) {
      status = SCHEDULER_CORRUPT;
    } else {
      scheduler->batch = ++s_last_batch;
      *out_batch = scheduler->batch;
    }
  }
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_collect_secondary(Scheduler* scheduler, SchedulerBatch batch) {
  if (!managed_scheduler(scheduler) || scheduler == &s_bsp) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = SCHEDULER_OK;
  if (batch == 0 || scheduler->batch != batch) {
    status = SCHEDULER_INVALID_BATCH;
  } else if (!scheduler->work.collect(scheduler->processor)) {
    status = SCHEDULER_IN_USE;
  } else if (scheduler->current != &scheduler->boot || scheduler->boot.state != THREAD_RUNNING ||
             scheduler->preemption_active || scheduler->wait_head != NULL ||
             scheduler->wait_tail != &scheduler->wait_head ||
             (scheduler->batch_status == SCHEDULER_OK &&
              (scheduler->ready_head != NULL || scheduler->ready_tail != NULL)) ||
             (scheduler->batch_status != SCHEDULER_OK &&
              scheduler->batch_status != SCHEDULER_TIMER_UNAVAILABLE)) {
    status = SCHEDULER_CORRUPT;
  } else {
    status = scheduler->batch_status;
    scheduler->batch = 0;
  }
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_wait_secondary(Scheduler* scheduler, SchedulerBatch batch) {
  SchedulerStatus status;
  while ((status = scheduler_collect_secondary(scheduler, batch)) == SCHEDULER_IN_USE) {
    x64_cpu_relax();
  }
  return status;
}

SchedulerStatus scheduler_spawn(Scheduler* scheduler,
                                size_t stack_bytes,
                                KernelThreadEntry entry,
                                void* argument,
                                KernelThread** out_thread) {
  if (!managed_scheduler(scheduler) || stack_bytes == 0 || entry == NULL || out_thread == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = scheduler->batch != 0
                               ? SCHEDULER_IN_USE
                               : spawn_locked(scheduler, stack_bytes, entry, argument, out_thread);
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_yield(Scheduler* scheduler) {
  if (!scheduler_is_local(scheduler)) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  (void)scheduler_expire_waits(scheduler);
  rotate_ready(scheduler, false);
  // irq belongs to this caller and its suspended stack. A different thread
  // restores its own token, or begins in start_thread with IF still clear.
  cpu_irq_restore(irq);
  return SCHEDULER_OK;
}

SchedulerStatus scheduler_thread_info(const Scheduler* scheduler,
                                      const KernelThread* thread,
                                      KernelThreadInfo* out_info) {
  if (scheduler == NULL || thread == NULL || out_info == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  const bool local = scheduler_is_local(scheduler);
  if (!local && !managed_scheduler(scheduler)) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  // An AP may inspect its own queue and never reads the BSP's batch ledger.
  if (!local && scheduler->batch != 0) {
    cpu_irq_restore(irq);
    return SCHEDULER_IN_USE;
  }
  const KernelThread* current = scheduler->threads;
  while (current != NULL && current != thread) {
    current = current->next_all;
  }
  if (current != NULL) {
    *out_info = (KernelThreadInfo){current->state, current->stack.address, current->stack.size};
  }
  cpu_irq_restore(irq);
  return current == NULL ? SCHEDULER_INVALID_THREAD : SCHEDULER_OK;
}

SchedulerStatus scheduler_reap(Scheduler* scheduler, KernelThread* thread) {
  if (!managed_scheduler(scheduler) || thread == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status =
      scheduler->batch != 0 ? SCHEDULER_IN_USE : reap_locked(scheduler, thread);
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_start_preemption(Scheduler* scheduler, uint64_t period_ns) {
  if (!scheduler_is_bsp(scheduler) || period_ns == 0) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = start_preemption(scheduler, period_ns);
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_stop_preemption(Scheduler* scheduler) {
  if (!scheduler_is_bsp(scheduler)) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = stop_preemption(scheduler);
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_preemption_count(const Scheduler* scheduler, uint64_t* out_switches) {
  if (!managed_scheduler(scheduler) || out_switches == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  if (scheduler->batch != 0) {
    cpu_irq_restore(irq);
    return SCHEDULER_IN_USE;
  }
  *out_switches = scheduler->involuntary_switches;
  cpu_irq_restore(irq);
  return SCHEDULER_OK;
}

bool scheduler_is_local(const Scheduler* scheduler) {
  return (scheduler != NULL && local_scheduler() == scheduler) != 0;
}

bool scheduler_is_bsp(const Scheduler* scheduler) {
  return (scheduler == &s_bsp && scheduler_is_local(scheduler)) != 0;
}

SchedulerStatus scheduler_heap_status(HeapStatus status) {
  switch (status) {
    case HEAP_OUT_OF_MEMORY:
      return SCHEDULER_OUT_OF_MEMORY;
    case HEAP_NO_VIRTUAL_SPACE:
      return SCHEDULER_NO_VIRTUAL_SPACE;
    case HEAP_GENERATION_LIMIT:
      return SCHEDULER_LIMIT;
    default:
      return SCHEDULER_CORRUPT;
  }
}

void scheduler_enqueue_ready(Scheduler* scheduler, KernelThread* thread) {
  thread->state = THREAD_READY;
  thread->next_ready = NULL;
  if (scheduler->ready_tail == NULL) {
    scheduler->ready_head = thread;
  } else {
    scheduler->ready_tail->next_ready = thread;
  }
  scheduler->ready_tail = thread;
}

void scheduler_dispatch(Scheduler* scheduler) {
  KernelThread* previous = scheduler->current;
  for (;;) {
    uint64_t deadline = scheduler_expire_waits(scheduler);
    KernelThread* next = take_ready(scheduler);
    if (next != NULL) {
      if (next == previous) {
        // Its wait completed while this stack was dispatching. No saved frame
        // exists because the thread never switched away from the CPU.
        next->state = THREAD_RUNNING;
      } else {
        switch_to(scheduler, previous, next);
      }
      return;
    }
    // A secondary's idle thread is always runnable while a worker owns its CPU.
    if (scheduler->work.post != NULL) {
      hal_halt();
    }
    idle_for_waits(scheduler, deadline);
  }
}

static void idle_for_waits(Scheduler* scheduler, uint64_t deadline) {
  if (deadline != SCHEDULER_NO_DEADLINE) {
    if (!timer_idle_until(deadline)) {
      hal_halt();
    }
  } else if (scheduler_has_shared_waits(scheduler)) {
    // IF is still clear after checking the queue. STI; HLT covers a wake IPI
    // posted between that check and going idle.
    cpu_irq_idle_once();
  } else if (!scheduler_break_deadlock(scheduler)) {
    hal_halt();
  }
}

static Scheduler* local_scheduler(void) {
  uint32_t processor = cpu_xapic_id();
  return processor < UINT8_MAX ? s_by_processor[processor] : NULL;
}

static bool managed_scheduler(const Scheduler* scheduler) {
  if (local_scheduler() != &s_bsp) {
    return false;
  }
  if (scheduler == &s_bsp) {
    return true;
  }
  for (size_t i = 0; i < s_secondary_count; ++i) {
    if (scheduler == &s_secondary[i]) {
      return true;
    }
  }
  return false;
}

static void initialize_queue(Scheduler* scheduler,
                             VmArena* arena,
                             KernelHeap* heap,
                             uint32_t processor,
                             SchedulerProcessorWork work) {
  scheduler->arena = arena;
  scheduler->heap = heap;
  scheduler->work = work;
  scheduler->processor = processor;
  scheduler->boot.owner = scheduler;
  scheduler->boot.state = THREAD_RUNNING;
  scheduler->wait_tail = &scheduler->wait_head;
  scheduler->current = &scheduler->boot;
  s_by_processor[processor] = scheduler;
}

static void run_secondary(void* argument) {
  Scheduler* scheduler = argument;
  if (scheduler == NULL || cpu_irq_enabled() || scheduler != local_scheduler() ||
      scheduler->current != &scheduler->boot || scheduler->boot.state != THREAD_RUNNING ||
      scheduler->preemption_active || scheduler->wait_head != NULL ||
      scheduler->wait_tail != &scheduler->wait_head) {
    hal_halt();
  }
  if (scheduler->batch_period_ns != 0) {
    scheduler->batch_status = start_preemption(scheduler, scheduler->batch_period_ns);
    if (scheduler->batch_status != SCHEDULER_OK) {
      return;
    }
  } else {
    scheduler->batch_status = SCHEDULER_OK;
  }
  while (scheduler->ready_head != NULL || scheduler->wait_head != NULL) {
    uint64_t deadline = scheduler_expire_waits(scheduler);
    if (scheduler->ready_head != NULL) {
      rotate_ready(scheduler, false);
    } else {
      idle_for_waits(scheduler, deadline);
    }
  }
  if (scheduler->preemption_active && stop_preemption(scheduler) != SCHEDULER_OK) {
    hal_halt();
  }
  // Back on the AP idle stack. The transport can acknowledge completion
  // without racing reuse of any finished worker's stack.
}

static SchedulerStatus spawn_locked(Scheduler* scheduler,
                                    size_t stack_bytes,
                                    KernelThreadEntry entry,
                                    void* argument,
                                    KernelThread** out_thread) {
  void* storage;
  HeapStatus allocated = heap_allocate(scheduler->heap, sizeof(KernelThread), &storage);
  if (allocated != HEAP_OK) {
    return scheduler_heap_status(allocated);
  }
  KernelThread* thread = storage;
  VmRegion stack;
  VmArenaStatus mapped = vm_arena_allocate(scheduler->arena, stack_bytes, &stack);
  if (mapped != VM_ARENA_OK) {
    return heap_free(scheduler->heap, thread) == HEAP_OK ? arena_status(mapped) : SCHEDULER_CORRUPT;
  }
  CpuContext* frame;
  if (!cpu_context_prepare((uintptr_t)stack.address, stack.size, start_thread, thread, &frame)) {
    // Preparation failure after a successful guarded allocation is invariant loss.
    VmArenaStatus unmapped = vm_arena_free(scheduler->arena, stack);
    HeapStatus freed = heap_free(scheduler->heap, thread);
    if (unmapped != VM_ARENA_OK || freed != HEAP_OK) {
      hal_halt();
    }
    return SCHEDULER_CORRUPT;
  }
  *thread = (KernelThread){.owner = scheduler,
                           .context = frame,
                           .stack = stack,
                           .entry = entry,
                           .argument = argument,
                           .next_all = scheduler->threads};
  scheduler->threads = thread;
  scheduler_enqueue_ready(scheduler, thread);
  *out_thread = thread;
  return SCHEDULER_OK;
}

static SchedulerStatus reap_locked(Scheduler* scheduler, KernelThread* thread) {
  KernelThread** link = &scheduler->threads;
  while (*link != NULL && *link != thread) {
    link = &(*link)->next_all;
  }
  if (*link == NULL) {
    return SCHEDULER_INVALID_THREAD;
  }
  if (thread->state != THREAD_FINISHED || scheduler->current == thread) {
    return SCHEDULER_IN_USE;
  }
  if (vm_arena_free(scheduler->arena, thread->stack) != VM_ARENA_OK) {
    return SCHEDULER_CORRUPT;
  }
  *link = thread->next_all;
  return heap_free(scheduler->heap, thread) == HEAP_OK ? SCHEDULER_OK : SCHEDULER_CORRUPT;
}

static SchedulerStatus arena_status(VmArenaStatus status) {
  switch (status) {
    case VM_ARENA_OUT_OF_MEMORY:
      return SCHEDULER_OUT_OF_MEMORY;
    case VM_ARENA_NO_VIRTUAL_SPACE:
      return SCHEDULER_NO_VIRTUAL_SPACE;
    case VM_ARENA_GENERATION_LIMIT:
      return SCHEDULER_LIMIT;
    default:
      return SCHEDULER_CORRUPT;
  }
}

static KernelThread* take_ready(Scheduler* scheduler) {
  KernelThread* next = scheduler->ready_head;
  if (next != NULL) {
    scheduler->ready_head = next->next_ready;
    next->next_ready = NULL;
    if (scheduler->ready_head == NULL) {
      scheduler->ready_tail = NULL;
    }
  }
  return next;
}

static void rotate_ready(Scheduler* scheduler, bool involuntary) {
  KernelThread* next = take_ready(scheduler);
  if (next != NULL) {
    KernelThread* previous = scheduler->current;
    scheduler_enqueue_ready(scheduler, previous);
    if (involuntary) {
      ++scheduler->involuntary_switches;
    }
    switch_to(scheduler, previous, next);
  }
}

static SchedulerStatus start_preemption(Scheduler* scheduler, uint64_t period_ns) {
  if (scheduler->preemption_active) {
    return SCHEDULER_IN_USE;
  }
  if (!timer_start_periodic(period_ns, quantum_elapsed, scheduler)) {
    return SCHEDULER_TIMER_UNAVAILABLE;
  }
  scheduler->preemption_active = true;
  return SCHEDULER_OK;
}

static SchedulerStatus stop_preemption(Scheduler* scheduler) {
  if (!scheduler->preemption_active) {
    return SCHEDULER_NOT_RUNNING;
  }
  if (!timer_stop_periodic()) {
    return SCHEDULER_CORRUPT;
  }
  scheduler->preemption_active = false;
  return SCHEDULER_OK;
}

void scheduler_reschedule_user(Scheduler* scheduler) {
  if (scheduler->ready_head == NULL || scheduler->current->state != THREAD_RUNNING) {
    hal_halt();
  }
  rotate_ready(scheduler, true);
}

static void quantum_elapsed(void* argument, bool from_user) {
  Scheduler* scheduler = argument;
  // EOI has completed with IF=0. If the dispatcher opened an idle window on
  // a WAITING or FINISHED stack, let it process deadlines after IRETQ.
  if (scheduler->current->state == THREAD_RUNNING &&
      (scheduler->work.post == NULL || scheduler->current != &scheduler->boot)) {
    (void)scheduler_expire_waits(scheduler);
    if (from_user && scheduler->ready_head != NULL) {
      // Return to the thread's kernel continuation. It restores the kernel
      // CR3 before handing the queue to the next runnable thread.
      cpu_suspend_user();
    } else if (!from_user) {
      rotate_ready(scheduler, true);
    }
  }
  // The AP idle stack reevaluates its own deadlines after IRETQ.
  // A suspended IRQ resumes here on its original stack. Device service and
  // queue publication are complete, even if preemption was stopped meanwhile.
}

static void switch_to(Scheduler* scheduler, KernelThread* previous, KernelThread* next) {
  if (next == NULL || next == previous || next->state != THREAD_READY || next->context == NULL) {
    hal_halt();
  }
  CpuContext* target = next->context;
  next->context = NULL;
  next->state = THREAD_RUNNING;
  scheduler->current = next;
  cpu_context_switch(&previous->context, target);
}

static void start_thread(void* argument) {
  KernelThread* thread = argument;
  Scheduler* scheduler = thread->owner;
  if (scheduler->preemption_active || scheduler->work.post != NULL) {
    cpu_irq_enable();
  }
  thread->entry(thread->argument);
  // This caller will never resume. Disable delivery for state publication and
  // let the new context restore its own IF. Only another stack may reap ours.
  (void)cpu_irq_save();
  if (scheduler->current != thread || thread->state != THREAD_RUNNING) {
    hal_halt();
  }
  thread->state = THREAD_FINISHED;
  scheduler_dispatch(scheduler);
  hal_halt();
}

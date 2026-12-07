// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/context.h"
#include "lumira/heap.h"
#include "lumira/scheduler.h"
#include "lumira/vm_arena.h"

typedef struct ThreadWait {
  KernelEvent* event;
  KernelThread* next;
  KernelThread* event_next;
  KernelThread** event_link;
  uint64_t deadline_ns;
  SchedulerStatus result;
  bool shared;
} ThreadWait;

struct KernelThread {
  Scheduler* owner;
  CpuContext* context;
  VmRegion stack;
  KernelThreadEntry entry;
  void* argument;
  KernelThread* next_ready;
  KernelThread* next_all;
  KernelThreadState state;
  ThreadWait wait;
  bool user_cancel_requested;  // Only used on the BSP, with IRQs masked.
};

struct Scheduler {
  VmArena* arena;
  KernelHeap* heap;
  SchedulerProcessorWork work;  // Present on a pinned secondary queue.
  KernelThread boot;
  KernelThread* current;
  KernelThread* ready_head;
  KernelThread* ready_tail;
  KernelThread* wait_head;
  // Points to the next link to fill, initially &wait_head.
  KernelThread** wait_tail;
  KernelThread* threads;
  uint64_t involuntary_switches;
  SchedulerBatch batch;  // BSP only. Nonzero owns the transport and lends the queue.
  uint64_t batch_period_ns;  // Published with the work request.
  uint32_t processor;
  SchedulerStatus batch_status;  // AP result, acquired with transport completion.
  bool preemption_active;
};

[[nodiscard]] bool scheduler_is_local(const Scheduler* scheduler);
[[nodiscard]] SchedulerStatus scheduler_heap_status(HeapStatus status);

// Queue operations require IF=0 on the CPU that currently owns the queue.
void scheduler_enqueue_ready(Scheduler* scheduler, KernelThread* thread);
// Called after the current thread has blocked or finished. May idle until
// a deadline. Returns only when the caller's blocked context is running again.
void scheduler_dispatch(Scheduler* scheduler);
// Finish a user-origin timer preemption after the kernel CR3 was restored.
void scheduler_reschedule_user(Scheduler* scheduler);
// Move expired waiters to the ready queue and return the earliest deadline
// still pending, or SCHEDULER_NO_DEADLINE.
[[nodiscard]] uint64_t scheduler_expire_waits(Scheduler* scheduler);
[[nodiscard]] bool scheduler_has_shared_waits(const Scheduler* scheduler);
[[nodiscard]] bool scheduler_break_deadlock(Scheduler* scheduler);

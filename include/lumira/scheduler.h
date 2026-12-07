// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/vm_arena.h"

typedef struct Scheduler Scheduler;
typedef struct KernelThread KernelThread;
typedef struct KernelEvent KernelEvent;
typedef void (*KernelThreadEntry)(void* argument);
typedef uint64_t SchedulerBatch;
typedef bool (*SchedulerPostWork)(uint32_t processor, KernelThreadEntry entry, void* argument);
typedef bool (*SchedulerCollectWork)(uint32_t processor);

typedef struct SchedulerProcessorWork {
  SchedulerPostWork post;
  SchedulerCollectWork collect;
} SchedulerProcessorWork;

#define SCHEDULER_NO_DEADLINE UINT64_MAX

typedef enum SchedulerStatus {
  SCHEDULER_OK,
  SCHEDULER_INVALID_ARGUMENT,
  SCHEDULER_UNSUPPORTED,
  SCHEDULER_ALREADY_INITIALIZED,
  SCHEDULER_OUT_OF_MEMORY,
  SCHEDULER_NO_VIRTUAL_SPACE,
  SCHEDULER_LIMIT,
  SCHEDULER_INVALID_THREAD,
  SCHEDULER_IN_USE,
  SCHEDULER_CORRUPT,
  SCHEDULER_INVALID_EVENT,
  SCHEDULER_TIMED_OUT,
  SCHEDULER_WOULD_DEADLOCK,
  SCHEDULER_TIMER_UNAVAILABLE,
  SCHEDULER_NOT_RUNNING,
  SCHEDULER_INVALID_BATCH,
  SCHEDULER_INTERRUPTED,
} SchedulerStatus;

typedef enum KernelThreadState {
  THREAD_READY,
  THREAD_RUNNING,
  THREAD_FINISHED,
  THREAD_WAITING,
} KernelThreadState;

typedef struct KernelThreadInfo {
  KernelThreadState state;
  uint64_t stack_base;
  uint64_t stack_bytes;
} KernelThreadInfo;

// Once on the BSP boot stack with IF=0. The scheduler borrows both allocators
// for its lifetime. All operations are for ordinary kernel threads, not IRQs.
// CORRUPT is fatal. Outputs must be accessible and outside private storage.
[[nodiscard]] SchedulerStatus
scheduler_initialize(VmArena* arena, KernelHeap* heap, Scheduler** out_scheduler);

// True only when called on the BSP with its initialized scheduler.
[[nodiscard]] bool scheduler_is_bsp(const Scheduler* scheduler);

// BSP, IF=0, after rendezvous. Binds a cooperative queue and transport to an
// online AP for the kernel lifetime. post publishes with release ordering and
// returns promptly. False means no request was posted. collect is nonblocking
// and acquires completion after the AP returns to its idle stack. False means
// pending. Both callbacks run on the BSP, IF=0.
[[nodiscard]] SchedulerStatus scheduler_enable_secondary(Scheduler* primary,
                                                         uint32_t processor,
                                                         SchedulerProcessorWork work,
                                                         Scheduler** out_scheduler);
// BSP thread. Transfers a nonempty ready queue to its AP and returns a batch
// token. A nonzero period requests a timer quantum on that CPU. Zero requests
// cooperative dispatch. IN_USE means a previous batch still owns the queue.
// NOT_RUNNING means no ready threads. Out remains unchanged on failure.
[[nodiscard]] SchedulerStatus
scheduler_submit_secondary(Scheduler* scheduler, uint64_t period_ns, SchedulerBatch* out_batch);
// BSP thread. IN_USE means pending. OK transfers the queue back to the BSP
// and consumes the token. A wrong, zero or consumed token is INVALID_BATCH.
// TIMER_UNAVAILABLE consumes the token and leaves the ready queue intact.
// The wait variant polls for completion without changing the caller's IF.
[[nodiscard]] SchedulerStatus scheduler_collect_secondary(Scheduler* scheduler,
                                                          SchedulerBatch batch);
[[nodiscard]] SchedulerStatus scheduler_wait_secondary(Scheduler* scheduler, SchedulerBatch batch);

// BSP thread, for either a BSP or an AP queue. The nonzero stack request is
// rounded to arena pages with two guards. Entry borrows argument until it
// finishes. On first activation, IF is set on an AP or if preemption is active.
// Returning ends the thread. Reap releases its handle. BSP access to a
// transferred queue returns IN_USE until collection.
[[nodiscard]] SchedulerStatus scheduler_spawn(Scheduler* scheduler,
                                              size_t stack_bytes,
                                              KernelThreadEntry entry,
                                              void* argument,
                                              KernelThread** out_thread);

// Cooperative FIFO on the calling CPU's own scheduler. Runs one ready context
// or succeeds without changing the
// current thread when the queue is empty. Restores the caller's IF on return.
[[nodiscard]] SchedulerStatus scheduler_yield(Scheduler* scheduler);
[[nodiscard]] SchedulerStatus scheduler_thread_info(const Scheduler* scheduler,
                                                    const KernelThread* thread,
                                                    KernelThreadInfo* out_info);

// BSP thread, for either queue. Returns the guarded stack of a finished thread
// and invalidates the handle. AP threads can inspect their own queue with info.
// The BSP may inspect or reap only after collecting an outstanding batch.
[[nodiscard]] SchedulerStatus scheduler_reap(Scheduler* scheduler, KernelThread* thread);

// BSP thread. Request cancellation of a ready or waiting native worker.
// The worker must run to unwind a deferred call and publish completion.
[[nodiscard]] SchedulerStatus scheduler_cancel_user(Scheduler* scheduler, KernelThread* thread);

// Enable tick-driven FIFO rotation on this BSP using the calibrated timer.
// A running thread must allow IRQs to be preemptible. Start and stop preserve
// the caller's IF. Start returns IN_USE if this scheduler already owns the timer.
[[nodiscard]] SchedulerStatus scheduler_start_preemption(Scheduler* scheduler, uint64_t period_ns);
[[nodiscard]] SchedulerStatus scheduler_stop_preemption(Scheduler* scheduler);
// BSP thread, either queue. Reads actual involuntary switches since init,
// modulo 2^64. IN_USE while the queue is lent to an AP.
[[nodiscard]] SchedulerStatus scheduler_preemption_count(const Scheduler* scheduler,
                                                         uint64_t* out_switches);

// BSP thread. Creates an unsignaled auto-reset event. Ordinary events stay
// on the BSP. Shared events accept calls from the CPU of any active scheduler.
[[nodiscard]] SchedulerStatus scheduler_event_create(Scheduler* scheduler, KernelEvent** out_event);
[[nodiscard]] SchedulerStatus scheduler_event_create_shared(Scheduler* scheduler,
                                                            KernelEvent** out_event);
// Signal on the calling CPU's scheduler. Grants the oldest unexpired wait
// or retains one signal. Signals coalesce when there are no eligible waiters.
[[nodiscard]] SchedulerStatus scheduler_event_signal(Scheduler* scheduler, KernelEvent* event);

// Maskable IRQ on its own CPU, IF=0. The caller acknowledges its interrupt
// source and keeps the shared event live until the producer is quiescent.
// Publishes one signal. Never switches context or opens an IRQ window.
// A local wait is collected at the next scheduler dispatch or tick. A remote
// waiter receives a wake IPI. Local-only events return INVALID_EVENT.
[[nodiscard]] SchedulerStatus scheduler_event_signal_from_irq(Scheduler* scheduler,
                                                              KernelEvent* event);

// BSP thread. Creation yields one owned reference. Retain grants another.
[[nodiscard]] SchedulerStatus scheduler_event_retain(Scheduler* scheduler, KernelEvent* event);
// BSP thread. Releases one owned reference and destroys the event on its
// final release. IN_USE preserves the final reference while waiters are queued.
// Each borrower keeps an owned reference live throughout its operation.
[[nodiscard]] SchedulerStatus scheduler_event_destroy(Scheduler* scheduler, KernelEvent* event);

// On the owning CPU. A null event sleeps to a finite absolute clock_now_ns
// deadline and then succeeds. An event consumes a retained signal first or
// returns TIMED_OUT at expiration. NO_DEADLINE permits an indefinite event
// wait. An idle queue may sleep until an IPI when a shared wait is pending.
// If all waits are indefinite and local, the oldest returns WOULD_DEADLOCK.
// A cancelled native worker returns INTERRUPTED before resuming user code.
// May open an IRQ window while idle. Do not hold an IRQ guard across the call.
[[nodiscard]] SchedulerStatus
scheduler_wait_until(Scheduler* scheduler, KernelEvent* event, uint64_t deadline_ns);

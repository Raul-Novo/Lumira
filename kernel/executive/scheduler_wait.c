// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/spinlock.h"
#include "lumira/clock.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"
#include "lumira/scheduler.h"
#include "scheduler_internal.h"

struct KernelEvent {
  KernelEvent* next;
  KernelThread* head;
  KernelThread** tail;
  uint32_t references;
  bool shared;
  bool signaled;
};

typedef struct WaitClock {
  uint64_t ns;
  bool sampled;
} WaitClock;

// Protects the registry, per-event FIFOs and each wait's published result.
// The owning CPU alone changes its local wait and ready queues.
static X64SpinLock s_events_lock;
static KernelEvent* s_events;

static SchedulerStatus create_event(Scheduler* scheduler, bool shared, KernelEvent** out_event);
static KernelEvent** find_event(const KernelEvent* event);
static SchedulerStatus signal_masked(Scheduler* scheduler, KernelEvent* event, bool from_irq);
static uint64_t wait_now(WaitClock* clock);
static KernelThread* first_eligible(const KernelEvent* event, WaitClock* clock);
static uint64_t refresh_locked(Scheduler* scheduler, WaitClock* clock);
static void enqueue_wait(Scheduler* scheduler, KernelEvent* event, uint64_t deadline);
static void detach_event(KernelThread* thread);
static void complete_wait(Scheduler* scheduler, KernelThread** link, SchedulerStatus result);

SchedulerStatus scheduler_event_create(Scheduler* scheduler, KernelEvent** out_event) {
  return create_event(scheduler, false, out_event);
}

SchedulerStatus scheduler_event_create_shared(Scheduler* scheduler, KernelEvent** out_event) {
  return create_event(scheduler, true, out_event);
}

static SchedulerStatus create_event(Scheduler* scheduler, bool shared, KernelEvent** out_event) {
  if (!scheduler_is_bsp(scheduler) || out_event == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  void* storage;
  // Allocators can perform a TLB shootdown. Never call them with s_events_lock held.
  HeapStatus status = heap_allocate(scheduler->heap, sizeof(KernelEvent), &storage);
  if (status == HEAP_OK) {
    KernelEvent* event = storage;
    x64_spin_acquire(&s_events_lock);
    *event =
        (KernelEvent){.next = s_events, .tail = &event->head, .references = 1, .shared = shared};
    s_events = event;
    x64_spin_release(&s_events_lock);
    *out_event = event;
  }
  cpu_irq_restore(irq);
  return status == HEAP_OK ? SCHEDULER_OK : scheduler_heap_status(status);
}

SchedulerStatus scheduler_event_signal(Scheduler* scheduler, KernelEvent* event) {
  if (!scheduler_is_local(scheduler) || event == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = signal_masked(scheduler, event, false);
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_event_signal_from_irq(Scheduler* scheduler, KernelEvent* event) {
  if (cpu_irq_enabled() || !scheduler_is_local(scheduler) || event == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  return signal_masked(scheduler, event, true);
}

static SchedulerStatus signal_masked(Scheduler* scheduler, KernelEvent* event, bool from_irq) {
  bool can_signal_local = (!from_irq && scheduler_is_bsp(scheduler)) != 0;
  x64_spin_acquire(&s_events_lock);
  if (*find_event(event) == NULL || (!event->shared && !can_signal_local)) {
    x64_spin_release(&s_events_lock);
    return SCHEDULER_INVALID_EVENT;
  }

  // An interrupt only publishes the result. In thread context preserve the
  // eager collection of deadlines and prior remote grants on this CPU.
  WaitClock clock = {0};
  if (!from_irq) {
    (void)refresh_locked(scheduler, &clock);
  }
  KernelThread* waiter = first_eligible(event, &clock);
  uint32_t receiver = scheduler->processor;
  if (waiter == NULL) {
    event->signaled = true;
  } else {
    receiver = waiter->owner->processor;
    detach_event(waiter);
    waiter->wait.result = SCHEDULER_OK;
    if (!from_irq && receiver == scheduler->processor) {
      (void)refresh_locked(scheduler, &clock);
    }
  }
  x64_spin_release(&s_events_lock);

  // All foreign data needed here was copied under the lock. The owner can
  // resume and release both the thread and the event as soon as we unlock.
  if (receiver != scheduler->processor &&
      hal_local_apic_send_ipi(receiver, HAL_IPI_WAKE) != HAL_IPI_OK) {
    static const char k_error[] = "SCHEDULER:EVENT:FAIL:WAKE=";
    diag_value(k_error, sizeof k_error - 1, receiver);
    hal_halt();  // The grant is already published and may have been consumed.
  }
  return SCHEDULER_OK;
}

SchedulerStatus scheduler_event_retain(Scheduler* scheduler, KernelEvent* event) {
  if (!scheduler_is_bsp(scheduler) || event == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  x64_spin_acquire(&s_events_lock);
  SchedulerStatus status;
  if (*find_event(event) == NULL) {
    status = SCHEDULER_INVALID_EVENT;
  } else if (event->references == UINT32_MAX) {
    status = SCHEDULER_LIMIT;
  } else {
    ++event->references;
    status = SCHEDULER_OK;
  }
  x64_spin_release(&s_events_lock);
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus scheduler_event_destroy(Scheduler* scheduler, KernelEvent* event) {
  if (!scheduler_is_bsp(scheduler) || event == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  x64_spin_acquire(&s_events_lock);
  KernelEvent** link = find_event(event);
  SchedulerStatus status = SCHEDULER_OK;
  bool remove = false;
  if (*link == NULL) {
    status = SCHEDULER_INVALID_EVENT;
  } else if (event->references > 1) {
    // A waiter can still be using another owner's reference.
    --event->references;
  } else if (event->head != NULL) {
    status = SCHEDULER_IN_USE;
  } else {
    *link = event->next;
    remove = true;
  }
  x64_spin_release(&s_events_lock);
  if (remove && heap_free(scheduler->heap, event) != HEAP_OK) {
    status = SCHEDULER_CORRUPT;
  }
  cpu_irq_restore(irq);
  return status;
}

SchedulerStatus
scheduler_wait_until(Scheduler* scheduler, KernelEvent* event, uint64_t deadline_ns) {
  if (!scheduler_is_local(scheduler) || (event == NULL && deadline_ns == SCHEDULER_NO_DEADLINE)) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  bool primary = scheduler_is_bsp(scheduler);
  CpuIrqState irq = cpu_irq_save();
  KernelThread* thread = scheduler->current;
  if (thread->user_cancel_requested) {
    cpu_irq_restore(irq);
    return SCHEDULER_INTERRUPTED;
  }
  x64_spin_acquire(&s_events_lock);
  if (event != NULL && (*find_event(event) == NULL || (!event->shared && !primary))) {
    x64_spin_release(&s_events_lock);
    cpu_irq_restore(irq);
    return SCHEDULER_INVALID_EVENT;
  }
  if (event != NULL && event->signaled) {
    event->signaled = false;
    x64_spin_release(&s_events_lock);
    cpu_irq_restore(irq);
    return SCHEDULER_OK;
  }
  WaitClock clock = {0};
  if (deadline_ns != SCHEDULER_NO_DEADLINE && deadline_ns <= wait_now(&clock)) {
    x64_spin_release(&s_events_lock);
    cpu_irq_restore(irq);
    return event == NULL ? SCHEDULER_OK : SCHEDULER_TIMED_OUT;
  }

  enqueue_wait(scheduler, event, deadline_ns);
  x64_spin_release(&s_events_lock);
  // The resumed thread owns this token even if another stack ran the idle path.
  scheduler_dispatch(scheduler);
  SchedulerStatus result =
      thread->user_cancel_requested ? SCHEDULER_INTERRUPTED : thread->wait.result;
  cpu_irq_restore(irq);
  return result;
}

SchedulerStatus scheduler_cancel_user(Scheduler* scheduler, KernelThread* thread) {
  if (!scheduler_is_bsp(scheduler) || thread == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  KernelThreadInfo info;
  SchedulerStatus status = scheduler_thread_info(scheduler, thread, &info);
  if (status == SCHEDULER_OK) {
    if (info.state == THREAD_WAITING) {
      KernelThread** link = &scheduler->wait_head;
      while (*link != NULL && *link != thread) {
        link = &(*link)->wait.next;
      }
      if (*link == NULL) {
        status = SCHEDULER_CORRUPT;
      } else {
        x64_spin_acquire(&s_events_lock);
        complete_wait(scheduler, link, SCHEDULER_INTERRUPTED);
        x64_spin_release(&s_events_lock);
      }
    } else if (info.state != THREAD_READY) {
      status = SCHEDULER_IN_USE;
    }
    if (status == SCHEDULER_OK) {
      thread->user_cancel_requested = true;
    }
  }
  cpu_irq_restore(irq);
  return status;
}

uint64_t scheduler_expire_waits(Scheduler* scheduler) {
  if (scheduler->wait_head == NULL) {
    return SCHEDULER_NO_DEADLINE;
  }
  WaitClock clock = {0};
  x64_spin_acquire(&s_events_lock);
  uint64_t earliest = refresh_locked(scheduler, &clock);
  x64_spin_release(&s_events_lock);
  return earliest;
}

bool scheduler_has_shared_waits(const Scheduler* scheduler) {
  for (const KernelThread* thread = scheduler->wait_head; thread != NULL;
       thread = thread->wait.next) {
    // Immutable while queued, including after a remote grant until local delivery.
    if (thread->wait.shared) {
      return true;
    }
  }
  return false;
}

bool scheduler_break_deadlock(Scheduler* scheduler) {
  if (scheduler->wait_head == NULL) {
    return false;
  }
  x64_spin_acquire(&s_events_lock);
  complete_wait(scheduler, &scheduler->wait_head, SCHEDULER_WOULD_DEADLOCK);
  x64_spin_release(&s_events_lock);
  return true;
}

static KernelEvent** find_event(const KernelEvent* event) {
  KernelEvent** link = &s_events;
  while (*link != NULL && *link != event) {
    link = &(*link)->next;
  }
  return link;
}

static uint64_t wait_now(WaitClock* clock) {
  if (!clock->sampled) {
    if (clock_now_ns(&clock->ns) != CLOCK_OK) {
      hal_halt();
    }
    clock->sampled = true;
  }
  return clock->ns;
}

static KernelThread* first_eligible(const KernelEvent* event, WaitClock* clock) {
  for (KernelThread* thread = event->head; thread != NULL; thread = thread->wait.event_next) {
    uint64_t deadline = thread->wait.deadline_ns;
    if (deadline == SCHEDULER_NO_DEADLINE || deadline > wait_now(clock)) {
      return thread;
    }
    // An expired node on a foreign queue remains linked until its owner
    // resolves it. It cannot consume this signal while waiting for its tick.
  }
  return NULL;
}

static uint64_t refresh_locked(Scheduler* scheduler, WaitClock* clock) {
  uint64_t earliest = SCHEDULER_NO_DEADLINE;
  KernelThread** link = &scheduler->wait_head;
  while (*link != NULL) {
    const ThreadWait* wait = &(*link)->wait;
    if (wait->result == SCHEDULER_OK) {
      complete_wait(scheduler, link, SCHEDULER_OK);
      continue;
    }
    uint64_t deadline = wait->deadline_ns;
    if (deadline != SCHEDULER_NO_DEADLINE && deadline <= wait_now(clock)) {
      complete_wait(scheduler, link, wait->event == NULL ? SCHEDULER_OK : SCHEDULER_TIMED_OUT);
      continue;
    }
    if (deadline < earliest) {
      earliest = deadline;
    }
    link = &(*link)->wait.next;
  }
  return earliest;
}

static void enqueue_wait(Scheduler* scheduler, KernelEvent* event, uint64_t deadline) {
  KernelThread* thread = scheduler->current;
  thread->state = THREAD_WAITING;
  thread->wait = (ThreadWait){.event = event, .deadline_ns = deadline, .result = SCHEDULER_CORRUPT};
  *scheduler->wait_tail = thread;
  scheduler->wait_tail = &thread->wait.next;
  if (event != NULL) {
    thread->wait.shared = event->shared;
    thread->wait.event_link = event->tail;
    *event->tail = thread;
    event->tail = &thread->wait.event_next;
  }
}

static void detach_event(KernelThread* thread) {
  ThreadWait* wait = &thread->wait;
  if (wait->event == NULL) {
    return;
  }
  *wait->event_link = wait->event_next;
  if (wait->event_next == NULL) {
    wait->event->tail = wait->event_link;
  } else {
    wait->event_next->wait.event_link = wait->event_link;
  }
  wait->event = NULL;
  wait->event_next = NULL;
  wait->event_link = NULL;
}

static void complete_wait(Scheduler* scheduler, KernelThread** link, SchedulerStatus result) {
  KernelThread* thread = *link;
  *link = thread->wait.next;
  if (*link == NULL) {
    scheduler->wait_tail = link;
  }
  detach_event(thread);
  thread->wait = (ThreadWait){.result = result};
  scheduler_enqueue_ready(scheduler, thread);
}

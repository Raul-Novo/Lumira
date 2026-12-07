// SPDX-License-Identifier: MIT
#include "wait_probe.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/clock.h"
#include "lumira/diagnostic.h"
#include "lumira/irq_state.h"
#include "lumira/local_timer.h"
#include "lumira/scheduler.h"
#include "lumira/timer.h"

enum {
  WAIT_PROBE_STACK = 65536,
};

typedef struct WaitProbe {
  Scheduler* scheduler;
  KernelEvent* event;
  KernelThread* thread;
  uint64_t deadline_ns;
  SchedulerStatus outcome;
} WaitProbe;

static const uint64_t k_short_ns = UINT64_C(20000000);
static const uint64_t k_long_ns = UINT64_C(1000000000);

static bool test_event_fifo(Scheduler* scheduler);
static bool test_expiration_before_signal(Scheduler* scheduler);
static bool test_earliest_deadline(Scheduler* scheduler);
static bool test_deadlock(Scheduler* scheduler);
static bool deadline_after(uint64_t interval, uint64_t* out_deadline);
static void wait_worker(void* argument);
static void timeout_worker(void* argument);
static void sleeper_worker(void* argument);
static void unsignaling_worker(void* argument);
static bool spawn_waiter(WaitProbe* waiter, KernelThreadEntry entry);
static bool is_waiter(const WaitProbe* waiter, KernelThreadState state);
static bool reap_waiter(const WaitProbe* waiter, SchedulerStatus outcome);

bool kernel_wait_probe(Scheduler* scheduler) {
  if (cpu_irq_enabled() || !test_event_fifo(scheduler)) {
    return false;
  }
  static const char k_fifo[] = "SCHEDULER:WAIT:FIFO:OK\r\n";
  diag_write(k_fifo, sizeof k_fifo - 1);
  if (!test_expiration_before_signal(scheduler) || !test_earliest_deadline(scheduler)) {
    return false;
  }
  static const char k_deadline[] = "SCHEDULER:WAIT:DEADLINE:OK\r\n";
  diag_write(k_deadline, sizeof k_deadline - 1);
  if (!test_deadlock(scheduler) || cpu_irq_enabled()) {
    return false;
  }
  static const char k_deadlock[] = "SCHEDULER:WAIT:DEADLOCK:OK\r\n";
  diag_write(k_deadlock, sizeof k_deadlock - 1);
  return true;
}

static bool test_event_fifo(Scheduler* scheduler) {
  KernelEvent* event;
  KernelEvent* other;
  if (scheduler_event_create(scheduler, &event) != SCHEDULER_OK ||
      scheduler_event_create(scheduler, &other) != SCHEDULER_OK ||
      scheduler_event_signal(scheduler, event) != SCHEDULER_OK ||
      scheduler_event_signal(scheduler, event) != SCHEDULER_OK ||
      scheduler_wait_until(scheduler, event, 0) != SCHEDULER_OK ||
      scheduler_wait_until(scheduler, event, 0) != SCHEDULER_TIMED_OUT ||
      scheduler_wait_until(scheduler, NULL, 0) != SCHEDULER_OK ||
      scheduler_wait_until(scheduler, NULL, SCHEDULER_NO_DEADLINE) != SCHEDULER_INVALID_ARGUMENT) {
    return false;
  }
  WaitProbe first = {.scheduler = scheduler, .event = event, .deadline_ns = SCHEDULER_NO_DEADLINE};
  WaitProbe middle = {.scheduler = scheduler, .event = other, .deadline_ns = SCHEDULER_NO_DEADLINE};
  WaitProbe last = first;
  if (!spawn_waiter(&first, wait_worker) || !spawn_waiter(&middle, wait_worker) ||
      !spawn_waiter(&last, wait_worker) || scheduler_yield(scheduler) != SCHEDULER_OK ||
      !is_waiter(&first, THREAD_WAITING) || !is_waiter(&middle, THREAD_WAITING) ||
      !is_waiter(&last, THREAD_WAITING) ||
      scheduler_reap(scheduler, first.thread) != SCHEDULER_IN_USE ||
      scheduler_event_destroy(scheduler, event) != SCHEDULER_IN_USE ||
      scheduler_event_signal(scheduler, event) != SCHEDULER_OK ||
      !is_waiter(&first, THREAD_READY) || !is_waiter(&middle, THREAD_WAITING) ||
      !is_waiter(&last, THREAD_WAITING) || scheduler_yield(scheduler) != SCHEDULER_OK ||
      !reap_waiter(&first, SCHEDULER_OK)) {
    return false;
  }
  // Remove the tail waiter while the unrelated waiter stays in the list.
  // Once readied, a waiter no longer borrows the event, even before it resumes.
  return (scheduler_event_signal(scheduler, event) == SCHEDULER_OK &&
          scheduler_event_destroy(scheduler, event) == SCHEDULER_OK &&
          scheduler_event_signal(scheduler, other) == SCHEDULER_OK &&
          scheduler_event_destroy(scheduler, other) == SCHEDULER_OK &&
          scheduler_yield(scheduler) == SCHEDULER_OK && reap_waiter(&last, SCHEDULER_OK) &&
          reap_waiter(&middle, SCHEDULER_OK)) != 0;
}

static bool test_expiration_before_signal(Scheduler* scheduler) {
  KernelEvent* event;
  if (scheduler_event_create(scheduler, &event) != SCHEDULER_OK) {
    return false;
  }
  WaitProbe waiter = {.scheduler = scheduler, .event = event};
  if (!spawn_waiter(&waiter, timeout_worker) || scheduler_yield(scheduler) != SCHEDULER_OK ||
      !is_waiter(&waiter, THREAD_WAITING)) {
    return false;
  }
  // Wait for the device with the boot thread still runnable, avoiding any
  // scheduler boundary before issuing the signal. The signal must see expiry.
  uint64_t now;
  do {
    if (!timer_idle_until(waiter.deadline_ns) || clock_now_ns(&now) != CLOCK_OK) {
      return false;
    }
  } while (now < waiter.deadline_ns);
  return (scheduler_event_signal(scheduler, event) == SCHEDULER_OK &&
          scheduler_wait_until(scheduler, event, 0) == SCHEDULER_OK &&
          scheduler_wait_until(scheduler, event, 0) == SCHEDULER_TIMED_OUT &&
          scheduler_event_destroy(scheduler, event) == SCHEDULER_OK &&
          scheduler_yield(scheduler) == SCHEDULER_OK &&
          reap_waiter(&waiter, SCHEDULER_TIMED_OUT)) != 0;
}

static bool test_earliest_deadline(Scheduler* scheduler) {
  KernelEvent* event;
  uint64_t late;
  if (scheduler_event_create(scheduler, &event) != SCHEDULER_OK ||
      !deadline_after(k_long_ns, &late)) {
    return false;
  }
  WaitProbe sleeper = {.scheduler = scheduler, .event = event};
  uint64_t ticks = hal_local_timer_ticks();
  uint64_t now;
  // The boot thread inserts the later deadline first. The other thread's
  // shorter sleep must arm the idle timer while both contexts are blocked.
  if (!spawn_waiter(&sleeper, sleeper_worker) ||
      scheduler_wait_until(scheduler, event, late) != SCHEDULER_OK ||
      clock_now_ns(&now) != CLOCK_OK || now < sleeper.deadline_ns || now >= late ||
      hal_local_timer_ticks() == ticks || !reap_waiter(&sleeper, SCHEDULER_OK)) {
    return false;
  }
  // Now exercise idle on the current stack, where no context frame exists.
  ticks = hal_local_timer_ticks();
  uint64_t timeout;
  if (!deadline_after(k_short_ns, &timeout) ||
      scheduler_wait_until(scheduler, event, timeout) != SCHEDULER_TIMED_OUT ||
      clock_now_ns(&now) != CLOCK_OK || now < timeout || hal_local_timer_ticks() == ticks ||
      scheduler_event_destroy(scheduler, event) != SCHEDULER_OK) {
    return false;
  }
  static const char k_ticks[] = "SCHEDULER:WAIT:IDLE_IRQS=";
  diag_value(k_ticks, sizeof k_ticks - 1, hal_local_timer_ticks() - ticks);
  return true;
}

static bool test_deadlock(Scheduler* scheduler) {
  KernelEvent* event;
  if (scheduler_event_create(scheduler, &event) != SCHEDULER_OK) {
    return false;
  }
  WaitProbe waiter = {.scheduler = scheduler, .event = event, .deadline_ns = SCHEDULER_NO_DEADLINE};
  if (!spawn_waiter(&waiter, wait_worker) ||
      scheduler_wait_until(scheduler, event, SCHEDULER_NO_DEADLINE) != SCHEDULER_WOULD_DEADLOCK ||
      !is_waiter(&waiter, THREAD_WAITING) ||
      scheduler_event_signal(scheduler, event) != SCHEDULER_OK ||
      scheduler_yield(scheduler) != SCHEDULER_OK || !reap_waiter(&waiter, SCHEDULER_OK)) {
    return false;
  }
  WaitProbe exiting = {.scheduler = scheduler, .event = event};
  return (spawn_waiter(&exiting, unsignaling_worker) &&
          scheduler_wait_until(scheduler, event, SCHEDULER_NO_DEADLINE) ==
              SCHEDULER_WOULD_DEADLOCK &&
          reap_waiter(&exiting, SCHEDULER_OK) &&
          scheduler_event_destroy(scheduler, event) == SCHEDULER_OK) != 0;
}

static bool deadline_after(uint64_t interval, uint64_t* out_deadline) {
  uint64_t now;
  if (clock_now_ns(&now) != CLOCK_OK || interval >= SCHEDULER_NO_DEADLINE - now) {
    return false;
  }
  *out_deadline = now + interval;
  return true;
}

static void wait_worker(void* argument) {
  WaitProbe* waiter = argument;
  waiter->outcome = scheduler_wait_until(waiter->scheduler, waiter->event, waiter->deadline_ns);
}

static void timeout_worker(void* argument) {
  WaitProbe* waiter = argument;
  if (deadline_after(k_short_ns, &waiter->deadline_ns)) {
    wait_worker(waiter);
  }
}

static void sleeper_worker(void* argument) {
  WaitProbe* sleeper = argument;
  uint64_t now;
  if (deadline_after(k_short_ns, &sleeper->deadline_ns) &&
      scheduler_wait_until(sleeper->scheduler, NULL, sleeper->deadline_ns) == SCHEDULER_OK &&
      clock_now_ns(&now) == CLOCK_OK && now >= sleeper->deadline_ns) {
    sleeper->outcome = scheduler_event_signal(sleeper->scheduler, sleeper->event);
  }
}

static void unsignaling_worker(void* argument) {
  WaitProbe* worker = argument;
  worker->outcome = SCHEDULER_OK;
}

static bool spawn_waiter(WaitProbe* waiter, KernelThreadEntry entry) {
  waiter->outcome = SCHEDULER_CORRUPT;
  return scheduler_spawn(waiter->scheduler, WAIT_PROBE_STACK, entry, waiter, &waiter->thread) ==
         SCHEDULER_OK;
}

static bool is_waiter(const WaitProbe* waiter, KernelThreadState state) {
  KernelThreadInfo info;
  return (scheduler_thread_info(waiter->scheduler, waiter->thread, &info) == SCHEDULER_OK &&
          info.state == state) != 0;
}

static bool reap_waiter(const WaitProbe* waiter, SchedulerStatus outcome) {
  return (is_waiter(waiter, THREAD_FINISHED) && waiter->outcome == outcome &&
          scheduler_reap(waiter->scheduler, waiter->thread) == SCHEDULER_OK) != 0;
}

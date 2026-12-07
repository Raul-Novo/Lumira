// SPDX-License-Identifier: MIT
#include "event_probe.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/smp_state.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"
#include "lumira/scheduler.h"
#include "lumira/timer.h"
#include "smp_execution_probe.h"

enum {
  EVENT_PROBE_STACK = 16384,
};

typedef enum ProbeStage {
  PROBE_EVENT = 1,
  PROBE_SPAWN,
  PROBE_BATCH,
  PROBE_REAP,
  PROBE_CLOCK,
  PROBE_ARM,
  PROBE_REMOTE_ACCESS,
  PROBE_REMOTE_WAIT,
  PROBE_REMOTE_SIGNAL,
  PROBE_REMOTE_IPI,
  PROBE_FIFO,
  PROBE_PINNED,
  PROBE_DEADLINE,
  PROBE_PENDING,
  PROBE_RETAINED,
  PROBE_IRQ_TIMER,
  PROBE_IRQ_CONTEXT,
  PROBE_IRQ_SIGNAL,
} ProbeStage;

typedef struct EventReceiver {
  const SmpExecutionTarget* target;
  KernelEvent* event;
  KernelThread* waiter;
  uint32_t armed;
} EventReceiver;

typedef struct EventRoundTrip {
  Scheduler* primary;
  EventReceiver receiver;
  KernelEvent* local_only;
} EventRoundTrip;

typedef struct PeerTrial {
  EventReceiver receiver;
  Scheduler* sender;
} PeerTrial;

typedef struct DeadlineTrial {
  Scheduler* primary;
  Scheduler* secondary;
  KernelEvent* event;
  uint32_t armed;
  uint64_t early;
  uint64_t late;
  SchedulerStatus first;
  SchedulerStatus second;
} DeadlineTrial;

typedef struct IrqEventTrial {
  Scheduler* scheduler;
  KernelEvent* event;
  KernelEvent* local_only;
  unsigned int remaining;
} IrqEventTrial;

static const uint64_t k_probe_timeout_ns = UINT64_C(1000000000);
static const uint64_t k_probe_tick_ns = UINT64_C(1000000);
static const uint64_t k_probe_first_ns = UINT64_C(20000000);
static const uint64_t k_probe_grace_ns = UINT64_C(120000000);

static void check(bool condition, ProbeStage stage);
static uint64_t sample_ns(void);
static uint64_t wake_count(void);
static void await_flag(const uint32_t* word);
static void await_ipi(Scheduler* scheduler, uint64_t before);
static bool has_state(Scheduler* scheduler, const KernelThread* thread, KernelThreadState state);
static KernelThread* spawn(Scheduler* scheduler, KernelThreadEntry entry, void* argument);
static SchedulerBatch submit(Scheduler* scheduler);
static KernelEvent* create_shared(Scheduler* primary);
static void check_retained(Scheduler* primary, KernelEvent* event);
static void irq_event_on_tick(void* argument, bool from_user);
static void arm_irq_event(void* argument);
static void ap_irq_wait_then_signal(void* argument);
static void test_irq_local(Scheduler* primary, KernelEvent* local_only);
static void test_irq_remote(Scheduler* primary, const SmpExecutionTarget* target);
static void
round_trip(Scheduler* primary, const SmpExecutionTarget* target, KernelEvent* local_only);
static void ap_wait_then_signal(void* argument);
static void ap_confirm_wait(void* argument);
static void receive_event(const EventReceiver* receiver);
static void peer_wait(void* argument);
static void peer_signal(void* argument);
static void peer_transfer(Scheduler* primary, const SmpExecutionTarget* targets);
static void bsp_signal_oldest(void* argument);
static void deadline_race(Scheduler* primary, Scheduler* secondary, KernelEvent* local_only);
static void wait_early(void* argument);
static void wait_late(void* argument);
static void signal_at_deadline(void* argument);

bool kernel_event_probe(Scheduler* primary, const SmpExecutionTarget* targets, size_t count) {
  if (primary == NULL || (count != 0 && targets == NULL) || cpu_irq_enabled()) {
    return false;
  }
  KernelEvent* local_only = NULL;
  check(scheduler_event_create(primary, &local_only) == SCHEDULER_OK, PROBE_EVENT);
  test_irq_local(primary, local_only);
  if (count != 0) {
    test_irq_remote(primary, &targets[0]);
  }
  if (count == 0) {
    KernelEvent* shared = create_shared(primary);
    check_retained(primary, shared);
    check(scheduler_event_destroy(primary, shared) == SCHEDULER_OK, PROBE_EVENT);
  }
  for (size_t i = 0; i < count; ++i) {
    round_trip(primary, &targets[i], local_only);
    static const char k_cpu[] = "SCHEDULER:EVENT:REMOTE:CPU=";
    diag_value(k_cpu, sizeof k_cpu - 1, targets[i].id);
  }
  if (count != 0) {
    deadline_race(primary, targets[0].scheduler, local_only);
    static const char k_deadline[] = "SCHEDULER:EVENT:REMOTE:DEADLINE:OK\r\n";
    diag_write(k_deadline, sizeof k_deadline - 1);
  }
  if (count > 1) {
    peer_transfer(primary, targets);
    static const char k_peer[] = "SCHEDULER:EVENT:REMOTE:PEER:OK\r\n";
    diag_write(k_peer, sizeof k_peer - 1);
  }
  check(scheduler_event_destroy(primary, local_only) == SCHEDULER_OK, PROBE_EVENT);
  static const char k_ok[] = "SCHEDULER:EVENT:SHARED:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
  return true;
}

static void
round_trip(Scheduler* primary, const SmpExecutionTarget* target, KernelEvent* local_only) {
  KernelEvent* event = create_shared(primary);
  EventRoundTrip trial = {primary, {.target = target, .event = event}, local_only};
  Scheduler* secondary = target->scheduler;
  trial.receiver.waiter = spawn(secondary, ap_wait_then_signal, &trial);
  KernelThread* coordinator = spawn(secondary, ap_confirm_wait, &trial.receiver);
  KernelThread* sender = spawn(primary, bsp_signal_oldest, &trial);
  SchedulerBatch batch = submit(secondary);
  await_flag(&trial.receiver.armed);
  uint64_t before = wake_count();

  // The AP queued first. A local sender can run only after this stack queues
  // on the same event. The AP consumes the first signal and returns one.
  check(scheduler_wait_until(primary, event, SCHEDULER_NO_DEADLINE) == SCHEDULER_OK,
        PROBE_REMOTE_WAIT);
  await_ipi(primary, before);
  check(scheduler_wait_secondary(secondary, batch) == SCHEDULER_OK, PROBE_BATCH);
  check((!cpu_irq_enabled()) != 0, PROBE_PINNED);
  check(scheduler_reap(primary, sender) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(secondary, trial.receiver.waiter) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(secondary, coordinator) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_TIMED_OUT, PROBE_FIFO);
  check_retained(primary, event);
  check(scheduler_event_destroy(primary, event) == SCHEDULER_OK, PROBE_EVENT);
}

static void ap_wait_then_signal(void* argument) {
  EventRoundTrip* trial = argument;
  Scheduler* secondary = trial->receiver.target->scheduler;
  check(scheduler_wait_until(secondary, trial->local_only, 0) == SCHEDULER_INVALID_EVENT,
        PROBE_REMOTE_ACCESS);
  check(scheduler_event_signal(secondary, trial->local_only) == SCHEDULER_INVALID_EVENT,
        PROBE_REMOTE_ACCESS);
  receive_event(&trial->receiver);
  check(scheduler_event_signal(secondary, trial->receiver.event) == SCHEDULER_OK,
        PROBE_REMOTE_SIGNAL);
}

static void ap_confirm_wait(void* argument) {
  EventReceiver* receiver = argument;
  check(has_state(receiver->target->scheduler, receiver->waiter, THREAD_WAITING), PROBE_ARM);
  x64_ap_store_state(&receiver->armed, 1);
}

static void bsp_signal_oldest(void* argument) {
  EventRoundTrip* trial = argument;
  KernelEvent* event = trial->receiver.event;
  check(scheduler_event_destroy(trial->primary, event) == SCHEDULER_IN_USE, PROBE_PENDING);
  check(scheduler_event_signal(trial->primary, event) == SCHEDULER_OK, PROBE_REMOTE_SIGNAL);
}

static void receive_event(const EventReceiver* receiver) {
  Scheduler* scheduler = receiver->target->scheduler;
  check((cpu_irq_enabled() && cpu_xapic_id() == receiver->target->id) != 0, PROBE_PINNED);
  uint64_t before = wake_count();
  check(scheduler_wait_until(scheduler, receiver->event, SCHEDULER_NO_DEADLINE) == SCHEDULER_OK,
        PROBE_REMOTE_WAIT);
  check(cpu_irq_enabled(), PROBE_PINNED);
  await_ipi(scheduler, before);
}

static void peer_transfer(Scheduler* primary, const SmpExecutionTarget* targets) {
  KernelEvent* event = create_shared(primary);
  Scheduler* receiver = targets[0].scheduler;
  Scheduler* sender = targets[1].scheduler;
  PeerTrial trial = {{.target = &targets[0], .event = event}, sender};
  trial.receiver.waiter = spawn(receiver, peer_wait, &trial.receiver);
  KernelThread* coordinator = spawn(receiver, ap_confirm_wait, &trial.receiver);
  KernelThread* producer = spawn(sender, peer_signal, &trial);
  SchedulerBatch receiving_batch = submit(receiver);
  SchedulerBatch sending_batch = submit(sender);
  check(scheduler_wait_secondary(sender, sending_batch) == SCHEDULER_OK, PROBE_BATCH);
  check(scheduler_wait_secondary(receiver, receiving_batch) == SCHEDULER_OK, PROBE_BATCH);
  check(scheduler_reap(receiver, trial.receiver.waiter) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(receiver, coordinator) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(sender, producer) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_OK, PROBE_RETAINED);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_TIMED_OUT, PROBE_RETAINED);
  check(scheduler_event_destroy(primary, event) == SCHEDULER_OK, PROBE_EVENT);
}

static void peer_wait(void* argument) {
  receive_event(argument);
}

static void peer_signal(void* argument) {
  const PeerTrial* trial = argument;
  await_flag(&trial->receiver.armed);
  // The first signal grants the sole wait. The next two retain one signal.
  for (unsigned int i = 0; i < 3; ++i) {
    check(scheduler_event_signal(trial->sender, trial->receiver.event) == SCHEDULER_OK,
          PROBE_REMOTE_SIGNAL);
  }
}

static void deadline_race(Scheduler* primary, Scheduler* secondary, KernelEvent* local_only) {
  DeadlineTrial trial = {.primary = primary,
                         .secondary = secondary,
                         .event = create_shared(primary),
                         .first = SCHEDULER_CORRUPT,
                         .second = SCHEDULER_CORRUPT};
  KernelThread* expired = spawn(primary, wait_early, &trial);
  KernelThread* live = spawn(primary, wait_late, &trial);
  KernelThread* sender = spawn(secondary, signal_at_deadline, &trial);
  SchedulerBatch batch = submit(secondary);
  check(scheduler_yield(primary) == SCHEDULER_OK, PROBE_ARM);
  check((has_state(primary, expired, THREAD_WAITING) && has_state(primary, live, THREAD_WAITING)) !=
            0,
        PROBE_ARM);
  x64_ap_store_state(&trial.armed, 1);

  // Stay on the BSP boot stack with IRQs masked. The AP must select a live
  // waiter even when the expired predecessor is still linked on this CPU.
  check(scheduler_wait_secondary(secondary, batch) == SCHEDULER_OK, PROBE_BATCH);
  check((has_state(primary, expired, THREAD_WAITING) && has_state(primary, live, THREAD_WAITING)) !=
            0,
        PROBE_PENDING);
  check(scheduler_event_destroy(primary, trial.event) == SCHEDULER_IN_USE, PROBE_PENDING);
  while (sample_ns() < trial.late) {
    x64_cpu_relax();
  }
  // A local signal refreshes the waits without switching to the workers.
  // Both workers must return their saved outcomes after the event is destroyed.
  check(scheduler_event_signal(primary, local_only) == SCHEDULER_OK, PROBE_DEADLINE);
  check(scheduler_wait_until(primary, local_only, 0) == SCHEDULER_OK, PROBE_RETAINED);
  check((has_state(primary, expired, THREAD_READY) && has_state(primary, live, THREAD_READY)) != 0,
        PROBE_PENDING);
  check(scheduler_wait_until(primary, trial.event, 0) == SCHEDULER_TIMED_OUT, PROBE_FIFO);
  check(scheduler_event_destroy(primary, trial.event) == SCHEDULER_OK, PROBE_EVENT);
  check(scheduler_yield(primary) == SCHEDULER_OK, PROBE_DEADLINE);
  check((trial.first == SCHEDULER_TIMED_OUT && trial.second == SCHEDULER_OK) != 0, PROBE_DEADLINE);
  check(scheduler_reap(primary, expired) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(primary, live) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(secondary, sender) == SCHEDULER_OK, PROBE_REAP);
}

static void wait_early(void* argument) {
  DeadlineTrial* trial = argument;
  trial->early = sample_ns() + k_probe_first_ns;
  trial->late = trial->early + k_probe_grace_ns;
  trial->first = scheduler_wait_until(trial->primary, trial->event, trial->early);
}

static void wait_late(void* argument) {
  DeadlineTrial* trial = argument;
  trial->second = scheduler_wait_until(trial->primary, trial->event, trial->late);
}

static void signal_at_deadline(void* argument) {
  DeadlineTrial* trial = argument;
  await_flag(&trial->armed);
  check(scheduler_wait_until(trial->secondary, NULL, trial->early) == SCHEDULER_OK, PROBE_DEADLINE);
  check(sample_ns() < trial->late, PROBE_DEADLINE);
  check(scheduler_event_signal(trial->secondary, trial->event) == SCHEDULER_OK,
        PROBE_REMOTE_SIGNAL);
}

static void irq_event_on_tick(void* argument, bool from_user) {
  check((!from_user) != 0, PROBE_IRQ_CONTEXT);
  IrqEventTrial* trial = argument;
  check((!cpu_irq_enabled()) != 0, PROBE_IRQ_CONTEXT);
  if (trial->remaining == 0) {
    return;
  }
  if (trial->local_only != NULL) {
    check(scheduler_event_signal_from_irq(trial->scheduler, trial->local_only) ==
              SCHEDULER_INVALID_EVENT,
          PROBE_IRQ_SIGNAL);
  }
  do {
    check(scheduler_event_signal_from_irq(trial->scheduler, trial->event) == SCHEDULER_OK,
          PROBE_IRQ_SIGNAL);
    --trial->remaining;
  } while (trial->remaining != 0);
  check((!cpu_irq_enabled()) != 0, PROBE_IRQ_CONTEXT);
}

static void test_irq_local(Scheduler* primary, KernelEvent* local_only) {
  KernelEvent* event = create_shared(primary);
  CpuIrqState irq = cpu_irq_save();
  cpu_irq_enable();
  check((scheduler_event_signal_from_irq(primary, event) == SCHEDULER_INVALID_ARGUMENT &&
         cpu_irq_enabled()) != 0,
        PROBE_IRQ_CONTEXT);
  cpu_irq_restore(irq);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_TIMED_OUT, PROBE_IRQ_SIGNAL);

  IrqEventTrial trial = {primary, event, local_only, 3};
  check(timer_start_periodic(k_probe_tick_ns, irq_event_on_tick, &trial), PROBE_IRQ_TIMER);
  // This stack enters the wait with IF=0. The callback can run only once
  // the dispatcher idles, so its first signal must grant the queued wait.
  check(scheduler_wait_until(primary, event, sample_ns() + k_probe_timeout_ns) == SCHEDULER_OK,
        PROBE_IRQ_SIGNAL);
  check((!cpu_irq_enabled() && trial.remaining == 0) != 0, PROBE_IRQ_CONTEXT);
  check(timer_stop_periodic(), PROBE_IRQ_TIMER);
  check(scheduler_wait_until(primary, local_only, 0) == SCHEDULER_TIMED_OUT, PROBE_IRQ_SIGNAL);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_OK, PROBE_RETAINED);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_TIMED_OUT, PROBE_RETAINED);
  check(scheduler_event_destroy(primary, event) == SCHEDULER_OK, PROBE_EVENT);
  static const char k_ok[] = "SCHEDULER:EVENT:IRQ:LOCAL:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
}

static void arm_irq_event(void* argument) {
  check(timer_start_periodic(k_probe_tick_ns, irq_event_on_tick, argument), PROBE_IRQ_TIMER);
}

static void ap_irq_wait_then_signal(void* argument) {
  const EventReceiver* receiver = argument;
  receive_event(receiver);
  IrqEventTrial trial = {receiver->target->scheduler, receiver->event, NULL, 1};
  CpuIrqState irq = cpu_irq_save();
  arm_irq_event(&trial);
  uint64_t started = sample_ns();
  while (trial.remaining != 0) {
    check(sample_ns() - started < k_probe_timeout_ns, PROBE_IRQ_TIMER);
    cpu_irq_idle_once();
  }
  check(timer_stop_periodic(), PROBE_IRQ_TIMER);
  cpu_irq_restore(irq);
  check(cpu_irq_enabled(), PROBE_IRQ_CONTEXT);
}

static void test_irq_remote(Scheduler* primary, const SmpExecutionTarget* target) {
  Scheduler* secondary = target->scheduler;
  KernelEvent* event = create_shared(primary);
  EventReceiver receiver = {.target = target, .event = event};
  IrqEventTrial trial = {primary, event, NULL, 1};
  receiver.waiter = spawn(secondary, ap_irq_wait_then_signal, &receiver);
  KernelThread* coordinator = spawn(secondary, ap_confirm_wait, &receiver);
  KernelThread* sender = spawn(primary, arm_irq_event, &trial);
  SchedulerBatch batch = submit(secondary);
  await_flag(&receiver.armed);

  // The AP queued first. The BSP worker arms the timer only after the BSP
  // stack also queues, so each IRQ must grant a pending wait on the other CPU.
  uint64_t before = wake_count();
  check(scheduler_wait_until(primary, event, sample_ns() + k_probe_timeout_ns) == SCHEDULER_OK,
        PROBE_IRQ_SIGNAL);
  check((!cpu_irq_enabled() && trial.remaining == 0) != 0, PROBE_IRQ_CONTEXT);
  check(timer_stop_periodic(), PROBE_IRQ_TIMER);
  await_ipi(primary, before);
  check(scheduler_wait_secondary(secondary, batch) == SCHEDULER_OK, PROBE_BATCH);
  check(scheduler_reap(primary, sender) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(secondary, receiver.waiter) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_reap(secondary, coordinator) == SCHEDULER_OK, PROBE_REAP);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_TIMED_OUT, PROBE_IRQ_SIGNAL);
  check(scheduler_event_destroy(primary, event) == SCHEDULER_OK, PROBE_EVENT);
  static const char k_ok[] = "SCHEDULER:EVENT:IRQ:REMOTE:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
}

static void check_retained(Scheduler* primary, KernelEvent* event) {
  check(scheduler_event_signal(primary, event) == SCHEDULER_OK, PROBE_RETAINED);
  check(scheduler_event_signal(primary, event) == SCHEDULER_OK, PROBE_RETAINED);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_OK, PROBE_RETAINED);
  check(scheduler_wait_until(primary, event, 0) == SCHEDULER_TIMED_OUT, PROBE_RETAINED);
}

static KernelEvent* create_shared(Scheduler* primary) {
  KernelEvent* event = NULL;
  check(scheduler_event_create_shared(primary, &event) == SCHEDULER_OK, PROBE_EVENT);
  return event;
}

static KernelThread* spawn(Scheduler* scheduler, KernelThreadEntry entry, void* argument) {
  KernelThread* thread = NULL;
  check(scheduler_spawn(scheduler, EVENT_PROBE_STACK, entry, argument, &thread) == SCHEDULER_OK,
        PROBE_SPAWN);
  return thread;
}

static SchedulerBatch submit(Scheduler* scheduler) {
  SchedulerBatch batch = 0;
  check(scheduler_submit_secondary(scheduler, 0, &batch) == SCHEDULER_OK, PROBE_BATCH);
  return batch;
}

static bool has_state(Scheduler* scheduler, const KernelThread* thread, KernelThreadState state) {
  KernelThreadInfo info;
  return (scheduler_thread_info(scheduler, thread, &info) == SCHEDULER_OK && info.state == state) !=
         0;
}

static uint64_t sample_ns(void) {
  uint64_t now = 0;
  check(clock_sample_ns(&now) == CLOCK_OK, PROBE_CLOCK);
  return now;
}

static uint64_t wake_count(void) {
  uint64_t count = 0;
  CpuIrqState irq = cpu_irq_save();
  bool read = hal_local_apic_wake_count(&count);
  cpu_irq_restore(irq);
  check(read, PROBE_REMOTE_IPI);
  return count;
}

static void await_flag(const uint32_t* word) {
  uint64_t started = sample_ns();
  while (x64_ap_load_state(word) == 0) {
    check(sample_ns() - started < k_probe_timeout_ns, PROBE_ARM);
    x64_cpu_relax();
  }
}

static void await_ipi(Scheduler* scheduler, uint64_t before) {
  uint64_t started = sample_ns();
  while (wake_count() == before) {
    uint64_t now = sample_ns();
    check(now - started < k_probe_timeout_ns, PROBE_REMOTE_IPI);
    check(scheduler_wait_until(scheduler, NULL, now + k_probe_tick_ns) == SCHEDULER_OK,
          PROBE_REMOTE_IPI);
  }
}

static void check(bool condition, ProbeStage stage) {
  if (!condition) {
    static const char k_error[] = "SCHEDULER:EVENT:FAIL:PROBE=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)stage);
    hal_halt();  // Another CPU may still borrow the probe's stack records.
  }
}

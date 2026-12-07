// SPDX-License-Identifier: MIT
#include "lumira/user_thread.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/user_probe.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"
#include "lumira/scheduler.h"
#include "lumira/user_service.h"
#include "lumira/vmm.h"
#include "scheduler_internal.h"

typedef struct UserThreadRun {
  X64UserCall call;
  X64UserSaved* suspended;
  X64UserExit exit;
  X64UserServiceJob job;
  bool ran;
} UserThreadRun;

static bool valid_mappings(const UserThreadStart* start);
static SchedulerStatus
run_user(Scheduler* scheduler, const UserThreadStart* start, UserThreadResult* out_result);
static void run_slice(void* context);

bool scheduler_user_available(const Scheduler* scheduler) {
  if (!scheduler_is_bsp(scheduler)) {
    return false;
  }
  CpuIrqState irq = cpu_irq_save();
  bool active = scheduler->preemption_active;
  cpu_irq_restore(irq);
  return active;
}

SchedulerStatus scheduler_run_user(Scheduler* scheduler,
                                   const UserThreadStart* start,
                                   UserThreadResult* out_result) {
  if (!scheduler_is_bsp(scheduler) || start == NULL || out_result == NULL) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  CpuIrqState irq = cpu_irq_save();
  SchedulerStatus status = run_user(scheduler, start, out_result);
  cpu_irq_restore(irq);
  return status;
}

static SchedulerStatus
run_user(Scheduler* scheduler, const UserThreadStart* start, UserThreadResult* out_result) {
  if (scheduler->current == &scheduler->boot || scheduler->current->state != THREAD_RUNNING ||
      !scheduler->preemption_active) {
    return SCHEDULER_NOT_RUNNING;
  }
  if (!valid_mappings(start)) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  UserThreadRun run = {
      .call = {.entry = start->entry,
               .stack_top = start->stack_top,
               .argument = start->argument,
               .kernel_base = start->interrupt_stack.address,
               .kernel_top = start->interrupt_stack.address + start->interrupt_stack.size,
               .service = start->service,
               .service_context = start->service_context},
  };
  UserServiceHandler complete = start->complete_service;
  run.call.job = complete == NULL ? NULL : &run.job;
  Vmm* address_space = start->address_space;
  const KernelThread* worker = scheduler->current;
  uint64_t preemptions = 0;
  // A cancelled worker reaches here only on its kernel stack and root.
  while (!worker->user_cancel_requested) {
    VmmStatus status = vmm_with_user_root(address_space, run_slice, &run);
    if (status == VMM_CORRUPT) {
      hal_halt();  // A failed CR3 restore cannot return to arbitrary callers.
    }
    if (status != VMM_OK || !run.ran) {
      return SCHEDULER_INVALID_ARGUMENT;
    }
    if (run.suspended == NULL) {
      break;
    }
    if (run.job.pending) {
      if (complete == NULL) {
        hal_halt();
      }
      // Both CR3 and the BSP transition lease are back in kernel ownership.
      run.job.reply = complete(start->service_context, &run.job.request);
      if (run.job.reply.action == USER_SERVICE_INTERRUPTED && !worker->user_cancel_requested) {
        hal_halt();
      }
      run.job.pending = false;
    } else {
      scheduler_reschedule_user(scheduler);
      ++preemptions;
    }
    if (!scheduler->preemption_active) {
      return SCHEDULER_NOT_RUNNING;
    }
  }
  // The architecture fills the exit record only on a user exit or fault.
  *out_result = (UserThreadResult){.exited = run.exit.completed,
                                   .cancelled = worker->user_cancel_requested,
                                   .code = run.exit.code,
                                   .vector = run.exit.vector,
                                   .error = run.exit.error,
                                   .address = run.exit.address,
                                   .instruction = run.exit.instruction,
                                   .preemptions = preemptions};
  return SCHEDULER_OK;
}

static bool valid_mappings(const UserThreadStart* start) {
  VmmMapping mapping;
  return (start->stack_top != 0 &&
          start->interrupt_stack.size <= UINTPTR_MAX - start->interrupt_stack.address &&
          vmm_query(start->address_space, start->entry, &mapping) == VMM_OK && mapping.user &&
          mapping.access == VMM_READ_EXECUTE &&
          vmm_query(start->address_space, start->stack_top - 1, &mapping) == VMM_OK &&
          mapping.user && mapping.access == VMM_READ_WRITE &&
          vmm_query(start->address_space, start->interrupt_stack.address, &mapping) == VMM_OK &&
          !mapping.user && mapping.access == VMM_READ_WRITE) != 0;
}

static void run_slice(void* context) {
  UserThreadRun* run = context;
  run->ran = x64_run_user_slice(&run->call, true, &run->suspended, &run->exit);
}

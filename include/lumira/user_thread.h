// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/scheduler.h"
#include "lumira/user_service.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

typedef struct UserThreadStart {
  Vmm* address_space;
  VmRegion interrupt_stack;
  uintptr_t entry;
  uintptr_t stack_top;
  uintptr_t argument;
  UserServiceHandler service;
  UserServiceHandler complete_service;  // Optional work on the owning kernel thread.
  void* service_context;  // Borrowed for the entire run. Both fields null select diagnostics.
} UserThreadStart;

typedef struct UserThreadResult {
  bool exited;
  bool cancelled;
  uint64_t code;
  uint64_t vector;
  uint64_t error;
  uint64_t address;
  uint64_t instruction;
  uint64_t preemptions;
} UserThreadResult;

// Current caller is on the BSP and its scheduler has an active quantum.
[[nodiscard]] bool scheduler_user_available(const Scheduler* scheduler);

// Run on an ordinary BSP thread while scheduler preemption is active. Borrows
// a private user root and an exclusive guarded RW/NX transition stack. Keep
// the mapped user code, stack and transition stack live through the call.
// A timer may dispatch another thread. A user exit or fault returns a result;
// the caller remains responsible for the resources. Refusal preserves output.
[[nodiscard]] SchedulerStatus scheduler_run_user(Scheduler* scheduler,
                                                 const UserThreadStart* start,
                                                 UserThreadResult* out_result);

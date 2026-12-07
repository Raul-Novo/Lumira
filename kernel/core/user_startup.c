// SPDX-License-Identifier: MIT
#include "user_startup.h"

#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/user_probe.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/pmm.h"
#include "lumira/scheduler.h"
#include "lumira/user_thread.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "startup.h"

enum {
  PROBE_USER_CS = 0x33,
  PROBE_GP = 13,
  PROBE_PF = 14,
  PROBE_THREAD_STACK = 32768,
  PROBE_EXIT_CODE = 0x6c,
  PROBE_MAX_DISPATCHES = 1024,
};
static const uint64_t k_user_quantum_ns = UINT64_C(10000000);
static const uint64_t k_page_present = UINT64_C(1);
static const uint64_t k_page_write = UINT64_C(2);
static const uint64_t k_page_user = UINT64_C(4);
static const uint64_t k_page_fetch = UINT64_C(16);
static const uintptr_t k_code = UINT64_C(0x400000);
static const uintptr_t k_stack = UINT64_C(0x402000);
static const uint64_t k_privileged_flags = UINT64_C(0x67700);  // TF, IF, DF, IOPL, NT, VM, AC.

typedef struct UserCase {
  const unsigned char* entry;
  uintptr_t argument;
  uintptr_t expected_instruction;
  uint64_t vector;
  uint64_t error;
  uintptr_t address;
} UserCase;

typedef struct UserTrial {
  VmRegion kernel_stack;
  const volatile uint64_t* last_user_word;
  bool passed;
} UserTrial;

typedef struct UserWorker {
  Scheduler* scheduler;
  UserThreadStart start;
  UserThreadResult result;
  bool passed;
} UserWorker;

static bool
with_pages(Vmm* kernel, VmArena* arena, Pmm* physical, uint64_t direct_map, VmRegion kernel_stack);
static bool initialize_pages(uint64_t direct_map, uint64_t code_page, uint64_t stack_page);
static bool check_layout(Vmm* kernel, const Vmm* user, VmRegion kernel_stack);
static uintptr_t user_code(const unsigned char* label);
static void run_cases(void* context);
static bool
test_user_scheduling(Vmm* user, VmArena* arena, VmRegion kernel_stack, volatile uint64_t* mailbox);
static bool collect_user_worker(Scheduler* scheduler,
                                KernelThread* thread,
                                VmArena* arena,
                                volatile uint64_t* mailbox);
static void run_user_worker(void* argument);
static bool exit_matches(const UserCase* test, const X64UserCall* call, const X64UserExit* exit);
static void report_failure(size_t index, const X64UserExit* exit);

bool kernel_user_probe(Vmm* kernel, VmArena* arena, Pmm* physical, uint64_t direct_map) {
  PmmStats before;
  VmmStats kernel_before;
  VmRegion kernel_stack;
  if (pmm_get_stats(physical, &before) != PMM_OK ||
      vmm_get_stats(kernel, &kernel_before) != VMM_OK ||
      vm_arena_allocate(arena, X64_USER_KERNEL_STACK_BYTES, &kernel_stack) != VM_ARENA_OK) {
    return false;
  }
  bool passed = with_pages(kernel, arena, physical, direct_map, kernel_stack);
  PmmStats after;
  VmmStats kernel_after;
  if (vm_arena_free(arena, kernel_stack) != VM_ARENA_OK || !passed ||
      pmm_get_stats(physical, &after) != PMM_OK || pmm_check(physical) != PMM_OK ||
      after.free_pages != before.free_pages || after.allocated_pages != before.allocated_pages ||
      vmm_get_stats(kernel, &kernel_after) != VMM_OK ||
      kernel_after.root_physical != kernel_before.root_physical ||
      kernel_after.table_pages != kernel_before.table_pages ||
      kernel_after.mapped_pages != kernel_before.mapped_pages || !kernel_after.active) {
    return false;
  }
  static const char k_success[] = "USER:RECLAIMED:OK\r\n";
  diag_write(k_success, sizeof k_success - 1);
  return true;
}

static bool
with_pages(Vmm* kernel, VmArena* arena, Pmm* physical, uint64_t direct_map, VmRegion kernel_stack) {
  uint64_t code_page;
  uint64_t stack_page;
  if (pmm_allocate(physical, &code_page) != PMM_OK) {
    return false;
  }
  if (pmm_allocate(physical, &stack_page) != PMM_OK) {
    if (pmm_free(physical, code_page) != PMM_OK) {
      static const char k_failure[] = "USER:FAIL:FREE\r\n";
      diag_write(k_failure, sizeof k_failure - 1);
    }
    return false;
  }
  Vmm* user = NULL;
  const volatile uint64_t* last_word =
      (const volatile uint64_t*)(uintptr_t)(direct_map + stack_page + PMM_PAGE_SIZE -
                                            sizeof(uint64_t));
  UserTrial trial = {.kernel_stack = kernel_stack, .last_user_word = last_word};
  volatile uint64_t* mailbox = (volatile uint64_t*)(uintptr_t)(direct_map + stack_page);
  bool passed = (initialize_pages(direct_map, code_page, stack_page) &&
                 vmm_create_user(kernel, &user) == VMM_OK &&
                 vmm_map(user, k_code, code_page, VMM_READ_EXECUTE) == VMM_OK &&
                 vmm_map(user, k_stack, stack_page, VMM_READ_WRITE) == VMM_OK &&
                 check_layout(kernel, user, kernel_stack) &&
                 vmm_with_user_root(user, run_cases, &trial) == VMM_OK && trial.passed &&
                 test_user_scheduling(user, arena, kernel_stack, mailbox)) != 0;
  if (user != NULL && vmm_destroy(user) != VMM_OK) {
    return false;  // Mapped data must stay owned until its root is destroyed.
  }
  PmmStatus stack_status = pmm_free(physical, stack_page);
  PmmStatus code_status = pmm_free(physical, code_page);
  return (passed && stack_status == PMM_OK && code_status == PMM_OK) != 0;
}

static bool initialize_pages(uint64_t direct_map, uint64_t code_page, uint64_t stack_page) {
  uintptr_t start = (uintptr_t)k_x64_user_probe_start;
  uintptr_t end = (uintptr_t)k_x64_user_probe_end;
  if (end <= start || end - start > PMM_PAGE_SIZE) {
    return false;
  }
  unsigned char* code = (unsigned char*)(uintptr_t)(direct_map + code_page);
  unsigned char* stack = (unsigned char*)(uintptr_t)(direct_map + stack_page);
  size_t bytes = end - start;
  for (size_t i = 0; i < PMM_PAGE_SIZE; ++i) {
    // Only initialized pages can be exposed to the user root.
    code[i] = i < bytes ? k_x64_user_probe_start[i] : 0;
    stack[i] = 0;
  }
  return true;
}

static bool check_layout(Vmm* kernel, const Vmm* user, VmRegion kernel_stack) {
  VmmMapping mapping;
  return (vmm_query(user, k_code, &mapping) == VMM_OK && mapping.user &&
          mapping.access == VMM_READ_EXECUTE && vmm_query(user, k_stack, &mapping) == VMM_OK &&
          mapping.user && mapping.access == VMM_READ_WRITE &&
          vmm_query(user, kernel_stack.address, &mapping) == VMM_OK && !mapping.user &&
          mapping.access == VMM_READ_WRITE &&
          vmm_query(user, k_stack - PMM_PAGE_SIZE, &mapping) == VMM_NOT_MAPPED &&
          vmm_query(user, k_stack + PMM_PAGE_SIZE, &mapping) == VMM_NOT_MAPPED &&
          vmm_query(kernel, k_code, &mapping) == VMM_NOT_MAPPED &&
          vmm_query(kernel, k_stack, &mapping) == VMM_NOT_MAPPED) != 0;
}

static uintptr_t user_code(const unsigned char* label) {
  return k_code + ((uintptr_t)label - (uintptr_t)k_x64_user_probe_start);
}

static void run_cases(void* context) {
  UserTrial* trial = context;
  uintptr_t kernel_address = (uintptr_t)&k_code;
  uintptr_t guard = k_stack - sizeof(uint64_t);
  const UserCase cases[] = {
      {k_x64_user_signal, 0, user_code(k_x64_user_signal_resume), X64_USER_PROBE_VECTOR, 0, 0},
      {k_x64_user_read,
       kernel_address,
       user_code(k_x64_user_read),
       PROBE_PF,
       k_page_present | k_page_user,
       kernel_address},
      {k_x64_user_write,
       k_code,
       user_code(k_x64_user_write),
       PROBE_PF,
       k_page_present | k_page_write | k_page_user,
       k_code},
      {k_x64_user_execute,
       k_stack,
       k_stack,
       PROBE_PF,
       k_page_present | k_page_user | k_page_fetch,
       k_stack},
      {k_x64_user_read, guard, user_code(k_x64_user_read), PROBE_PF, k_page_user, guard},
      {k_x64_user_io, 0, user_code(k_x64_user_io), PROBE_GP, 0, 0},
  };
  X64UserCall call = {
      .stack_top = k_stack + PMM_PAGE_SIZE,
      .kernel_base = trial->kernel_stack.address,
      .kernel_top = trial->kernel_stack.address + trial->kernel_stack.size,
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
    call.entry = user_code(cases[i].entry);
    call.argument = cases[i].argument;
    X64UserExit exit = {0};
    if (!x64_run_user_probe(&call, &exit) || !exit_matches(&cases[i], &call, &exit) ||
        *trial->last_user_word != PROBE_USER_CS) {
      report_failure(i + 1, &exit);
      return;
    }
    static const char k_case[] = "USER:CASE:OK=";
    diag_value(k_case, sizeof k_case - 1, i + 1);
  }
  static const char k_cpl[] = "USER:CPL3:OK\r\n";
  diag_write(k_cpl, sizeof k_cpl - 1);
  trial->passed = true;
}

static bool
test_user_scheduling(Vmm* user, VmArena* arena, VmRegion kernel_stack, volatile uint64_t* mailbox) {
  Scheduler* scheduler = kernel_scheduler_get();
  UserWorker trial = {.scheduler = scheduler,
                      .start = {.address_space = user,
                                .interrupt_stack = kernel_stack,
                                .entry = user_code(k_x64_user_worker),
                                .stack_top = k_stack + PMM_PAGE_SIZE,
                                .argument = k_stack}};
  if (scheduler_start_preemption(scheduler, k_user_quantum_ns) != SCHEDULER_OK) {
    return false;
  }
  KernelThread* thread;
  if (scheduler_spawn(scheduler, PROBE_THREAD_STACK, run_user_worker, &trial, &thread) !=
      SCHEDULER_OK) {
    if (scheduler_stop_preemption(scheduler) != SCHEDULER_OK) {
      hal_halt();
    }
    return false;
  }
  bool collected = collect_user_worker(scheduler, thread, arena, mailbox);
  if (scheduler_stop_preemption(scheduler) != SCHEDULER_OK ||
      scheduler_reap(scheduler, thread) != SCHEDULER_OK) {
    hal_halt();
  }
  if (!collected || !trial.passed) {
    static const char k_failure[] = "USER:SCHEDULER:FAIL:VECTOR=";
    diag_value(k_failure, sizeof k_failure - 1, trial.result.vector);
    return false;
  }
  static const char k_preemptions[] = "USER:SCHEDULER:PREEMPTIONS=";
  static const char k_success[] = "USER:SCHEDULER:EXIT:OK\r\n";
  diag_value(k_preemptions, sizeof k_preemptions - 1, trial.result.preemptions);
  diag_write(k_success, sizeof k_success - 1);
  return true;
}

static bool collect_user_worker(Scheduler* scheduler,
                                KernelThread* thread,
                                VmArena* arena,
                                volatile uint64_t* mailbox) {
  bool released = false;
  bool mapped = false;
  for (unsigned int i = 0; i < PROBE_MAX_DISPATCHES; ++i) {
    KernelThreadInfo info;
    if (scheduler_thread_info(scheduler, thread, &info) != SCHEDULER_OK) {
      hal_halt();
    }
    if (info.state == THREAD_FINISHED) {
      return (released && mapped) != 0;
    }
    if (mailbox[0] == 1 && !released) {
      // The user loop can only be here while its IRQ is suspended. Allocate
      // a kernel page to exercise mapping changes with a dormant child.
      VmRegion scratch;
      mapped = (vm_arena_allocate(arena, PMM_PAGE_SIZE, &scratch) == VM_ARENA_OK &&
                vm_arena_free(arena, scratch) == VM_ARENA_OK) != 0;
      mailbox[1] = 1;
      released = true;
    }
    if (scheduler_yield(scheduler) != SCHEDULER_OK) {
      hal_halt();
    }
  }
  hal_halt();  // The worker still owns the borrowed startup and stack.
}

static void run_user_worker(void* argument) {
  UserWorker* trial = argument;
  if (scheduler_run_user(trial->scheduler, &trial->start, &trial->result) != SCHEDULER_OK ||
      !trial->result.exited || trial->result.vector != X64_USER_PROBE_VECTOR ||
      trial->result.code != PROBE_EXIT_CODE || trial->result.error != 0 ||
      trial->result.instruction != user_code(k_x64_user_worker_exit) ||
      trial->result.preemptions == 0) {
    return;
  }
  // A fault ends this user invocation. The same kernel worker remains alive.
  uintptr_t guard = k_stack - sizeof(uint64_t);
  UserThreadStart fault = trial->start;
  fault.entry = user_code(k_x64_user_read);
  fault.argument = guard;
  UserThreadResult stopped;
  trial->passed =
      (scheduler_run_user(trial->scheduler, &fault, &stopped) == SCHEDULER_OK && !stopped.exited &&
       stopped.vector == PROBE_PF && stopped.error == k_page_user && stopped.address == guard &&
       stopped.instruction == fault.entry && stopped.code == 0) != 0;
}

static bool exit_matches(const UserCase* test, const X64UserCall* call, const X64UserExit* exit) {
  uintptr_t expected_stack =
      call->stack_top - (test->vector == X64_USER_PROBE_VECTOR ? sizeof(uint64_t) : 0);
  return (exit->vector == test->vector && exit->error == test->error &&
          exit->address == test->address && exit->instruction == test->expected_instruction &&
          exit->stack == expected_stack && (exit->flags & k_privileged_flags) == 0) != 0;
}

static void report_failure(size_t index, const X64UserExit* exit) {
  static const char k_index[] = "USER:FAIL:CASE=";
  static const char k_vector[] = "USER:FAIL:VECTOR=";
  static const char k_error[] = "USER:FAIL:ERROR=";
  static const char k_address[] = "USER:FAIL:ADDR=";
  static const char k_rip[] = "USER:FAIL:RIP=";
  static const char k_rsp[] = "USER:FAIL:RSP=";
  static const char k_flags[] = "USER:FAIL:FLAGS=";
  diag_value(k_index, sizeof k_index - 1, index);
  diag_value(k_vector, sizeof k_vector - 1, exit->vector);
  diag_value(k_error, sizeof k_error - 1, exit->error);
  diag_value(k_address, sizeof k_address - 1, exit->address);
  diag_value(k_rip, sizeof k_rip - 1, exit->instruction);
  diag_value(k_rsp, sizeof k_rsp - 1, exit->stack);
  diag_value(k_flags, sizeof k_flags - 1, exit->flags);
}

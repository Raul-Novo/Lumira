// SPDX-License-Identifier: MIT
#include "native_probe.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../apps/native_probe/protocol.h"
#include "../arch/x86_64/user_probe.h"
#include "address_windows.h"
#include "lumira/boot.h"
#include "lumira/clock.h"
#include "lumira/diagnostic.h"
#include "lumira/heap.h"
#include "lumira/ipc.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/process.h"
#include "lumira/scheduler.h"
#include "lumira/user_image.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "module_startup.h"
#include "startup.h"

enum {
  PROBE_GP_FAULT = 13,
  PROBE_PAGE_FAULT = 14,
  PROBE_LEGACY_SELECTOR_ERROR = ((unsigned)X64_USER_PROBE_VECTOR << 3U) | 2U,
  PROBE_PF_USER_READ = 4,
  PROBE_HOME_BYTES = 32,
  PROBE_PRIVATE_HANDLES = 2,
  PROBE_HANDLE_CAPACITY = 16,
};

static const uint64_t k_window = KERNEL_WINDOW_NATIVE_PROBE;
static const uint64_t k_retry_window = KERNEL_WINDOW_PROCESS_TEST;
static const uint64_t k_quantum_ns = UINT64_C(10000000);
static const uint64_t k_wait_ns = UINT64_C(2000000000);

typedef struct ProcessProbe {
  ProcessId first;
  ProcessId second;
  ProcessId fault;
  ProcessId legacy;
} ProcessProbe;

typedef struct ProbeAccounting {
  PmmStats physical;
  HeapStats heap;
  VmArenaStats arena;
  VmmStats virtual_memory;
} ProbeAccounting;

static bool test_processes(ProcessManager* manager,
                           Scheduler* scheduler,
                           const UserImageMemory* memory,
                           const unsigned char* source,
                           size_t bytes);
static bool prepare_processes(ProcessManager* manager,
                              const unsigned char* source,
                              size_t bytes,
                              ProcessProbe* probe);
static bool
wait_for_processes(ProcessManager* manager, const ProcessProbe* probe, uint64_t deadline);
static bool expect_exit(ProcessManager* manager,
                        ProcessId id,
                        uint64_t deadline,
                        uint64_t expected,
                        size_t expected_handles);
static bool test_shared_event(ProcessManager* manager,
                              Scheduler* scheduler,
                              const unsigned char* source,
                              size_t bytes);
static bool test_grant_rollback(ProcessManager* manager, ProcessId id, KernelEvent* event);
static bool test_message_channel(ProcessManager* manager,
                                 Scheduler* scheduler,
                                 const unsigned char* source,
                                 size_t bytes,
                                 bool send_messages);
static bool
test_created_channel(ProcessManager* manager, const unsigned char* source, size_t bytes);
typedef enum TransferTrial {
  TRANSFER_ACCEPT,
  TRANSFER_ABANDON,
  TRANSFER_CLOSED,
} TransferTrial;
static bool test_endpoint_transfer(ProcessManager* manager,
                                   Scheduler* scheduler,
                                   const unsigned char* source,
                                   size_t bytes,
                                   TransferTrial trial);
static bool test_service_bootstrap(ProcessManager* manager,
                                   Scheduler* scheduler,
                                   const unsigned char* source,
                                   size_t bytes);
static bool test_cancellation(ProcessManager* manager,
                              Scheduler* scheduler,
                              const unsigned char* source,
                              size_t bytes);
static bool test_slice_cancellation(ProcessManager* manager,
                                    Scheduler* scheduler,
                                    const unsigned char* source,
                                    size_t bytes,
                                    ProcessId early);
static bool expect_cancelled(ProcessManager* manager,
                             ProcessId id,
                             uint64_t deadline,
                             size_t handles,
                             ProcessInfo* out);
static bool
await_event_wait(ProcessManager* manager, Scheduler* scheduler, ProcessId id, uint64_t deadline);
static bool expect_fault(ProcessManager* manager, ProcessId id, uint64_t deadline);
static bool expect_legacy_denied(ProcessManager* manager, ProcessId id, uint64_t deadline);
static bool test_launch_retry(const UserImageMemory* memory,
                              Scheduler* scheduler,
                              const unsigned char* source,
                              size_t bytes,
                              uint64_t deadline);
static bool accounting(const UserImageMemory* memory, VmArena* arena, ProbeAccounting* out);
static bool reclaimed(const ProbeAccounting* before, const ProbeAccounting* after);
static bool failure(const char* stage, size_t bytes);

bool kernel_native_probe_prepare(const BootInfo* info,
                                 Vmm* kernel,
                                 const MemoryRange* ranges,
                                 size_t count,
                                 uint64_t image_size,
                                 NativeProbeFile* out) {
  KernelModule module;
  KernelModuleStatus status = kernel_module_lookup(info,
                                                   ranges,
                                                   count,
                                                   image_size,
                                                   "lumira-user-probe-v1",
                                                   USER_IMAGE_MAX_BYTES,
                                                   &module);
  if (status != KERNEL_MODULE_OK || !kernel_module_map(kernel, k_window, &module)) {
    static const char k_failure[] = "USER:PE:FAIL:MODULE=";
    diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
    return false;
  }
  *out = (NativeProbeFile){module.bytes, module.span};
  return true;
}

bool kernel_native_probe_run(Vmm* kernel,
                             VmArena* arena,
                             Pmm* physical,
                             uint64_t direct_map,
                             const NativeProbeFile* file) {
  UserImageMemory memory = {kernel_heap_get(), physical, kernel, direct_map};
  const unsigned char* source = (const unsigned char*)(uintptr_t)k_window;
  Scheduler* scheduler = kernel_scheduler_get();
  ProbeAccounting before;
  ProbeAccounting after;
  ProcessManager* manager;
  if (!accounting(&memory, arena, &before) ||
      process_manager_create(scheduler, arena, &memory, &manager) != PROCESS_OK ||
      !test_processes(manager, scheduler, &memory, source, file->bytes) ||
      process_manager_destroy(manager) != PROCESS_OK || !accounting(&memory, arena, &after) ||
      !reclaimed(&before, &after) || pmm_check(physical) != PMM_OK) {
    static const char k_stage[] = "LIFECYCLE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  for (uint64_t offset = 0; offset < file->span; offset += PMM_PAGE_SIZE) {
    if (vmm_unmap(kernel, k_window + offset) != VMM_OK) {
      return false;
    }
  }
  static const char k_exit[] = "USER:PE:EXIT=";
  static const char k_reclaimed[] = "USER:PE:RECLAIMED:OK\r\n";
  diag_value(k_exit, sizeof k_exit - 1, NATIVE_PROBE_SUCCESS);
  diag_write(k_reclaimed, sizeof k_reclaimed - 1);
  return true;
}

static bool test_processes(ProcessManager* manager,
                           Scheduler* scheduler,
                           const UserImageMemory* memory,
                           const unsigned char* source,
                           size_t bytes) {
  ProcessProbe probe;
  uint64_t now;
  if (!prepare_processes(manager, source, bytes, &probe) ||
      scheduler_start_preemption(scheduler, k_quantum_ns) != SCHEDULER_OK ||
      clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "PREPARE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  if (!wait_for_processes(manager, &probe, deadline) ||
      !test_launch_retry(memory, scheduler, source, bytes, deadline) ||
      !test_shared_event(manager, scheduler, source, bytes) ||
      !test_message_channel(manager, scheduler, source, bytes, true) ||
      !test_message_channel(manager, scheduler, source, bytes, false) ||
      !test_created_channel(manager, source, bytes) ||
      !test_endpoint_transfer(manager, scheduler, source, bytes, TRANSFER_ACCEPT) ||
      !test_endpoint_transfer(manager, scheduler, source, bytes, TRANSFER_ABANDON) ||
      !test_endpoint_transfer(manager, scheduler, source, bytes, TRANSFER_CLOSED) ||
      !test_service_bootstrap(manager, scheduler, source, bytes) ||
      !test_cancellation(manager, scheduler, source, bytes)) {
    return false;
  }
  return scheduler_stop_preemption(scheduler) == SCHEDULER_OK;
}

static bool prepare_processes(ProcessManager* manager,
                              const unsigned char* source,
                              size_t bytes,
                              ProcessProbe* probe) {
  ProcessId unused = UINT64_MAX;
  ProcessInfo snapshot = {.id = UINT64_MAX};
  if (process_create(manager, source, 2, &unused) != PROCESS_INVALID_FORMAT ||
      unused != UINT64_MAX || process_create(manager, source, bytes, &unused) != PROCESS_OK ||
      process_query(manager, unused, &snapshot) != PROCESS_OK ||
      snapshot.state != PROCESS_CREATED ||
      process_start(manager, unused, NATIVE_PROBE_ARGUMENT) != PROCESS_BAD_STATE ||
      process_wait(manager, unused, 0, &snapshot) != PROCESS_BAD_STATE ||
      process_manager_destroy(manager) != PROCESS_BUSY ||
      process_close(manager, unused) != PROCESS_OK ||
      process_query(manager, unused, &snapshot) != PROCESS_NOT_FOUND) {
    return false;
  }
  return (process_create(manager, source, bytes, &probe->first) == PROCESS_OK &&
          probe->first > unused &&
          process_create(manager, source, bytes, &probe->second) == PROCESS_OK &&
          probe->second > probe->first &&
          process_create(manager, source, bytes, &probe->fault) == PROCESS_OK &&
          probe->fault > probe->second &&
          process_create(manager, source, bytes, &probe->legacy) == PROCESS_OK &&
          probe->legacy > probe->fault) != 0;
}

static bool
wait_for_processes(ProcessManager* manager, const ProcessProbe* probe, uint64_t deadline) {
  ProcessInfo snapshot = {.id = UINT64_MAX};
  if (process_start(manager, probe->first, NATIVE_PROBE_ARGUMENT) != PROCESS_OK ||
      process_start(manager, probe->fault, NATIVE_PROBE_FAULT_ARGUMENT) != PROCESS_OK ||
      process_start(manager, probe->legacy, NATIVE_PROBE_LEGACY_ARGUMENT) != PROCESS_OK ||
      process_start(manager, probe->second, NATIVE_PROBE_SECOND_ARGUMENT) != PROCESS_OK ||
      process_start(manager, probe->first, NATIVE_PROBE_ARGUMENT) != PROCESS_BAD_STATE ||
      process_close(manager, probe->first) != PROCESS_BUSY ||
      process_wait(manager, probe->first, 0, &snapshot) != PROCESS_TIMED_OUT ||
      snapshot.id != UINT64_MAX || process_query(manager, probe->first, &snapshot) != PROCESS_OK ||
      snapshot.state != PROCESS_ACTIVE ||
      process_query(manager, probe->second, &snapshot) != PROCESS_OK ||
      snapshot.state != PROCESS_ACTIVE) {
    static const char k_stage[] = "START";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_timeout[] = "PROCESS:WAIT:TIMEOUT:OK\r\n";
  diag_write(k_timeout, sizeof k_timeout - 1);

  if (!expect_fault(manager, probe->fault, deadline) ||
      !expect_legacy_denied(manager, probe->legacy, deadline) ||
      !expect_exit(manager,
                   probe->second,
                   deadline,
                   NATIVE_PROBE_SECOND_SUCCESS,
                   PROBE_PRIVATE_HANDLES) ||
      !expect_exit(manager, probe->first, deadline, NATIVE_PROBE_SUCCESS, PROBE_PRIVATE_HANDLES)) {
    return false;
  }
  static const char k_second[] = "PROCESS:EXIT:SECOND=";
  static const char k_isolation[] = "PROCESS:ISOLATION:OK\r\n";
  diag_value(k_second, sizeof k_second - 1, NATIVE_PROBE_SECOND_SUCCESS);
  diag_write(k_isolation, sizeof k_isolation - 1);
  static const char k_native[] = "NATIVE:ABI:OK\r\n";
  diag_write(k_native, sizeof k_native - 1);
  static const char k_objects[] = "PROCESS:OBJECTS:OK\r\n";
  diag_write(k_objects, sizeof k_objects - 1);
  static const char k_events[] = "PROCESS:EVENTS:OK\r\n";
  diag_write(k_events, sizeof k_events - 1);
  if (process_close(manager, probe->second) != PROCESS_OK ||
      process_close(manager, probe->fault) != PROCESS_OK ||
      process_close(manager, probe->legacy) != PROCESS_OK ||
      process_close(manager, probe->second) != PROCESS_NOT_FOUND ||
      process_query(manager, probe->second, &snapshot) != PROCESS_NOT_FOUND ||
      !expect_exit(manager, probe->first, 0, NATIVE_PROBE_SUCCESS, PROBE_PRIVATE_HANDLES) ||
      process_close(manager, probe->first) != PROCESS_OK) {
    static const char k_stage[] = "CLOSE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_handles[] = "PROCESS:HANDLES:OK\r\n";
  diag_write(k_handles, sizeof k_handles - 1);
  return true;
}

static bool expect_exit(ProcessManager* manager,
                        ProcessId id,
                        uint64_t deadline,
                        uint64_t expected,
                        size_t expected_handles) {
  ProcessInfo info = {0};
  ProcessStatus status = process_wait(manager, id, deadline, &info);
  if (status != PROCESS_OK || info.id != id || info.state != PROCESS_EXITED ||
      info.execution_status != SCHEDULER_OK || !info.execution.exited ||
      info.execution.vector != X64_NATIVE_CALL_VECTOR || info.execution.code != (expected ^ id) ||
      info.execution.error != 0 || info.execution.address != 0 ||
      info.handles_closed_on_exit != expected_handles) {
    static const char k_status[] = "PROCESS:FAIL:WAIT=";
    static const char k_vector[] = "PROCESS:FAIL:EXIT_VECTOR=";
    static const char k_code[] = "PROCESS:FAIL:EXIT_CODE=";
    diag_value(k_status, sizeof k_status - 1, (uint64_t)status);
    diag_value(k_vector, sizeof k_vector - 1, info.execution.vector);
    diag_value(k_code, sizeof k_code - 1, info.execution.code);
    static const char k_handles[] = "PROCESS:FAIL:HANDLES_CLOSED=";
    diag_value(k_handles, sizeof k_handles - 1, info.handles_closed_on_exit);
    return false;
  }
  return true;
}

static bool expect_fault(ProcessManager* manager, ProcessId id, uint64_t deadline) {
  ProcessInfo info = {0};
  if (process_wait(manager, id, deadline, &info) != PROCESS_OK || info.id != id ||
      info.state != PROCESS_FAULTED || info.execution_status != SCHEDULER_OK ||
      info.execution.exited || info.execution.vector != PROBE_PAGE_FAULT ||
      info.execution.error != PROBE_PF_USER_READ || info.execution.address == 0 ||
      info.execution.address % PMM_PAGE_SIZE != PMM_PAGE_SIZE - PROBE_HOME_BYTES ||
      info.handles_closed_on_exit != 1) {
    static const char k_vector[] = "PROCESS:FAIL:FAULT_VECTOR=";
    static const char k_address[] = "PROCESS:FAIL:FAULT_ADDRESS=";
    diag_value(k_vector, sizeof k_vector - 1, info.execution.vector);
    diag_value(k_address, sizeof k_address - 1, info.execution.address);
    return false;
  }
  static const char k_vector[] = "PROCESS:FAULT:VECTOR=";
  diag_value(k_vector, sizeof k_vector - 1, info.execution.vector);
  return true;
}

static bool expect_legacy_denied(ProcessManager* manager, ProcessId id, uint64_t deadline) {
  ProcessInfo info = {0};
  if (process_wait(manager, id, deadline, &info) != PROCESS_OK || info.id != id ||
      info.state != PROCESS_FAULTED || info.execution_status != SCHEDULER_OK ||
      info.execution.exited || info.execution.vector != PROBE_GP_FAULT ||
      info.execution.error != PROBE_LEGACY_SELECTOR_ERROR || info.execution.address != 0 ||
      info.handles_closed_on_exit != 0) {
    static const char k_stage[] = "LEGACY_GATE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_gate[] = "NATIVE:LEGACY_GATE:DENIED\r\n";
  diag_write(k_gate, sizeof k_gate - 1);
  return true;
}

static bool test_launch_retry(const UserImageMemory* memory,
                              Scheduler* scheduler,
                              const unsigned char* source,
                              size_t bytes,
                              uint64_t deadline) {
  // The arena holds precisely one transition stack and its guards. A
  // temporary allocation forces lack of virtual space without exhausting RAM.
  const uint64_t capacity = X64_USER_KERNEL_STACK_BYTES + (2U * PMM_PAGE_SIZE);
  VmArena* arena;
  VmRegion occupying;
  ProcessManager* manager;
  ProcessId id;
  ProcessInfo info;
  if (vm_arena_create(memory->physical,
                      memory->kernel,
                      memory->direct_map,
                      k_retry_window,
                      capacity,
                      &arena) != VM_ARENA_OK ||
      vm_arena_allocate(arena, PMM_PAGE_SIZE, &occupying) != VM_ARENA_OK ||
      process_manager_create(scheduler, arena, memory, &manager) != PROCESS_OK ||
      process_create(manager, source, bytes, &id) != PROCESS_OK ||
      process_start(manager, id, NATIVE_PROBE_ARGUMENT) != PROCESS_NO_MEMORY ||
      process_query(manager, id, &info) != PROCESS_OK || info.state != PROCESS_CREATED ||
      vm_arena_free(arena, occupying) != VM_ARENA_OK ||
      process_start(manager, id, NATIVE_PROBE_ARGUMENT) != PROCESS_OK ||
      !expect_exit(manager, id, deadline, NATIVE_PROBE_SUCCESS, PROBE_PRIVATE_HANDLES) ||
      process_close(manager, id) != PROCESS_OK || process_manager_destroy(manager) != PROCESS_OK ||
      vm_arena_destroy(arena) != VM_ARENA_OK) {
    static const char k_stage[] = "RETRY";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_retry[] = "PROCESS:RETRY:OK\r\n";
  diag_write(k_retry, sizeof k_retry - 1);
  return true;
}

static bool test_shared_event(ProcessManager* manager,
                              Scheduler* scheduler,
                              const unsigned char* source,
                              size_t bytes) {
  ProcessId waiter;
  ProcessId signaler;
  ProcessId abandoned;
  KernelEvent* event;
  uint64_t wait_handle;
  uint64_t signal_handle;
  uint64_t now;
  if (process_create(manager, source, bytes, &waiter) != PROCESS_OK ||
      process_create(manager, source, bytes, &signaler) != PROCESS_OK ||
      process_create(manager, source, bytes, &abandoned) != PROCESS_OK ||
      scheduler_event_create(scheduler, &event) != SCHEDULER_OK ||
      process_grant_event(manager, waiter, event, PROCESS_EVENT_WAIT, &wait_handle) != PROCESS_OK ||
      process_grant_event(manager, signaler, event, PROCESS_EVENT_SIGNAL, &signal_handle) !=
          PROCESS_OK ||
      wait_handle == signal_handle || !test_grant_rollback(manager, abandoned, event) ||
      clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "SHARED_EVENT_SETUP";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  uint64_t refused = UINT64_MAX;
  if (process_start(manager, waiter, wait_handle) != PROCESS_OK ||
      !await_event_wait(manager, scheduler, waiter, deadline) ||
      process_grant_event(manager, waiter, event, PROCESS_EVENT_SIGNAL, &refused) !=
          PROCESS_BAD_STATE ||
      refused != UINT64_MAX || process_close(manager, waiter) != PROCESS_BUSY ||
      scheduler_event_destroy(scheduler, event) != SCHEDULER_OK) {
    static const char k_stage[] = "SHARED_EVENT_WAIT";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_waiting[] = "PROCESS:SHARED_EVENT:WAITING\r\n";
  diag_write(k_waiting, sizeof k_waiting - 1);
  // No sender is runnable until the waiter is observed on its wait queue.
  if (process_start(manager, signaler, signal_handle) != PROCESS_OK ||
      !expect_exit(manager, signaler, deadline, NATIVE_PROBE_SIGNALED, 0) ||
      !expect_exit(manager, waiter, deadline, NATIVE_PROBE_WAITED, 1) ||
      process_close(manager, signaler) != PROCESS_OK ||
      process_close(manager, waiter) != PROCESS_OK) {
    static const char k_stage[] = "SHARED_EVENT_SIGNAL";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_ok[] = "PROCESS:SHARED_EVENT:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
  return true;
}

static bool test_grant_rollback(ProcessManager* manager, ProcessId id, KernelEvent* event) {
  for (size_t i = 0; i < PROBE_HANDLE_CAPACITY; ++i) {
    uint64_t handle;
    if (process_grant_event(manager, id, event, PROCESS_EVENT_WAIT, &handle) != PROCESS_OK) {
      return false;
    }
  }
  uint64_t refused = UINT64_MAX;
  return (process_grant_event(manager, id, event, PROCESS_EVENT_SIGNAL, &refused) ==
              PROCESS_LIMIT &&
          refused == UINT64_MAX && process_close(manager, id) == PROCESS_OK) != 0;
}

static bool
await_event_wait(ProcessManager* manager, Scheduler* scheduler, ProcessId id, uint64_t deadline) {
  do {
    ProcessInfo info;
    if (process_query(manager, id, &info) != PROCESS_OK || info.state != PROCESS_ACTIVE) {
      return false;
    }
    if (info.thread_state == THREAD_WAITING) {
      return true;
    }
    uint64_t now;
    if (clock_now_ns(&now) != CLOCK_OK || now >= deadline) {
      return false;
    }
  } while (scheduler_yield(scheduler) == SCHEDULER_OK);
  return false;
}

static bool test_message_channel(ProcessManager* manager,
                                 Scheduler* scheduler,
                                 const unsigned char* source,
                                 size_t bytes,
                                 bool send_messages) {
  ProcessId reader;
  ProcessId writer;
  IpcEndpoint* receiver;
  IpcEndpoint* sender;
  uint64_t receive_handle;
  uint64_t now;
  if (process_create(manager, source, bytes, &reader) != PROCESS_OK ||
      process_create(manager, source, bytes, &writer) != PROCESS_OK ||
      ipc_channel_create(kernel_heap_get(), scheduler, &sender, &receiver) != IPC_OK ||
      process_install_endpoint(manager, reader, receiver, &receive_handle) != PROCESS_OK ||
      clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "CHANNEL_SETUP";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  uint64_t send_handle = UINT64_MAX;
  if (process_start(manager, reader, receive_handle) != PROCESS_OK ||
      !await_event_wait(manager, scheduler, reader, deadline) ||
      process_install_endpoint(manager, reader, sender, &send_handle) != PROCESS_BAD_STATE ||
      send_handle != UINT64_MAX) {
    static const char k_stage[] = "CHANNEL_WAIT";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_waiting[] = "PROCESS:CHANNEL:WAITING\r\n";
  diag_write(k_waiting, sizeof k_waiting - 1);
  if (process_install_endpoint(manager, writer, sender, &send_handle) != PROCESS_OK ||
      send_handle == receive_handle) {
    return false;
  }
  if (send_messages && (process_start(manager, writer, send_handle) != PROCESS_OK ||
                        !expect_exit(manager, writer, deadline, NATIVE_PROBE_MESSAGES_SENT, 0))) {
    return false;
  }
  // In the second trial the sender never runs. Closing the CREATED process
  // releases its endpoint and wakes the reader on an empty channel.
  uint64_t outcome = send_messages ? NATIVE_PROBE_MESSAGES_RECEIVED : NATIVE_PROBE_CHANNEL_EOF;
  if (process_close(manager, writer) != PROCESS_OK ||
      !expect_exit(manager, reader, deadline, outcome, 1) ||
      process_close(manager, reader) != PROCESS_OK) {
    static const char k_stage[] = "CHANNEL_TRANSFER";
    return failure(k_stage, sizeof k_stage - 1);
  }
  if (send_messages) {
    static const char k_ok[] = "PROCESS:CHANNEL:OK\r\nPROCESS:CHANNEL:BUFFERS:OK\r\n";
    diag_write(k_ok, sizeof k_ok - 1);
  } else {
    static const char k_eof[] = "PROCESS:CHANNEL:EOF\r\n";
    diag_write(k_eof, sizeof k_eof - 1);
  }
  return true;
}

static bool
test_created_channel(ProcessManager* manager, const unsigned char* source, size_t bytes) {
  ProcessId id;
  uint64_t now;
  if (clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns ||
      process_create(manager, source, bytes, &id) != PROCESS_OK ||
      process_start(manager, id, NATIVE_PROBE_CHANNEL_CREATE_ARGUMENT) != PROCESS_OK ||
      !expect_exit(manager, id, now + k_wait_ns, NATIVE_PROBE_CHANNEL_CREATED, 1) ||
      process_close(manager, id) != PROCESS_OK) {
    static const char k_stage[] = "CHANNEL_CREATE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_created[] = "PROCESS:CHANNEL:CREATE:OK\r\n";
  diag_write(k_created, sizeof k_created - 1);
  return true;
}

static bool test_endpoint_transfer(ProcessManager* manager,
                                   Scheduler* scheduler,
                                   const unsigned char* source,
                                   size_t bytes,
                                   TransferTrial trial) {
  ProcessId recipient;
  ProcessId sender;
  uint64_t permit = UINT64_MAX;
  uint64_t now;
  if (process_create(manager, source, bytes, &recipient) != PROCESS_OK ||
      process_create(manager, source, bytes, &sender) != PROCESS_OK ||
      process_grant_endpoint_transfer(manager, sender, sender, &permit) !=
          PROCESS_INVALID_ARGUMENT ||
      permit != UINT64_MAX ||
      process_grant_endpoint_transfer(manager, sender, recipient, &permit) != PROCESS_OK ||
      clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "TRANSFER_SETUP";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  if (trial == TRANSFER_ACCEPT &&
      (process_start(manager, recipient, NATIVE_PROBE_RECEIVE_ENDPOINT_ARGUMENT) != PROCESS_OK ||
       !await_event_wait(manager, scheduler, recipient, deadline))) {
    static const char k_stage[] = "TRANSFER_WAIT";
    return failure(k_stage, sizeof k_stage - 1);
  }
  if (trial == TRANSFER_CLOSED && process_close(manager, recipient) != PROCESS_OK) {
    return false;
  }
  uint64_t outcome =
      trial == TRANSFER_CLOSED ? NATIVE_PROBE_ENDPOINT_REFUSED : NATIVE_PROBE_ENDPOINT_OFFERED;
  if (process_start(manager, sender, permit) != PROCESS_OK ||
      !expect_exit(manager, sender, deadline, outcome, 1) ||
      process_close(manager, sender) != PROCESS_OK ||
      (trial == TRANSFER_ACCEPT &&
       !expect_exit(manager, recipient, deadline, NATIVE_PROBE_ENDPOINT_ACCEPTED, 1)) ||
      (trial != TRANSFER_CLOSED && process_close(manager, recipient) != PROCESS_OK)) {
    static const char k_stage[] = "TRANSFER_COMPLETE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  switch (trial) {
    case TRANSFER_ACCEPT: {
      static const char k_accepted[] = "PROCESS:CHANNEL:TRANSFER:ACCEPTED\r\n";
      diag_write(k_accepted, sizeof k_accepted - 1);
      break;
    }
    case TRANSFER_ABANDON: {
      static const char k_abandoned[] = "PROCESS:CHANNEL:TRANSFER:ABANDONED\r\n";
      diag_write(k_abandoned, sizeof k_abandoned - 1);
      break;
    }
    case TRANSFER_CLOSED: {
      static const char k_closed[] = "PROCESS:CHANNEL:TRANSFER:CLOSED\r\n";
      diag_write(k_closed, sizeof k_closed - 1);
      break;
    }
  }
  return true;
}

static bool test_service_bootstrap(ProcessManager* manager,
                                   Scheduler* scheduler,
                                   const unsigned char* source,
                                   size_t bytes) {
  const uint64_t service = NATIVE_PROBE_SERVICE_ID;
  ProcessId host;
  ProcessId client;
  ProcessId denied;
  ProcessId stale;
  uint64_t now;
  if (process_create(manager, source, bytes, &host) != PROCESS_OK ||
      process_create(manager, source, bytes, &client) != PROCESS_OK ||
      process_create(manager, source, bytes, &denied) != PROCESS_OK ||
      process_create(manager, source, bytes, &stale) != PROCESS_OK ||
      process_allow_service(manager, client, service) != PROCESS_NOT_FOUND ||
      process_start_service(manager, host, service, NATIVE_PROBE_SERVICE_HOST_ARGUMENT) !=
          PROCESS_OK ||
      process_start_service(manager, denied, service, NATIVE_PROBE_SERVICE_HOST_ARGUMENT) !=
          PROCESS_ALREADY_EXISTS ||
      process_allow_service(manager, client, service) != PROCESS_OK ||
      process_allow_service(manager, client, service) != PROCESS_ALREADY_EXISTS ||
      process_allow_service(manager, stale, service) != PROCESS_OK ||
      clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "SERVICE_SETUP";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  if (!await_event_wait(manager, scheduler, host, deadline) ||
      process_start(manager, denied, NATIVE_PROBE_SERVICE_DENIED_ARGUMENT) != PROCESS_OK ||
      !expect_exit(manager, denied, deadline, NATIVE_PROBE_SERVICE_DENIED, 0) ||
      process_close(manager, denied) != PROCESS_OK) {
    static const char k_stage[] = "SERVICE_PERMISSION";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_denied[] = "PROCESS:SERVICE:DENIED\r\n";
  diag_write(k_denied, sizeof k_denied - 1);
  if (process_start(manager, client, NATIVE_PROBE_SERVICE_CLIENT_ARGUMENT) != PROCESS_OK ||
      !expect_exit(manager, client, deadline, NATIVE_PROBE_SERVICE_CONNECTED, 1) ||
      !expect_exit(manager, host, deadline, NATIVE_PROBE_SERVICE_HOSTED, 0) ||
      process_close(manager, client) != PROCESS_OK || process_close(manager, host) != PROCESS_OK) {
    static const char k_stage[] = "SERVICE_CONNECTION";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_connected[] = "PROCESS:SERVICE:CONNECTED\r\n";
  diag_write(k_connected, sizeof k_connected - 1);
  if (process_allow_service(manager, stale, service) != PROCESS_NOT_FOUND ||
      process_start(manager, stale, NATIVE_PROBE_SERVICE_CLOSED_ARGUMENT) != PROCESS_OK ||
      !expect_exit(manager, stale, deadline, NATIVE_PROBE_SERVICE_CLOSED, 0) ||
      process_close(manager, stale) != PROCESS_OK) {
    static const char k_stage[] = "SERVICE_CLOSED";
    return failure(k_stage, sizeof k_stage - 1);
  }
  static const char k_closed[] = "PROCESS:SERVICE:CLOSED\r\n";
  diag_write(k_closed, sizeof k_closed - 1);
  return true;
}

static bool test_cancellation(ProcessManager* manager,
                              Scheduler* scheduler,
                              const unsigned char* source,
                              size_t bytes) {
  ProcessId first;
  ProcessId second;
  ProcessId early;
  KernelEvent* event;
  uint64_t first_handle;
  uint64_t second_handle;
  uint64_t now;
  if (process_create(manager, source, bytes, &first) != PROCESS_OK ||
      process_cancel(manager, first) != PROCESS_BAD_STATE ||
      process_create(manager, source, bytes, &second) != PROCESS_OK ||
      process_create(manager, source, bytes, &early) != PROCESS_OK ||
      scheduler_event_create(scheduler, &event) != SCHEDULER_OK ||
      process_grant_event(manager, first, event, PROCESS_EVENT_WAIT, &first_handle) != PROCESS_OK ||
      process_grant_event(manager, second, event, PROCESS_EVENT_WAIT, &second_handle) !=
          PROCESS_OK ||
      clock_now_ns(&now) != CLOCK_OK || now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "CANCEL_SETUP";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  ProcessInfo ended;
  if (process_start_service(manager, first, NATIVE_PROBE_SERVICE_ID, first_handle) != PROCESS_OK ||
      process_allow_service(manager, early, NATIVE_PROBE_SERVICE_ID) != PROCESS_OK ||
      process_start(manager, second, second_handle) != PROCESS_OK ||
      !await_event_wait(manager, scheduler, first, deadline) ||
      !await_event_wait(manager, scheduler, second, deadline) ||
      process_cancel(manager, first) != PROCESS_OK ||
      process_allow_service(manager, early, NATIVE_PROBE_SERVICE_ID) != PROCESS_NOT_FOUND ||
      !expect_cancelled(manager, first, deadline, 1, &ended) ||
      !await_event_wait(manager, scheduler, second, deadline) ||
      scheduler_event_signal(scheduler, event) != SCHEDULER_OK ||
      !expect_exit(manager, second, deadline, NATIVE_PROBE_WAITED, 1) ||
      process_cancel(manager, second) != PROCESS_BAD_STATE ||
      process_close(manager, second) != PROCESS_OK ||
      scheduler_event_destroy(scheduler, event) != SCHEDULER_OK) {
    static const char k_stage[] = "CANCEL_EVENT";
    return failure(k_stage, sizeof k_stage - 1);
  }

  ProcessId host;
  if (process_create(manager, source, bytes, &host) != PROCESS_OK ||
      process_start_service(manager,
                            host,
                            NATIVE_PROBE_SERVICE_ID,
                            NATIVE_PROBE_SERVICE_HOST_ARGUMENT) != PROCESS_OK ||
      !await_event_wait(manager, scheduler, host, deadline) ||
      !expect_cancelled(manager, host, deadline, 0, &ended)) {
    static const char k_stage[] = "CANCEL_INBOX";
    return failure(k_stage, sizeof k_stage - 1);
  }

  if (!test_slice_cancellation(manager, scheduler, source, bytes, early)) {
    return false;
  }
  static const char k_ok[] = "PROCESS:CANCEL:OK\r\n";
  diag_write(k_ok, sizeof k_ok - 1);
  return true;
}

static bool test_slice_cancellation(ProcessManager* manager,
                                    Scheduler* scheduler,
                                    const unsigned char* source,
                                    size_t bytes,
                                    ProcessId early) {
  ProcessId running;
  KernelEvent* ready;
  uint64_t signal;
  uint64_t now;
  if (process_create(manager, source, bytes, &running) != PROCESS_OK ||
      scheduler_event_create(scheduler, &ready) != SCHEDULER_OK ||
      process_grant_event(manager, running, ready, PROCESS_EVENT_SIGNAL, &signal) != PROCESS_OK ||
      (signal & NATIVE_PROBE_SPIN_FLAG) != 0 || clock_now_ns(&now) != CLOCK_OK ||
      now >= SCHEDULER_NO_DEADLINE - k_wait_ns) {
    static const char k_stage[] = "CANCEL_SLICE_SETUP";
    return failure(k_stage, sizeof k_stage - 1);
  }
  uint64_t deadline = now + k_wait_ns;
  ProcessInfo ended;
  // A timer may preempt before the native app reaches its loop. Wait for its
  // explicit signal so that the test cancels an observed CPU-bound process.
  if (process_start(manager, early, NATIVE_PROBE_SPIN_FLAG) != PROCESS_OK ||
      !expect_cancelled(manager, early, deadline, 0, &ended) || ended.execution.preemptions != 0 ||
      process_start(manager, running, NATIVE_PROBE_SPIN_FLAG | signal) != PROCESS_OK ||
      scheduler_wait_until(scheduler, ready, deadline) != SCHEDULER_OK ||
      !expect_cancelled(manager, running, deadline, 1, &ended) ||
      ended.execution.preemptions == 0 ||
      scheduler_event_destroy(scheduler, ready) != SCHEDULER_OK) {
    static const char k_stage[] = "CANCEL_SLICE";
    return failure(k_stage, sizeof k_stage - 1);
  }
  return true;
}

static bool expect_cancelled(ProcessManager* manager,
                             ProcessId id,
                             uint64_t deadline,
                             size_t handles,
                             ProcessInfo* out) {
  return (process_cancel(manager, id) == PROCESS_OK && process_close(manager, id) == PROCESS_BUSY &&
          process_wait(manager, id, deadline, out) == PROCESS_OK &&
          out->state == PROCESS_CANCELLED && out->execution_status == SCHEDULER_OK &&
          out->execution.cancelled && !out->execution.exited && out->execution.vector == 0 &&
          out->execution.instruction == 0 && out->handles_closed_on_exit == handles &&
          process_cancel(manager, id) == PROCESS_OK && process_close(manager, id) == PROCESS_OK &&
          process_cancel(manager, id) == PROCESS_NOT_FOUND) != 0;
}

static bool accounting(const UserImageMemory* memory, VmArena* arena, ProbeAccounting* out) {
  return (pmm_get_stats(memory->physical, &out->physical) == PMM_OK &&
          heap_get_stats(memory->heap, &out->heap) == HEAP_OK &&
          vm_arena_get_stats(arena, &out->arena) == VM_ARENA_OK &&
          vmm_get_stats(memory->kernel, &out->virtual_memory) == VMM_OK &&
          out->virtual_memory.active) != 0;
}

static bool reclaimed(const ProbeAccounting* before, const ProbeAccounting* after) {
  return (after->physical.free_pages == before->physical.free_pages &&
          after->physical.allocated_pages == before->physical.allocated_pages &&
          after->heap.allocations == before->heap.allocations &&
          after->heap.slot_bytes == before->heap.slot_bytes &&
          after->arena.allocations == before->arena.allocations &&
          after->arena.reserved_pages == before->arena.reserved_pages &&
          after->arena.committed_pages == before->arena.committed_pages &&
          after->virtual_memory.root_physical == before->virtual_memory.root_physical &&
          after->virtual_memory.table_pages == before->virtual_memory.table_pages &&
          after->virtual_memory.mapped_pages == before->virtual_memory.mapped_pages) != 0;
}

static bool failure(const char* stage, size_t bytes) {
  static const char k_prefix[] = "PROCESS:FAIL:";
  diag_write(k_prefix, sizeof k_prefix - 1);
  diag_write(stage, bytes);
  diag_write("\r\n", 2);
  return false;
}

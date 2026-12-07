// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "lumira/ipc.h"
#include "lumira/scheduler.h"
#include "lumira/user_image.h"
#include "lumira/user_thread.h"
#include "lumira/vm_arena.h"

typedef struct ProcessManager ProcessManager;
typedef uint64_t ProcessId;

typedef enum ProcessState {
  PROCESS_CREATED,
  PROCESS_ACTIVE,
  PROCESS_EXITED,
  PROCESS_FAULTED,
  PROCESS_FAILED,
  PROCESS_CANCELLED,
} ProcessState;

typedef enum ProcessEventRight {
  PROCESS_EVENT_WAIT,
  PROCESS_EVENT_SIGNAL,
} ProcessEventRight;

typedef enum ProcessStatus {
  PROCESS_OK,
  PROCESS_INVALID_ARGUMENT,
  PROCESS_INVALID_FORMAT,
  PROCESS_NOT_FOUND,
  PROCESS_BAD_STATE,
  PROCESS_BUSY,
  PROCESS_NO_MEMORY,
  PROCESS_LIMIT,
  PROCESS_TIMED_OUT,
  PROCESS_CORRUPT,
  PROCESS_ALREADY_EXISTS,
} ProcessStatus;

typedef struct ProcessInfo {
  ProcessId id;
  ProcessState state;
  KernelThreadState thread_state;  // Only valid in an ACTIVE query snapshot.
  // Status is valid when terminal. Cancellation reports only its flag and the
  // number of preemptions. Exit and fault report their respective CPU results.
  SchedulerStatus execution_status;
  UserThreadResult execution;
  size_t handles_closed_on_exit;  // Valid after any terminal result.
} ProcessInfo;

// BSP thread, IF=0, throughout this API. The services and the active kernel
// root outlive the manager. IDs are nonzero and scoped to this manager's
// lifetime. Outputs remain unchanged on failure. CORRUPT is fatal.
[[nodiscard]] ProcessStatus process_manager_create(Scheduler* scheduler,
                                                   VmArena* arena,
                                                   const UserImageMemory* memory,
                                                   ProcessManager** out);
// Empty manager only. Success invalidates it and its ID scope.
[[nodiscard]] ProcessStatus process_manager_destroy(ProcessManager* manager);

// Copies the native image into a private root. The caller may release the
// file upon return. No worker is queued until start succeeds.
[[nodiscard]] ProcessStatus
process_create(ProcessManager* manager, const unsigned char* file, size_t bytes, ProcessId* out);
// CREATED only. Gives the child an independent reference and exactly one
// event right. The caller retains its own live reference throughout the call.
[[nodiscard]] ProcessStatus process_grant_event(ProcessManager* manager,
                                                ProcessId id,
                                                KernelEvent* event,
                                                ProcessEventRight right,
                                                uint64_t* out_handle);
// CREATED only. The child adopts the unique endpoint on success. Failure
// preserves both caller ownership and the output handle.
[[nodiscard]] ProcessStatus process_install_endpoint(ProcessManager* manager,
                                                     ProcessId id,
                                                     IpcEndpoint* endpoint,
                                                     uint64_t* out_handle);
// Both processes are CREATED and distinct. The sender receives a permit to
// move endpoints to the recipient's single-slot inbox. The recipient takes
// ownership only when it accepts the pending endpoint.
[[nodiscard]] ProcessStatus process_grant_endpoint_transfer(ProcessManager* manager,
                                                            ProcessId sender,
                                                            ProcessId recipient,
                                                            uint64_t* out_permit);
// CREATED only. Keep BSP timer preemption active until the process finishes.
// Failure leaves a created process eligible for retry or close.
[[nodiscard]] ProcessStatus
process_start(ProcessManager* manager, ProcessId id, uintptr_t argument);
// Start a CREATED process and publish one nonzero service ID among active
// processes in this manager. Success gives the service an endpoint inbox.
// Duplicate IDs fail without starting the process.
[[nodiscard]] ProcessStatus process_start_service(ProcessManager* manager,
                                                  ProcessId id,
                                                  uint64_t service_id,
                                                  uintptr_t argument);
// Authorize a CREATED client to discover one active service by ID. The
// binding identifies that service instance even if the ID is later reused.
[[nodiscard]] ProcessStatus
process_allow_service(ProcessManager* manager, ProcessId client, uint64_t service_id);
// Authorize a CREATED client to discover the current instance at each open.
// The name may be absent initially. Issued permits never follow replacements.
[[nodiscard]] ProcessStatus
process_allow_service_reconnect(ProcessManager* manager, ProcessId client, uint64_t service_id);
// Trusted kernel clients can offer an owned endpoint to an active service.
// Success transfers ownership. A full inbox returns BUSY and preserves it.
[[nodiscard]] ProcessStatus
process_offer_service(ProcessManager* manager, uint64_t service_id, IpcEndpoint* endpoint);
[[nodiscard]] ProcessStatus process_query(ProcessManager* manager, ProcessId id, ProcessInfo* out);

// ACTIVE only, with repeated requests allowed through CANCELLED. Withdraws
// the service name immediately. The worker finishes cleanup before publishing
// CANCELLED. Use wait and close to release its image and stacks.
[[nodiscard]] ProcessStatus process_cancel(ProcessManager* manager, ProcessId id);

// Wait for completion or return a terminal snapshot immediately. At most
// one blocked waiter per process. A timeout leaves the process eligible for
// another wait. The deadline uses the scheduler's monotonic clock.
[[nodiscard]] ProcessStatus
process_wait(ProcessManager* manager, ProcessId id, uint64_t deadline_ns, ProcessInfo* out);
// A created or terminal process can be closed. Active processes and those
// with a blocked waiter are busy. Success invalidates the ID.
[[nodiscard]] ProcessStatus process_close(ProcessManager* manager, ProcessId id);

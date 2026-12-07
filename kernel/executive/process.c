// SPDX-License-Identifier: MIT
#include "lumira/process.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/user_probe.h"
#include "endpoint_inbox.h"
#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/ipc.h"
#include "lumira/irq_state.h"
#include "lumira/scheduler.h"
#include "lumira/user_image.h"
#include "lumira/user_thread.h"
#include "lumira/vm_arena.h"
#include "native_call.h"
#include "object_table.h"
#include "service_bindings.h"

enum {
  PROCESS_WORKER_STACK_BYTES = 32768
};

typedef struct Process {
  struct Process* next;
  UserImage* image;
  NativeProcessService service;
  KernelThread* worker;
  KernelEvent* completed;
  UserThreadStart launch;
  ProcessInfo info;
  uint64_t service_id;
  bool waiting;
} Process;

struct ProcessManager {
  Scheduler* scheduler;
  VmArena* arena;
  UserImageMemory memory;
  Process* head;
  ProcessId next_id;
};

static bool valid_manager(const ProcessManager* manager);
static Process** find_process(ProcessManager* manager, ProcessId id);
static ProcessStatus find_created(ProcessManager* manager, ProcessId id, Process** out);
static Process* find_active_service(const ProcessManager* manager, uint64_t service_id);
static EndpointInbox* resolve_service(const void* context, uint64_t service_id);
static ProcessStatus image_status(UserImageStatus status);
static ProcessStatus heap_status(HeapStatus status);
static ProcessStatus arena_status(VmArenaStatus status);
static ProcessStatus scheduler_status(SchedulerStatus status);
static ProcessStatus launch_process(ProcessManager* manager, Process* process, uintptr_t argument);
static ProcessStatus
start_with_service(ProcessManager* manager, ProcessId id, uint64_t service_id, uintptr_t argument);
static ProcessStatus release_launch(ProcessManager* manager, KernelEvent* event, VmRegion stack);
static void run_process(void* context);
static void close_inbox(Process* process);
static void release_services(Process* process);

ProcessStatus process_manager_create(Scheduler* scheduler,
                                     VmArena* arena,
                                     const UserImageMemory* memory,
                                     ProcessManager** out) {
  if (!scheduler_is_bsp(scheduler) || cpu_irq_enabled() || arena == NULL || memory == NULL ||
      memory->heap == NULL || memory->physical == NULL || memory->kernel == NULL ||
      memory->direct_map == 0 || out == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  void* storage;
  HeapStatus status = heap_allocate(memory->heap, sizeof(ProcessManager), &storage);
  if (status != HEAP_OK) {
    return heap_status(status);
  }
  ProcessManager* manager = storage;
  *manager =
      (ProcessManager){.scheduler = scheduler, .arena = arena, .memory = *memory, .next_id = 1};
  *out = manager;
  return PROCESS_OK;
}

ProcessStatus process_manager_destroy(ProcessManager* manager) {
  if (!valid_manager(manager)) {
    return PROCESS_INVALID_ARGUMENT;
  }
  if (manager->head != NULL) {
    return PROCESS_BUSY;
  }
  return heap_free(manager->memory.heap, manager) == HEAP_OK ? PROCESS_OK : PROCESS_CORRUPT;
}

ProcessStatus
process_create(ProcessManager* manager, const unsigned char* file, size_t bytes, ProcessId* out) {
  if (!valid_manager(manager) || file == NULL || out == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  if (manager->next_id == 0) {
    return PROCESS_LIMIT;
  }
  UserImage* image;
  UserImageStatus loaded = user_image_load(&manager->memory, file, bytes, &image);
  if (loaded != USER_IMAGE_OK) {
    return image_status(loaded);
  }
  void* storage;
  HeapStatus allocated = heap_allocate(manager->memory.heap, sizeof(Process), &storage);
  if (allocated != HEAP_OK) {
    return user_image_unload(image) == USER_IMAGE_OK ? heap_status(allocated) : PROCESS_CORRUPT;
  }
  void* object_storage;
  const size_t object_bytes = object_table_size();
  allocated = heap_allocate(manager->memory.heap, object_bytes, &object_storage);
  if (allocated != HEAP_OK) {
    HeapStatus released = heap_free(manager->memory.heap, storage);
    UserImageStatus unloaded = user_image_unload(image);
    return released == HEAP_OK && unloaded == USER_IMAGE_OK ? heap_status(allocated)
                                                            : PROCESS_CORRUPT;
  }
  ObjectDisposal disposal = {.event = native_event_release,
                             .event_context = manager->scheduler,
                             .endpoint = native_endpoint_release,
                             .transfer = endpoint_inbox_release};
  ObjectTable* objects =
      object_table_initialize(object_storage, object_bytes, manager->next_id, disposal);
  if (objects == NULL) {
    hal_halt();  // Heap storage meets the size and alignment contract.
  }
  Process* process = storage;
  *process = (Process){.next = manager->head,
                       .image = image,
                       .service = {.scheduler = manager->scheduler,
                                   .heap = manager->memory.heap,
                                   .objects = objects},
                       .info = {.id = manager->next_id++, .state = PROCESS_CREATED}};
  manager->head = process;
  *out = process->info.id;
  return PROCESS_OK;
}

ProcessStatus process_grant_event(ProcessManager* manager,
                                  ProcessId id,
                                  KernelEvent* event,
                                  ProcessEventRight right,
                                  uint64_t* out_handle) {
  if (!valid_manager(manager) || id == 0 || event == NULL || out_handle == NULL ||
      (right != PROCESS_EVENT_WAIT && right != PROCESS_EVENT_SIGNAL)) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process;
  ProcessStatus found = find_created(manager, id, &process);
  if (found != PROCESS_OK) {
    return found;
  }
  SchedulerStatus held = scheduler_event_retain(manager->scheduler, event);
  if (held != SCHEDULER_OK) {
    return held == SCHEDULER_INVALID_EVENT ? PROCESS_INVALID_ARGUMENT : scheduler_status(held);
  }
  ObjectEventAccess access =
      right == PROCESS_EVENT_SIGNAL ? OBJECT_EVENT_SIGNAL : OBJECT_EVENT_WAIT;
  ObjectStatus attached =
      object_table_grant_event(process->service.objects, event, access, out_handle);
  if (attached == OBJECT_OK) {
    return PROCESS_OK;
  }
  native_event_release(manager->scheduler, event);
  return attached == OBJECT_LIMIT ? PROCESS_LIMIT : PROCESS_CORRUPT;
}

ProcessStatus process_install_endpoint(ProcessManager* manager,
                                       ProcessId id,
                                       IpcEndpoint* endpoint,
                                       uint64_t* out_handle) {
  if (!valid_manager(manager) || id == 0 || endpoint == NULL || out_handle == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process;
  ProcessStatus found = find_created(manager, id, &process);
  if (found != PROCESS_OK) {
    return found;
  }
  ObjectStatus status = object_table_attach_endpoint(process->service.objects,
                                                     endpoint,
                                                     ipc_endpoint_direction(endpoint),
                                                     out_handle);
  switch (status) {
    case OBJECT_OK:
      return PROCESS_OK;
    case OBJECT_LIMIT:
      return PROCESS_LIMIT;
    default:
      return PROCESS_CORRUPT;
  }
}

ProcessStatus process_grant_endpoint_transfer(ProcessManager* manager,
                                              ProcessId sender,
                                              ProcessId recipient,
                                              uint64_t* out_permit) {
  if (!valid_manager(manager) || sender == 0 || recipient == 0 || sender == recipient ||
      out_permit == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* source;
  Process* target;
  ProcessStatus status = find_created(manager, sender, &source);
  if (status != PROCESS_OK) {
    return status;
  }
  status = find_created(manager, recipient, &target);
  if (status != PROCESS_OK) {
    return status;
  }
  EndpointInbox* inbox = target->service.inbox;
  bool created = inbox == NULL;
  if (created) {
    inbox = endpoint_inbox_create(manager->memory.heap, manager->scheduler);
    if (inbox == NULL) {
      return PROCESS_NO_MEMORY;
    }
  }
  ObjectStatus granted = endpoint_inbox_grant(inbox, source->service.objects, out_permit);
  if (granted != OBJECT_OK) {
    if (created) {
      endpoint_inbox_close(inbox);
    }
    return granted == OBJECT_LIMIT ? PROCESS_LIMIT : PROCESS_CORRUPT;
  }
  target->service.inbox = inbox;
  return PROCESS_OK;
}

ProcessStatus process_start(ProcessManager* manager, ProcessId id, uintptr_t argument) {
  return start_with_service(manager, id, 0, argument);
}

ProcessStatus process_start_service(ProcessManager* manager,
                                    ProcessId id,
                                    uint64_t service_id,
                                    uintptr_t argument) {
  return service_id == 0 ? PROCESS_INVALID_ARGUMENT
                         : start_with_service(manager, id, service_id, argument);
}

ProcessStatus
process_allow_service(ProcessManager* manager, ProcessId client, uint64_t service_id) {
  if (!valid_manager(manager) || client == 0 || service_id == 0) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process;
  ProcessStatus found = find_created(manager, client, &process);
  if (found != PROCESS_OK) {
    return found;
  }
  const Process* target = find_active_service(manager, service_id);
  if (target == NULL) {
    return PROCESS_NOT_FOUND;
  }
  return service_bind(&process->service.bindings,
                      manager->memory.heap,
                      service_id,
                      target->service.inbox);
}

ProcessStatus
process_allow_service_reconnect(ProcessManager* manager, ProcessId client, uint64_t service_id) {
  if (!valid_manager(manager) || client == 0 || service_id == 0) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process;
  ProcessStatus found = find_created(manager, client, &process);
  if (found != PROCESS_OK) {
    return found;
  }
  return service_bind_name(&process->service.bindings,
                           manager->memory.heap,
                           service_id,
                           resolve_service,
                           manager);
}

static EndpointInbox* resolve_service(const void* context, uint64_t service_id) {
  const Process* target = find_active_service(context, service_id);
  return target == NULL ? NULL : target->service.inbox;
}

ProcessStatus
process_offer_service(ProcessManager* manager, uint64_t service_id, IpcEndpoint* endpoint) {
  if (!valid_manager(manager) || service_id == 0 || endpoint == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  const Process* target = find_active_service(manager, service_id);
  if (target == NULL) {
    return PROCESS_NOT_FOUND;
  }
  ObjectStatus status = endpoint_inbox_offer_owned(target->service.inbox, endpoint);
  switch (status) {
    case OBJECT_OK:
      return PROCESS_OK;
    case OBJECT_TARGET_BUSY:
      return PROCESS_BUSY;
    default:
      return PROCESS_CORRUPT;
  }
}

static ProcessStatus
start_with_service(ProcessManager* manager, ProcessId id, uint64_t service_id, uintptr_t argument) {
  if (!valid_manager(manager) || id == 0) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process;
  ProcessStatus found = find_created(manager, id, &process);
  if (found != PROCESS_OK) {
    return found;
  }
  if (!scheduler_user_available(manager->scheduler)) {
    return PROCESS_BAD_STATE;
  }
  if (service_id == 0) {
    return launch_process(manager, process, argument);
  }
  if (find_active_service(manager, service_id) != NULL) {
    return PROCESS_ALREADY_EXISTS;
  }
  bool created = process->service.inbox == NULL;
  if (created) {
    process->service.inbox = endpoint_inbox_create(manager->memory.heap, manager->scheduler);
    if (process->service.inbox == NULL) {
      return PROCESS_NO_MEMORY;
    }
  }
  ProcessStatus started = launch_process(manager, process, argument);
  if (started == PROCESS_OK) {
    // The BSP worker cannot run before the service and its inbox are published.
    process->service_id = service_id;
  } else if (created) {
    close_inbox(process);
  }
  return started;
}

ProcessStatus process_cancel(ProcessManager* manager, ProcessId id) {
  if (!valid_manager(manager) || id == 0) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process = *find_process(manager, id);
  if (process == NULL) {
    return PROCESS_NOT_FOUND;
  }
  if (process->info.state == PROCESS_CANCELLED) {
    return PROCESS_OK;
  }
  if (process->info.state != PROCESS_ACTIVE) {
    return PROCESS_BAD_STATE;
  }
  if (scheduler_cancel_user(manager->scheduler, process->worker) != SCHEDULER_OK) {
    return PROCESS_CORRUPT;
  }
  process->service_id = 0;
  return PROCESS_OK;
}

ProcessStatus process_query(ProcessManager* manager, ProcessId id, ProcessInfo* out) {
  if (!valid_manager(manager) || id == 0 || out == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  const Process* process = *find_process(manager, id);
  if (process == NULL) {
    return PROCESS_NOT_FOUND;
  }
  ProcessInfo snapshot = process->info;
  if (snapshot.state == PROCESS_ACTIVE) {
    KernelThreadInfo worker;
    if (scheduler_thread_info(manager->scheduler, process->worker, &worker) != SCHEDULER_OK) {
      return PROCESS_CORRUPT;
    }
    snapshot.thread_state = worker.state;
  }
  *out = snapshot;
  return PROCESS_OK;
}

ProcessStatus
process_wait(ProcessManager* manager, ProcessId id, uint64_t deadline_ns, ProcessInfo* out) {
  if (!valid_manager(manager) || id == 0 || out == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process* process = *find_process(manager, id);
  if (process == NULL) {
    return PROCESS_NOT_FOUND;
  }
  if (process->info.state == PROCESS_CREATED) {
    return PROCESS_BAD_STATE;
  }
  if (process->info.state == PROCESS_ACTIVE) {
    if (process->waiting) {
      return PROCESS_BUSY;
    }
    process->waiting = true;
    SchedulerStatus status =
        scheduler_wait_until(manager->scheduler, process->completed, deadline_ns);
    process->waiting = false;
    if (status == SCHEDULER_TIMED_OUT) {
      return PROCESS_TIMED_OUT;
    }
    if (status != SCHEDULER_OK || process->info.state == PROCESS_ACTIVE) {
      return PROCESS_CORRUPT;
    }
  }
  *out = process->info;
  return PROCESS_OK;
}

ProcessStatus process_close(ProcessManager* manager, ProcessId id) {
  if (!valid_manager(manager) || id == 0) {
    return PROCESS_INVALID_ARGUMENT;
  }
  Process** link = find_process(manager, id);
  Process* process = *link;
  if (process == NULL) {
    return PROCESS_NOT_FOUND;
  }
  if (process->info.state == PROCESS_ACTIVE || process->waiting) {
    return PROCESS_BUSY;
  }
  if (process->info.state == PROCESS_CREATED) {
    release_services(process);
    (void)object_table_drain(process->service.objects);
  }
  if (!object_table_empty(process->service.objects)) {
    return PROCESS_CORRUPT;
  }
  if (process->worker != NULL &&
      (scheduler_reap(manager->scheduler, process->worker) != SCHEDULER_OK ||
       release_launch(manager, process->completed, process->launch.interrupt_stack) !=
           PROCESS_OK)) {
    return PROCESS_CORRUPT;
  }
  if (user_image_unload(process->image) != USER_IMAGE_OK ||
      heap_free(manager->memory.heap, process->service.objects) != HEAP_OK) {
    return PROCESS_CORRUPT;
  }
  *link = process->next;
  return heap_free(manager->memory.heap, process) == HEAP_OK ? PROCESS_OK : PROCESS_CORRUPT;
}

static bool valid_manager(const ProcessManager* manager) {
  return (manager != NULL && scheduler_is_bsp(manager->scheduler) && !cpu_irq_enabled()) != 0;
}

static Process** find_process(ProcessManager* manager, ProcessId id) {
  Process** link = &manager->head;
  while (*link != NULL && (*link)->info.id != id) {
    link = &(*link)->next;
  }
  return link;
}

static ProcessStatus find_created(ProcessManager* manager, ProcessId id, Process** out) {
  Process* process = *find_process(manager, id);
  if (process == NULL) {
    return PROCESS_NOT_FOUND;
  }
  if (process->info.state != PROCESS_CREATED) {
    return PROCESS_BAD_STATE;
  }
  *out = process;
  return PROCESS_OK;
}

static Process* find_active_service(const ProcessManager* manager, uint64_t service_id) {
  for (Process* process = manager->head; process != NULL; process = process->next) {
    if (process->info.state == PROCESS_ACTIVE && process->service_id == service_id) {
      return process;
    }
  }
  return NULL;
}

static ProcessStatus image_status(UserImageStatus status) {
  switch (status) {
    case USER_IMAGE_INVALID_FORMAT:
      return PROCESS_INVALID_FORMAT;
    case USER_IMAGE_NO_MEMORY:
      return PROCESS_NO_MEMORY;
    default:
      return PROCESS_CORRUPT;
  }
}

static ProcessStatus heap_status(HeapStatus status) {
  switch (status) {
    case HEAP_NO_VIRTUAL_SPACE:
    case HEAP_OUT_OF_MEMORY:
      return PROCESS_NO_MEMORY;
    case HEAP_GENERATION_LIMIT:
      return PROCESS_LIMIT;
    default:
      return PROCESS_CORRUPT;
  }
}

static ProcessStatus arena_status(VmArenaStatus status) {
  switch (status) {
    case VM_ARENA_NO_VIRTUAL_SPACE:
    case VM_ARENA_OUT_OF_MEMORY:
      return PROCESS_NO_MEMORY;
    case VM_ARENA_GENERATION_LIMIT:
      return PROCESS_LIMIT;
    default:
      return PROCESS_CORRUPT;
  }
}

static ProcessStatus scheduler_status(SchedulerStatus status) {
  switch (status) {
    case SCHEDULER_NO_VIRTUAL_SPACE:
    case SCHEDULER_OUT_OF_MEMORY:
      return PROCESS_NO_MEMORY;
    case SCHEDULER_LIMIT:
      return PROCESS_LIMIT;
    default:
      return PROCESS_CORRUPT;
  }
}

static ProcessStatus launch_process(ProcessManager* manager, Process* process, uintptr_t argument) {
  UserImageView view;
  if (user_image_query(process->image, &view) != USER_IMAGE_OK) {
    return PROCESS_CORRUPT;
  }
  VmRegion stack;
  VmArenaStatus mapped = vm_arena_allocate(manager->arena, X64_USER_KERNEL_STACK_BYTES, &stack);
  if (mapped != VM_ARENA_OK) {
    return arena_status(mapped);
  }
  KernelEvent* completed;
  SchedulerStatus status = scheduler_event_create(manager->scheduler, &completed);
  if (status != SCHEDULER_OK) {
    return vm_arena_free(manager->arena, stack) == VM_ARENA_OK ? scheduler_status(status)
                                                               : PROCESS_CORRUPT;
  }
  KernelThread* worker;
  status = scheduler_spawn(manager->scheduler,
                           PROCESS_WORKER_STACK_BYTES,
                           run_process,
                           process,
                           &worker);
  if (status != SCHEDULER_OK) {
    return release_launch(manager, completed, stack) == PROCESS_OK ? scheduler_status(status)
                                                                   : PROCESS_CORRUPT;
  }
  // The BSP caller has IF=0, so the new worker cannot run before publication.
  process->service.address_space = view.address_space;
  process->launch = (UserThreadStart){.address_space = view.address_space,
                                      .interrupt_stack = stack,
                                      .entry = view.entry,
                                      .stack_top = view.stack_top,
                                      .argument = argument,
                                      .service = native_call_dispatch,
                                      .complete_service = native_call_complete,
                                      .service_context = &process->service};
  process->completed = completed;
  process->worker = worker;
  process->info.state = PROCESS_ACTIVE;
  return PROCESS_OK;
}

static ProcessStatus release_launch(ProcessManager* manager, KernelEvent* event, VmRegion stack) {
  SchedulerStatus destroyed = scheduler_event_destroy(manager->scheduler, event);
  VmArenaStatus unmapped = vm_arena_free(manager->arena, stack);
  if (destroyed != SCHEDULER_OK || unmapped != VM_ARENA_OK) {
    return PROCESS_CORRUPT;
  }
  return PROCESS_OK;
}

static void run_process(void* context) {
  Process* process = context;
  UserThreadResult result = {.exited = false};
  SchedulerStatus status =
      scheduler_run_user(process->service.scheduler, &process->launch, &result);

  // Return with IF clear. The trampoline publishes FINISHED and switches
  // off the worker stack before any woken waiter can reap it on this CPU.
  (void)cpu_irq_save();
  release_services(process);
  process->info.handles_closed_on_exit = object_table_drain(process->service.objects);
  process->info.execution_status = status;
  process->info.execution = result;
  if (status != SCHEDULER_OK) {
    process->info.state = PROCESS_FAILED;
  } else if (result.cancelled) {
    process->info.state = PROCESS_CANCELLED;
  } else {
    process->info.state = result.exited ? PROCESS_EXITED : PROCESS_FAULTED;
  }
  if (scheduler_event_signal(process->service.scheduler, process->completed) != SCHEDULER_OK) {
    hal_halt();
  }
}

static void close_inbox(Process* process) {
  EndpointInbox* inbox = process->service.inbox;
  if (inbox != NULL) {
    process->service.inbox = NULL;
    endpoint_inbox_close(inbox);
  }
}

static void release_services(Process* process) {
  close_inbox(process);
  service_release(process->service.bindings, process->service.heap);
  process->service.bindings = NULL;
  process->service_id = 0;
}

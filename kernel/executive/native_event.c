// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stdint.h>

#include "lumira/clock.h"
#include "lumira/hal.h"
#include "lumira/native_calls.h"
#include "lumira/scheduler.h"
#include "lumira/user_service.h"
#include "native_call.h"
#include "object_table.h"
#include "service_bindings.h"

static UserServiceReply create_event(const NativeProcessService* service);
static UserServiceReply open_service(const NativeProcessService* service, uint64_t service_id);
static UserServiceReply event_call(const NativeProcessService* service,
                                   const UserServiceRequest* request);
static uint64_t monotonic_ns(void);

UserServiceReply native_call_complete(void* context, const UserServiceRequest* request) {
  const NativeProcessService* service = context;
  switch (request->operation) {
    case LUMIRA_NATIVE_CREATE_EVENT:
      return create_event(service);
    case LUMIRA_NATIVE_CLOSE_HANDLE:
      return native_object_reply(object_table_close(service->objects, request->argument), 0);
    case LUMIRA_NATIVE_SIGNAL_EVENT:
    case LUMIRA_NATIVE_WAIT_EVENT:
      return event_call(service, request);
    case LUMIRA_NATIVE_QUERY_MONOTONIC_NS:
      return (UserServiceReply){.status = LUMIRA_NATIVE_OK, .value = monotonic_ns()};
    case LUMIRA_NATIVE_CREATE_CHANNEL:
      return native_channel_create(service, request->argument);
    case LUMIRA_NATIVE_TRANSFER_ENDPOINT:
      return native_channel_transfer(service, request->argument, request->extra);
    case LUMIRA_NATIVE_ACCEPT_ENDPOINT:
      return native_channel_accept(service, request->argument);
    case LUMIRA_NATIVE_OPEN_SERVICE:
      return open_service(service, request->argument);
    case LUMIRA_NATIVE_SEND_MESSAGE:
    case LUMIRA_NATIVE_RECEIVE_MESSAGE:
    case LUMIRA_NATIVE_SEND_BUFFER:
    case LUMIRA_NATIVE_RECEIVE_BUFFER:
      return native_channel_call(service, request);
    default:
      hal_halt();
  }
}

static UserServiceReply open_service(const NativeProcessService* service, uint64_t service_id) {
  ObjectHandle permit = 0;
  ObjectStatus status = service_open(service->bindings, service->objects, service_id, &permit);
  return native_object_reply(status, permit);
}

void native_event_release(void* context, KernelEvent* event) {
  Scheduler* scheduler = context;
  if (scheduler_event_destroy(scheduler, event) != SCHEDULER_OK) {
    hal_halt();  // The owner releases only after its wait has returned.
  }
}

static UserServiceReply create_event(const NativeProcessService* service) {
  KernelEvent* event;
  SchedulerStatus created = scheduler_event_create(service->scheduler, &event);
  switch (created) {
    case SCHEDULER_OK:
      break;
    case SCHEDULER_OUT_OF_MEMORY:
    case SCHEDULER_NO_VIRTUAL_SPACE:
    case SCHEDULER_LIMIT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_NO_MEMORY};
    default:
      hal_halt();
  }
  ObjectHandle handle = 0;
  ObjectStatus attached = object_table_attach_event(service->objects, event, &handle);
  if (attached != OBJECT_OK) {
    native_event_release(service->scheduler, event);
  }
  return native_object_reply(attached, handle);
}

static UserServiceReply event_call(const NativeProcessService* service,
                                   const UserServiceRequest* request) {
  ObjectEventAccess access =
      request->operation == LUMIRA_NATIVE_SIGNAL_EVENT ? OBJECT_EVENT_SIGNAL : OBJECT_EVENT_WAIT;
  KernelEvent* event;
  ObjectStatus found =
      object_table_lookup_event(service->objects, request->argument, access, &event);
  if (found != OBJECT_OK) {
    return native_object_reply(found, 0);
  }
  SchedulerStatus status;
  if (access == OBJECT_EVENT_SIGNAL) {
    status = scheduler_event_signal(service->scheduler, event);
  } else {
    uint64_t deadline;
    if (!native_deadline(request->extra, &deadline)) {
      return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
    }
    status = scheduler_wait_until(service->scheduler, event, deadline);
  }
  switch (status) {
    case SCHEDULER_OK:
      return (UserServiceReply){.status = LUMIRA_NATIVE_OK};
    case SCHEDULER_TIMED_OUT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_TIMED_OUT};
    case SCHEDULER_INTERRUPTED:
      return (UserServiceReply){.action = USER_SERVICE_INTERRUPTED};
    default:
      hal_halt();
  }
}

bool native_deadline(uint64_t duration, uint64_t* out) {
  uint64_t deadline = 0;
  if (duration != 0) {
    const uint64_t now = monotonic_ns();
    if (duration >= SCHEDULER_NO_DEADLINE - now) {
      return false;
    }
    deadline = now + duration;
  }
  *out = deadline;
  return true;
}

static uint64_t monotonic_ns(void) {
  uint64_t now;
  if (clock_now_ns(&now) != CLOCK_OK) {
    hal_halt();
  }
  return now;
}

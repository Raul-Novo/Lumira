// SPDX-License-Identifier: MIT
#include "endpoint_inbox.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/ipc.h"
#include "lumira/scheduler.h"
#include "object_table.h"

struct EndpointInbox {
  KernelHeap* heap;
  Scheduler* scheduler;
  KernelEvent* ready;
  IpcEndpoint* pending;
  size_t references;
  bool closed;
};

static ObjectStatus offer_status(const EndpointInbox* inbox);
static void signal_offer(EndpointInbox* inbox);

EndpointInbox* endpoint_inbox_create(KernelHeap* heap, Scheduler* scheduler) {
  void* storage;
  HeapStatus allocated = heap_allocate(heap, sizeof(EndpointInbox), &storage);
  switch (allocated) {
    case HEAP_OK:
      break;
    case HEAP_OUT_OF_MEMORY:
    case HEAP_NO_VIRTUAL_SPACE:
    case HEAP_GENERATION_LIMIT:
      return NULL;
    default:
      hal_halt();
  }
  KernelEvent* ready;
  SchedulerStatus created = scheduler_event_create(scheduler, &ready);
  if (created != SCHEDULER_OK) {
    if (heap_free(heap, storage) != HEAP_OK ||
        (created != SCHEDULER_OUT_OF_MEMORY && created != SCHEDULER_NO_VIRTUAL_SPACE &&
         created != SCHEDULER_LIMIT)) {
      hal_halt();
    }
    return NULL;
  }
  EndpointInbox* inbox = storage;
  *inbox = (EndpointInbox){.heap = heap, .scheduler = scheduler, .ready = ready, .references = 1};
  return inbox;
}

ObjectStatus endpoint_inbox_retain(EndpointInbox* inbox) {
  if (inbox->closed) {
    return OBJECT_TARGET_CLOSED;
  }
  if (inbox->references == SIZE_MAX) {
    return OBJECT_LIMIT;
  }
  ++inbox->references;
  return OBJECT_OK;
}

ObjectStatus endpoint_inbox_grant(EndpointInbox* inbox, ObjectTable* sender, ObjectHandle* out) {
  ObjectStatus status = endpoint_inbox_retain(inbox);
  if (status != OBJECT_OK) {
    return status;
  }
  status = object_table_attach_transfer(sender, inbox, out);
  if (status != OBJECT_OK) {
    endpoint_inbox_release(inbox);
  }
  return status;
}

ObjectStatus endpoint_inbox_offer(EndpointInbox* inbox, ObjectTable* source, ObjectHandle handle) {
  ObjectStatus status = offer_status(inbox);
  if (status == OBJECT_OK) {
    status = object_table_take_endpoint(source, handle, &inbox->pending);
    if (status == OBJECT_OK) {
      signal_offer(inbox);
    }
  }
  return status;
}

ObjectStatus endpoint_inbox_offer_owned(EndpointInbox* inbox, IpcEndpoint* endpoint) {
  if (endpoint == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  ObjectStatus status = offer_status(inbox);
  if (status == OBJECT_OK) {
    inbox->pending = endpoint;
    signal_offer(inbox);
  }
  return status;
}

static ObjectStatus offer_status(const EndpointInbox* inbox) {
  if (inbox->closed) {
    return OBJECT_TARGET_CLOSED;
  }
  if (inbox->pending != NULL) {
    return OBJECT_TARGET_BUSY;
  }
  return OBJECT_OK;
}

static void signal_offer(EndpointInbox* inbox) {
  if (scheduler_event_signal(inbox->scheduler, inbox->ready) != SCHEDULER_OK) {
    hal_halt();
  }
}

ObjectStatus endpoint_inbox_receive(EndpointInbox* inbox,
                                    ObjectTable* destination,
                                    uint64_t deadline,
                                    ObjectHandle* out) {
  if (inbox->closed || out == NULL || deadline == SCHEDULER_NO_DEADLINE) {
    return OBJECT_INVALID_ARGUMENT;
  }
  while (inbox->pending == NULL) {
    if (deadline == 0) {
      return OBJECT_TIMED_OUT;
    }
    SchedulerStatus waited = scheduler_wait_until(inbox->scheduler, inbox->ready, deadline);
    if (waited == SCHEDULER_TIMED_OUT) {
      return OBJECT_TIMED_OUT;
    }
    if (waited == SCHEDULER_INTERRUPTED) {
      return OBJECT_INTERRUPTED;
    }
    if (waited != SCHEDULER_OK) {
      hal_halt();
    }
  }
  IpcEndpoint* endpoint = inbox->pending;
  ObjectStatus status =
      object_table_attach_endpoint(destination, endpoint, ipc_endpoint_direction(endpoint), out);
  if (status == OBJECT_OK) {
    inbox->pending = NULL;
  }
  return status;
}

void endpoint_inbox_close(EndpointInbox* inbox) {
  if (inbox->closed) {
    hal_halt();
  }
  inbox->closed = true;
  if (inbox->pending != NULL && ipc_endpoint_close(inbox->pending) != IPC_OK) {
    hal_halt();
  }
  inbox->pending = NULL;
  endpoint_inbox_release(inbox);
}

void endpoint_inbox_release(EndpointInbox* inbox) {
  if (inbox->references == 0) {
    hal_halt();
  }
  --inbox->references;
  if (inbox->references == 0 &&
      (!inbox->closed || scheduler_event_destroy(inbox->scheduler, inbox->ready) != SCHEDULER_OK ||
       heap_free(inbox->heap, inbox) != HEAP_OK)) {
    hal_halt();
  }
}

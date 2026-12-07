// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../kernel/executive/endpoint_inbox.h"
#include "../kernel/executive/object_table.h"
#include "../kernel/executive/service_bindings.h"
#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/ipc.h"
#include "lumira/process.h"
#include "lumira/scheduler.h"

struct KernelHeap {
  size_t live;
  bool fail;
};

struct KernelEvent {
  bool open;
  bool pending;
};

struct Scheduler {
  KernelEvent events[3];
  IpcEndpoint* close_during_wait;
  size_t waits;
  bool fail_create;
};

static bool test_rollback(void);
static bool test_fifo(void);
typedef struct DeliveryTrial {
  bool accept;
  size_t observed_bytes;
  unsigned char data[3];
} DeliveryTrial;

static bool test_close(void);
static bool test_delivery(void);
static bool test_inbox(void);
static bool test_owned_offer(void);
static bool test_service_binding(void);
typedef struct ServiceRegistryTrial {
  EndpointInbox* current;
} ServiceRegistryTrial;

static bool test_service_reconnect(KernelHeap* heap,
                                   Scheduler* scheduler,
                                   ObjectTable* table,
                                   ServiceBinding** bindings,
                                   EndpointInbox* initial,
                                   ServiceRegistryTrial* registry);
static EndpointInbox* lookup_current(const void* context, uint64_t service_id);
static bool test_open_service(KernelHeap* heap,
                              EndpointInbox* inbox,
                              ObjectTable* table,
                              ServiceBinding** bindings);
static bool check_inbox(EndpointInbox* inbox,
                        ObjectTable* source,
                        ObjectTable* target,
                        KernelHeap* heap,
                        Scheduler* scheduler);
static bool copy_message(void* context, const void* data, size_t bytes);
static bool valid_event(const Scheduler* scheduler, const KernelEvent* event);
static void dispose_event(void* context, KernelEvent* event);
static void dispose_endpoint(IpcEndpoint* endpoint);

int main(void) {
  bool passed = (test_rollback() && test_fifo() && test_close() && test_delivery() &&
                 test_inbox() && test_owned_offer() && test_service_binding()) != 0;
  puts(passed ? "IPC: PASS (FIFO, timeout, peer closure, transfers and service reconnection)"
              : "IPC: FAIL");
  return passed ? 0 : 1;
}

static bool test_rollback(void) {
  KernelHeap heap = {.fail = true};
  Scheduler scheduler = {.fail_create = true};
  IpcEndpoint* sender = NULL;
  IpcEndpoint* receiver = NULL;
  if (ipc_channel_create(&heap, &scheduler, &sender, &sender) != IPC_INVALID_ARGUMENT ||
      ipc_channel_create(&heap, &scheduler, &sender, &receiver) != IPC_NO_MEMORY ||
      sender != NULL || receiver != NULL || heap.live != 0 || scheduler.events[0].open) {
    return false;
  }
  heap.fail = false;
  return (ipc_channel_create(&heap, &scheduler, &sender, &receiver) == IPC_NO_MEMORY &&
          sender == NULL && receiver == NULL && heap.live == 0 && !scheduler.events[0].open) != 0;
}

static bool test_fifo(void) {
  KernelHeap heap = {0};
  Scheduler scheduler = {.fail_create = false};
  IpcEndpoint* sender;
  IpcEndpoint* receiver;
  uint64_t message = UINT64_MAX;
  if (ipc_channel_create(&heap, &scheduler, &sender, &receiver) != IPC_OK ||
      ipc_endpoint_direction(sender) != IPC_SEND ||
      ipc_endpoint_direction(receiver) != IPC_RECEIVE ||
      ipc_send(receiver, 0) != IPC_INVALID_ARGUMENT ||
      ipc_receive(sender, 0, &message) != IPC_INVALID_ARGUMENT ||
      ipc_receive(receiver, SCHEDULER_NO_DEADLINE, &message) != IPC_INVALID_ARGUMENT ||
      ipc_receive(receiver, 0, &message) != IPC_TIMED_OUT || message != UINT64_MAX ||
      scheduler.waits != 0) {
    return false;
  }
  for (uint64_t i = 0; i < IPC_CHANNEL_CAPACITY; ++i) {
    if (ipc_send(sender, i) != IPC_OK) {
      return false;
    }
  }
  if (ipc_send(sender, 99) != IPC_QUEUE_FULL || ipc_receive(receiver, 0, &message) != IPC_OK ||
      message != 0 || ipc_send(sender, UINT64_MAX) != IPC_OK ||
      ipc_endpoint_close(sender) != IPC_OK) {
    return false;
  }
  for (uint64_t i = 1; i < IPC_CHANNEL_CAPACITY; ++i) {
    if (ipc_receive(receiver, 0, &message) != IPC_OK || message != i) {
      return false;
    }
  }
  return (ipc_receive(receiver, 0, &message) == IPC_OK && message == UINT64_MAX &&
          ipc_receive(receiver, 0, &message) == IPC_PEER_CLOSED && message == UINT64_MAX &&
          ipc_endpoint_close(receiver) == IPC_OK && heap.live == 0 && !scheduler.events[0].open) !=
         0;
}

static bool test_close(void) {
  KernelHeap heap = {0};
  Scheduler scheduler = {.fail_create = false};
  IpcEndpoint* sender;
  IpcEndpoint* receiver;
  uint64_t message = UINT64_MAX;
  if (ipc_channel_create(&heap, &scheduler, &sender, &receiver) != IPC_OK ||
      ipc_send(sender, 7) != IPC_OK || ipc_receive(receiver, 0, &message) != IPC_OK ||
      message != 7 || ipc_receive(receiver, 1, &message) != IPC_TIMED_OUT || message != 7 ||
      scheduler.waits != 2) {
    return false;
  }
  // Model an empty channel whose sender closes while receive is suspended.
  scheduler.close_during_wait = sender;
  if (ipc_receive(receiver, 1, &message) != IPC_PEER_CLOSED || message != 7 ||
      ipc_endpoint_close(receiver) != IPC_OK || heap.live != 0 || scheduler.events[0].open ||
      ipc_channel_create(&heap, &scheduler, &sender, &receiver) != IPC_OK ||
      ipc_send(sender, 9) != IPC_OK || ipc_endpoint_close(receiver) != IPC_OK) {
    return false;
  }
  return (ipc_send(sender, 10) == IPC_PEER_CLOSED && ipc_endpoint_close(sender) == IPC_OK &&
          heap.live == 0 && !scheduler.events[0].open) != 0;
}

static bool test_delivery(void) {
  KernelHeap heap = {0};
  Scheduler scheduler = {.fail_create = false};
  IpcEndpoint* sender;
  IpcEndpoint* receiver;
  unsigned char payload[] = {0x4c, 0, 0xbb};
  uint64_t scalar = UINT64_MAX;
  if (ipc_channel_create(&heap, &scheduler, &sender, &receiver) != IPC_OK ||
      ipc_send_bytes(sender, payload, 0) != IPC_INVALID_ARGUMENT ||
      ipc_send_bytes(sender, payload, IPC_MAX_MESSAGE_BYTES + 1) != IPC_INVALID_ARGUMENT ||
      ipc_send_bytes(sender, payload, sizeof payload) != IPC_OK || ipc_send(sender, 41) != IPC_OK ||
      ipc_receive(receiver, 0, &scalar) != IPC_DELIVERY_REJECTED || scalar != UINT64_MAX) {
    return false;
  }
  payload[0] = 0;
  DeliveryTrial trial = {.accept = false};
  if (ipc_deliver(receiver, 0, copy_message, &trial) != IPC_DELIVERY_REJECTED ||
      trial.observed_bytes != sizeof payload || trial.data[0] != 0) {
    return false;
  }
  trial.accept = true;
  return (ipc_deliver(receiver, 0, copy_message, &trial) == IPC_OK &&
          trial.observed_bytes == sizeof payload && trial.data[0] == 0x4c && trial.data[1] == 0 &&
          trial.data[2] == 0xbb && ipc_receive(receiver, 0, &scalar) == IPC_OK && scalar == 41 &&
          ipc_endpoint_close(sender) == IPC_OK && ipc_endpoint_close(receiver) == IPC_OK &&
          heap.live == 0) != 0;
}

static bool copy_message(void* context, const void* data, size_t bytes) {
  DeliveryTrial* trial = context;
  trial->observed_bytes = bytes;
  if (!trial->accept || bytes > sizeof trial->data) {
    return false;
  }
  return memcpy_s(trial->data, sizeof trial->data, data, bytes) == 0;
}

static bool test_inbox(void) {
  KernelHeap heap = {0};
  Scheduler scheduler = {.fail_create = true};
  if (endpoint_inbox_create(&heap, &scheduler) != NULL || heap.live != 0) {
    return false;
  }
  scheduler.fail_create = false;
  size_t size = object_table_size();
  void* source_storage = malloc(size);
  void* target_storage = malloc(size);
  ObjectDisposal disposal = {.event = dispose_event,
                             .endpoint = dispose_endpoint,
                             .transfer = endpoint_inbox_release};
  ObjectTable* source = object_table_initialize(source_storage, size, 1, disposal);
  ObjectTable* target = object_table_initialize(target_storage, size, 2, disposal);
  EndpointInbox* inbox = endpoint_inbox_create(&heap, &scheduler);
  bool passed = (source != NULL && target != NULL && inbox != NULL &&
                 check_inbox(inbox, source, target, &heap, &scheduler)) != 0;
  free(target_storage);
  free(source_storage);
  return passed;
}

static bool check_inbox(EndpointInbox* inbox,
                        ObjectTable* source,
                        ObjectTable* target,
                        KernelHeap* heap,
                        Scheduler* scheduler) {
  ObjectHandle permit;
  IpcEndpoint* send;
  IpcEndpoint* receive;
  ObjectChannelHandles original;
  ObjectHandle delivered = 0;
  EndpointInbox* found = NULL;
  if (endpoint_inbox_grant(inbox, source, &permit) != OBJECT_OK ||
      object_table_lookup_transfer(target, permit, &found) != OBJECT_INVALID_HANDLE ||
      found != NULL || object_table_lookup_transfer(source, permit, &found) != OBJECT_OK ||
      found != inbox || ipc_channel_create(heap, scheduler, &send, &receive) != IPC_OK ||
      object_table_attach_channel(source, send, receive, &original) != OBJECT_OK ||
      endpoint_inbox_receive(inbox, target, 0, &delivered) != OBJECT_TIMED_OUT || delivered != 0 ||
      ipc_send(send, 74) != IPC_OK ||
      endpoint_inbox_offer(inbox, source, original.receiver) != OBJECT_OK ||
      endpoint_inbox_offer(inbox, source, original.sender) != OBJECT_TARGET_BUSY ||
      object_table_close(source, original.receiver) != OBJECT_INVALID_HANDLE ||
      endpoint_inbox_receive(inbox, target, 0, &delivered) != OBJECT_OK ||
      delivered == original.receiver) {
    return false;
  }
  uint64_t value = 0;
  IpcEndpoint* borrowed;
  if (object_table_lookup_endpoint(target, delivered, IPC_RECEIVE, &borrowed) != OBJECT_OK ||
      borrowed != receive || ipc_receive(borrowed, 0, &value) != IPC_OK || value != 74 ||
      endpoint_inbox_offer(inbox, source, original.sender) != OBJECT_OK) {
    return false;
  }
  endpoint_inbox_close(inbox);
  return (endpoint_inbox_offer(inbox, source, original.sender) == OBJECT_TARGET_CLOSED &&
          ipc_receive(borrowed, 0, &value) == IPC_PEER_CLOSED &&
          object_table_close(target, delivered) == OBJECT_OK && heap->live == 1 &&
          object_table_close(source, permit) == OBJECT_OK && heap->live == 0 &&
          !scheduler->events[0].open && !scheduler->events[1].open) != 0;
}

static bool test_owned_offer(void) {
  KernelHeap heap = {0};
  Scheduler scheduler = {.fail_create = false};
  EndpointInbox* inbox = endpoint_inbox_create(&heap, &scheduler);
  if (inbox == NULL) {
    return false;
  }
  IpcEndpoint* send;
  IpcEndpoint* receive;
  if (ipc_channel_create(&heap, &scheduler, &send, &receive) != IPC_OK) {
    endpoint_inbox_close(inbox);
    return false;
  }
  ObjectStatus offered = endpoint_inbox_offer_owned(inbox, send);
  if (offered != OBJECT_OK) {
    endpoint_inbox_close(inbox);
    dispose_endpoint(send);
    dispose_endpoint(receive);
    return false;
  }
  ObjectStatus busy = endpoint_inbox_offer_owned(inbox, receive);
  endpoint_inbox_close(inbox);
  if (busy != OBJECT_TARGET_BUSY) {
    return false;
  }
  uint64_t unchanged = UINT64_MAX;
  IpcStatus ended = ipc_receive(receive, 0, &unchanged);
  dispose_endpoint(receive);
  return (ended == IPC_PEER_CLOSED && unchanged == UINT64_MAX && heap.live == 0 &&
          !scheduler.events[0].open && !scheduler.events[1].open) != 0;
}

static void dispose_event(void* context, KernelEvent* event) {
  (void)context;
  (void)event;
  hal_halt();
}

static void dispose_endpoint(IpcEndpoint* endpoint) {
  if (ipc_endpoint_close(endpoint) != IPC_OK) {
    hal_halt();
  }
}

[[noreturn]] void hal_halt(void) {
  abort();
}

static bool test_service_binding(void) {
  KernelHeap heap = {0};
  Scheduler scheduler = {.fail_create = false};
  const size_t bytes = object_table_size();
  void* storage = malloc(bytes);
  ObjectDisposal disposal = {.event = dispose_event, .transfer = endpoint_inbox_release};
  ObjectTable* table = object_table_initialize(storage, bytes, 42, disposal);
  if (table == NULL) {
    free(storage);
    return false;
  }
  EndpointInbox* inbox = endpoint_inbox_create(&heap, &scheduler);
  if (inbox == NULL) {
    free(storage);
    return false;
  }
  ServiceBinding* bindings = NULL;
  bool opened = test_open_service(&heap, inbox, table, &bindings);
  endpoint_inbox_close(inbox);
  EndpointInbox* successor = endpoint_inbox_create(&heap, &scheduler);
  ObjectHandle out = UINT64_MAX;
  bool closed = (successor != NULL &&
                 service_bind(&bindings, &heap, 1, successor) == PROCESS_ALREADY_EXISTS &&
                 service_open(bindings, table, 1, &out) == OBJECT_TARGET_CLOSED &&
                 out == UINT64_MAX && scheduler.events[0].open) != 0;
  ServiceRegistryTrial registry = {0};
  bool reconnected =
      (successor != NULL &&
       test_service_reconnect(&heap, &scheduler, table, &bindings, successor, &registry)) != 0;
  service_release(bindings, &heap);
  size_t pending_handles = object_table_drain(table);
  free(storage);
  return (opened && closed && reconnected && pending_handles == 0 && heap.live == 0 &&
          !scheduler.events[0].open && !scheduler.events[1].open && !scheduler.events[2].open) != 0;
}

static bool test_service_reconnect(KernelHeap* heap,
                                   Scheduler* scheduler,
                                   ObjectTable* table,
                                   ServiceBinding** bindings,
                                   EndpointInbox* initial,
                                   ServiceRegistryTrial* registry) {
  ObjectHandle untouched = UINT64_MAX;
  heap->fail = true;
  ProcessStatus rollback = service_bind_name(bindings, heap, 2, lookup_current, registry);
  heap->fail = false;
  bool bound =
      (rollback == PROCESS_NO_MEMORY &&
       service_open(*bindings, table, 2, &untouched) == OBJECT_ACCESS_DENIED &&
       service_bind_name(bindings, heap, 1, lookup_current, registry) == PROCESS_ALREADY_EXISTS &&
       service_bind_name(bindings, heap, 2, lookup_current, registry) == PROCESS_OK &&
       service_open(*bindings, table, 2, &untouched) == OBJECT_TARGET_CLOSED &&
       untouched == UINT64_MAX) != 0;
  registry->current = initial;
  ObjectHandle first = 0;
  bool opened = (bound && service_open(*bindings, table, 2, &first) == OBJECT_OK) != 0;
  registry->current = NULL;
  endpoint_inbox_close(initial);
  bool gap = (service_open(*bindings, table, 2, &untouched) == OBJECT_TARGET_CLOSED &&
              untouched == UINT64_MAX) != 0;
  EndpointInbox* replacement = endpoint_inbox_create(heap, scheduler);
  if (replacement == NULL) {
    return false;
  }
  registry->current = replacement;
  ObjectHandle second;
  EndpointInbox* target;
  bool replaced =
      (opened && gap && service_open(*bindings, table, 2, &second) == OBJECT_OK &&
       first != second && object_table_lookup_transfer(table, first, &target) == OBJECT_OK &&
       target == initial && endpoint_inbox_retain(target) == OBJECT_TARGET_CLOSED &&
       object_table_lookup_transfer(table, second, &target) == OBJECT_OK && target == replacement &&
       object_table_close(table, first) == OBJECT_OK &&
       object_table_close(table, second) == OBJECT_OK) != 0;
  registry->current = NULL;
  endpoint_inbox_close(replacement);
  return replaced;
}

static EndpointInbox* lookup_current(const void* context, uint64_t service_id) {
  const ServiceRegistryTrial* registry = context;
  return service_id == 2 ? registry->current : NULL;
}

static bool test_open_service(KernelHeap* heap,
                              EndpointInbox* inbox,
                              ObjectTable* table,
                              ServiceBinding** bindings) {
  ObjectHandle first = UINT64_MAX;
  if (service_open(NULL, table, 1, &first) != OBJECT_ACCESS_DENIED || first != UINT64_MAX) {
    return false;
  }
  heap->fail = true;
  ProcessStatus rollback = service_bind(bindings, heap, 1, inbox);
  heap->fail = false;
  if (rollback != PROCESS_NO_MEMORY || *bindings != NULL || heap->live != 1 ||
      service_bind(bindings, heap, 1, inbox) != PROCESS_OK ||
      service_bind(bindings, heap, 1, inbox) != PROCESS_ALREADY_EXISTS ||
      service_open(*bindings, table, 2, &first) != OBJECT_ACCESS_DENIED || first != UINT64_MAX ||
      service_open(*bindings, table, 1, &first) != OBJECT_OK ||
      object_table_close(table, first) != OBJECT_OK) {
    return false;
  }
  ObjectHandle replacement;
  EndpointInbox* found;
  return (service_open(*bindings, table, 1, &replacement) == OBJECT_OK && replacement != first &&
          object_table_lookup_transfer(table, replacement, &found) == OBJECT_OK && found == inbox &&
          object_table_close(table, replacement) == OBJECT_OK) != 0;
}

// Hosted services model retention, allocation failures and callbacks while
// the tested channel is suspended. QEMU covers the real scheduler paths.
HeapStatus heap_allocate(KernelHeap* heap, size_t bytes, void** out_block) {
  void* block = heap->fail ? NULL : calloc(1, bytes);
  if (block == NULL) {
    return HEAP_OUT_OF_MEMORY;
  }
  ++heap->live;
  *out_block = block;
  return HEAP_OK;
}

HeapStatus heap_free(KernelHeap* heap, void* block) {
  free(block);
  --heap->live;
  return HEAP_OK;
}

SchedulerStatus scheduler_event_create(Scheduler* scheduler, KernelEvent** out_event) {
  if (scheduler->fail_create) {
    return SCHEDULER_OUT_OF_MEMORY;
  }
  for (size_t i = 0; i < sizeof scheduler->events / sizeof scheduler->events[0]; ++i) {
    if (!scheduler->events[i].open) {
      scheduler->events[i] = (KernelEvent){.open = true};
      *out_event = &scheduler->events[i];
      return SCHEDULER_OK;
    }
  }
  return SCHEDULER_LIMIT;
}

static bool valid_event(const Scheduler* scheduler, const KernelEvent* event) {
  for (size_t i = 0; i < sizeof scheduler->events / sizeof scheduler->events[0]; ++i) {
    if (event == &scheduler->events[i]) {
      return event->open;
    }
  }
  return false;
}

SchedulerStatus scheduler_event_destroy(Scheduler* scheduler, KernelEvent* event) {
  if (!valid_event(scheduler, event)) {
    return SCHEDULER_INVALID_EVENT;
  }
  *event = (KernelEvent){.open = false};
  return SCHEDULER_OK;
}

SchedulerStatus scheduler_event_signal(Scheduler* scheduler, KernelEvent* event) {
  if (!valid_event(scheduler, event)) {
    return SCHEDULER_INVALID_EVENT;
  }
  event->pending = true;
  return SCHEDULER_OK;
}

SchedulerStatus
scheduler_wait_until(Scheduler* scheduler, KernelEvent* event, uint64_t deadline_ns) {
  if (!valid_event(scheduler, event) || deadline_ns == 0 || deadline_ns == SCHEDULER_NO_DEADLINE) {
    return SCHEDULER_INVALID_ARGUMENT;
  }
  ++scheduler->waits;
  if (scheduler->close_during_wait != NULL) {
    IpcEndpoint* sender = scheduler->close_during_wait;
    scheduler->close_during_wait = NULL;
    if (ipc_endpoint_close(sender) != IPC_OK) {
      return SCHEDULER_CORRUPT;
    }
  }
  bool pending = event->pending;
  event->pending = false;
  return pending ? SCHEDULER_OK : SCHEDULER_TIMED_OUT;
}

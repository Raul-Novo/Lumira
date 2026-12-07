// SPDX-License-Identifier: MIT
#include "service_bindings.h"

#include <stddef.h>
#include <stdint.h>

#include "endpoint_inbox.h"
#include "lumira/hal.h"
#include "lumira/heap.h"
#include "lumira/process.h"
#include "object_table.h"

struct ServiceBinding {
  ServiceBinding* next;
  EndpointInbox* inbox;
  ServiceLookup lookup;
  const void* context;
  uint64_t service_id;
};

static const ServiceBinding* find_service(const ServiceBinding* bindings, uint64_t service_id);
static ProcessStatus
bind_target(ServiceBinding** bindings, KernelHeap* heap, ServiceBinding target);

ProcessStatus service_bind(ServiceBinding** bindings,
                           KernelHeap* heap,
                           uint64_t service_id,
                           EndpointInbox* inbox) {
  if (inbox == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  return bind_target(bindings, heap, (ServiceBinding){.inbox = inbox, .service_id = service_id});
}

ProcessStatus service_bind_name(ServiceBinding** bindings,
                                KernelHeap* heap,
                                uint64_t service_id,
                                ServiceLookup lookup,
                                const void* context) {
  if (lookup == NULL || context == NULL) {
    return PROCESS_INVALID_ARGUMENT;
  }
  return bind_target(
      bindings,
      heap,
      (ServiceBinding){.lookup = lookup, .context = context, .service_id = service_id});
}

static ProcessStatus
bind_target(ServiceBinding** bindings, KernelHeap* heap, ServiceBinding target) {
  if (bindings == NULL || heap == NULL || target.service_id == 0) {
    return PROCESS_INVALID_ARGUMENT;
  }
  if (find_service(*bindings, target.service_id) != NULL) {
    return PROCESS_ALREADY_EXISTS;
  }
  if (target.inbox != NULL) {
    ObjectStatus retained = endpoint_inbox_retain(target.inbox);
    if (retained != OBJECT_OK) {
      return retained == OBJECT_LIMIT ? PROCESS_LIMIT : PROCESS_BAD_STATE;
    }
  }
  void* storage;
  HeapStatus allocated = heap_allocate(heap, sizeof(ServiceBinding), &storage);
  if (allocated != HEAP_OK) {
    if (target.inbox != NULL) {
      endpoint_inbox_release(target.inbox);
    }
    switch (allocated) {
      case HEAP_NO_VIRTUAL_SPACE:
      case HEAP_OUT_OF_MEMORY:
        return PROCESS_NO_MEMORY;
      case HEAP_GENERATION_LIMIT:
        return PROCESS_LIMIT;
      default:
        return PROCESS_CORRUPT;
    }
  }
  ServiceBinding* binding = storage;
  target.next = *bindings;
  *binding = target;
  *bindings = binding;
  return PROCESS_OK;
}

ObjectStatus service_open(const ServiceBinding* bindings,
                          ObjectTable* objects,
                          uint64_t service_id,
                          ObjectHandle* out) {
  if (objects == NULL || service_id == 0 || out == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  const ServiceBinding* binding = find_service(bindings, service_id);
  if (binding == NULL) {
    return OBJECT_ACCESS_DENIED;
  }
  EndpointInbox* target =
      binding->lookup == NULL ? binding->inbox : binding->lookup(binding->context, service_id);
  return target == NULL ? OBJECT_TARGET_CLOSED : endpoint_inbox_grant(target, objects, out);
}

void service_release(ServiceBinding* bindings, KernelHeap* heap) {
  while (bindings != NULL) {
    ServiceBinding* next = bindings->next;
    if (bindings->inbox != NULL) {
      endpoint_inbox_release(bindings->inbox);
    }
    if (heap_free(heap, bindings) != HEAP_OK) {
      hal_halt();
    }
    bindings = next;
  }
}

static const ServiceBinding* find_service(const ServiceBinding* bindings, uint64_t service_id) {
  while (bindings != NULL && bindings->service_id != service_id) {
    bindings = bindings->next;
  }
  return bindings;
}

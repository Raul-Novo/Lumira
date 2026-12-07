// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/process.h"
#include "object_table.h"

typedef struct ServiceBinding ServiceBinding;
// Borrow a live inbox under the same kernel-root and BSP serialization as
// service_open. NULL means the authorized name has no current instance.
typedef EndpointInbox* (*ServiceLookup)(const void* context, uint64_t service_id);

// One private list per client, serialized on the BSP under the kernel root.
// A binding retains the specific inbox instance, including after it closes.
[[nodiscard]] ProcessStatus service_bind(ServiceBinding** bindings,
                                         KernelHeap* heap,
                                         uint64_t service_id,
                                         EndpointInbox* inbox);
// A named binding keeps only the lookup and a borrowed context that outlives
// the list. Each successful open still issues an instance-bound permit.
[[nodiscard]] ProcessStatus service_bind_name(ServiceBinding** bindings,
                                              KernelHeap* heap,
                                              uint64_t service_id,
                                              ServiceLookup lookup,
                                              const void* context);
// A missing binding is access denied. Failure leaves out unchanged.
[[nodiscard]] ObjectStatus service_open(const ServiceBinding* bindings,
                                        ObjectTable* objects,
                                        uint64_t service_id,
                                        ObjectHandle* out);
void service_release(ServiceBinding* bindings, KernelHeap* heap);

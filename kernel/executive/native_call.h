// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/ipc.h"
#include "lumira/scheduler.h"
#include "lumira/user_service.h"
#include "lumira/vmm.h"
#include "object_table.h"

typedef struct ServiceBinding ServiceBinding;

typedef struct NativeProcessService {
  Scheduler* scheduler;
  KernelHeap* heap;
  ObjectTable* objects;
  const Vmm* address_space;
  EndpointInbox* inbox;
  ServiceBinding* bindings;
} NativeProcessService;

// Context is the current NativeProcessService, borrowed from the manager.
[[nodiscard]] UserServiceReply native_call_dispatch(void* context,
                                                    const UserServiceRequest* request);
// Deferred work runs with the kernel root and no active RSP0 loan.
[[nodiscard]] UserServiceReply native_call_complete(void* context,
                                                    const UserServiceRequest* request);

[[nodiscard]] UserServiceReply native_object_reply(ObjectStatus status, uint64_t value);
void native_event_release(void* context, KernelEvent* event);
void native_endpoint_release(IpcEndpoint* endpoint);
[[nodiscard]] bool native_deadline(uint64_t duration, uint64_t* out);
[[nodiscard]] UserServiceReply native_channel_create(const NativeProcessService* service,
                                                     uint64_t destination);
[[nodiscard]] UserServiceReply
native_channel_transfer(const NativeProcessService* service, uint64_t permit, uint64_t endpoint);
[[nodiscard]] UserServiceReply native_channel_accept(const NativeProcessService* service,
                                                     uint64_t timeout_ns);
[[nodiscard]] UserServiceReply native_channel_call(const NativeProcessService* service,
                                                   const UserServiceRequest* request);

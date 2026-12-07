// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/scheduler.h"
#include "object_table.h"

// The recipient owns one reference and alone may receive. Permit handles
// retain independent references. All operations run on the BSP with IF=0
// and the kernel root installed. Heap and scheduler outlive all references.
[[nodiscard]] EndpointInbox* endpoint_inbox_create(KernelHeap* heap, Scheduler* scheduler);
[[nodiscard]] ObjectStatus endpoint_inbox_retain(EndpointInbox* inbox);
[[nodiscard]] ObjectStatus
endpoint_inbox_grant(EndpointInbox* inbox, ObjectTable* sender, ObjectHandle* out);
// A successful offer retires the source handle. Failure preserves it.
[[nodiscard]] ObjectStatus
endpoint_inbox_offer(EndpointInbox* inbox, ObjectTable* source, ObjectHandle handle);
// An owned kernel endpoint bypasses the sender table. Failure preserves it.
[[nodiscard]] ObjectStatus endpoint_inbox_offer_owned(EndpointInbox* inbox, IpcEndpoint* endpoint);
// Zero polls. Other deadlines are absolute and finite. A full destination
// table leaves the endpoint pending and the output untouched.
[[nodiscard]] ObjectStatus endpoint_inbox_receive(EndpointInbox* inbox,
                                                  ObjectTable* destination,
                                                  uint64_t deadline,
                                                  ObjectHandle* out);
// Close reception even while permit holders remain. Drops the owner's
// reference and closes an endpoint still in the inbox.
void endpoint_inbox_close(EndpointInbox* inbox);
// Drop a permit or a service binding reference.
void endpoint_inbox_release(EndpointInbox* inbox);

// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/ipc.h"
#include "lumira/scheduler.h"

typedef struct ObjectTable ObjectTable;
typedef struct EndpointInbox EndpointInbox;
typedef uint64_t ObjectHandle;
typedef struct ObjectChannelHandles {
  ObjectHandle sender;
  ObjectHandle receiver;
} ObjectChannelHandles;

typedef struct ObjectDisposal {
  void (*event)(void* context, KernelEvent* event);
  void* event_context;
  void (*endpoint)(IpcEndpoint* endpoint);
  void (*transfer)(EndpointInbox* inbox);
} ObjectDisposal;

typedef enum ObjectStatus {
  OBJECT_OK,
  OBJECT_INVALID_ARGUMENT,
  OBJECT_INVALID_HANDLE,
  OBJECT_ACCESS_DENIED,
  OBJECT_LIMIT,
  OBJECT_TYPE_MISMATCH,
  OBJECT_TARGET_BUSY,
  OBJECT_TARGET_CLOSED,
  OBJECT_TIMED_OUT,
  OBJECT_INTERRUPTED,
} ObjectStatus;

typedef enum ObjectEventAccess {
  OBJECT_EVENT_WAIT,
  OBJECT_EVENT_SIGNAL,
} ObjectEventAccess;

// BSP/IF=0 serializes all tables. Storage stays live until the table is empty.
// The event release callback receives the last reference and must dispose of
// it before returning. The caller holds the kernel root for close and drain.
[[nodiscard]] size_t object_table_size(void);
[[nodiscard]] ObjectTable*
object_table_initialize(void* storage, size_t bytes, uint64_t identity, ObjectDisposal disposal);

// Outputs remain unchanged on failure. Handles belong to their own table.
[[nodiscard]] uint64_t object_table_identity(const ObjectTable* table);
[[nodiscard]] ObjectStatus object_table_open_self(ObjectTable* table, ObjectHandle* out);
[[nodiscard]] ObjectStatus
object_table_query(ObjectTable* table, ObjectHandle handle, uint64_t* out_identity);
// Each successful attachment takes exactly one owned scheduler reference.
// Duplicates within the table share the adopted reference.
[[nodiscard]] ObjectStatus
object_table_attach_event(ObjectTable* table, KernelEvent* event, ObjectHandle* out);
// Narrow grant. No duplication rights are included.
[[nodiscard]] ObjectStatus object_table_grant_event(ObjectTable* table,
                                                    KernelEvent* event,
                                                    ObjectEventAccess access,
                                                    ObjectHandle* out);
// Borrows the event while the handle stays open. The single user thread
// cannot close or duplicate that handle while it is blocked in a wait.
[[nodiscard]] ObjectStatus object_table_lookup_event(ObjectTable* table,
                                                     ObjectHandle handle,
                                                     ObjectEventAccess access,
                                                     KernelEvent** out);
// Adopt the unique endpoint owner on success. The direction is fixed
// when the kernel creates the channel. Endpoint handles cannot be duplicated.
[[nodiscard]] ObjectStatus object_table_attach_endpoint(ObjectTable* table,
                                                        IpcEndpoint* endpoint,
                                                        IpcDirection direction,
                                                        ObjectHandle* out);
// Adopt both unique owners returned by ipc_channel_create. A failure
// preserves the table, the output, and ownership of both endpoints.
[[nodiscard]] ObjectStatus object_table_attach_channel(ObjectTable* table,
                                                       IpcEndpoint* sender,
                                                       IpcEndpoint* receiver,
                                                       ObjectChannelHandles* out);
[[nodiscard]] ObjectStatus object_table_lookup_endpoint(ObjectTable* table,
                                                        ObjectHandle handle,
                                                        IpcDirection direction,
                                                        IpcEndpoint** out);
// Take the unique owner without closing its endpoint. The token is retired
// on success, and the caller must adopt or release the returned endpoint.
[[nodiscard]] ObjectStatus
object_table_take_endpoint(ObjectTable* table, ObjectHandle handle, IpcEndpoint** out);
// Adopt one inbox reference. Only the transfer operation can borrow it.
[[nodiscard]] ObjectStatus
object_table_attach_transfer(ObjectTable* table, EndpointInbox* inbox, ObjectHandle* out);
[[nodiscard]] ObjectStatus
object_table_lookup_transfer(ObjectTable* table, ObjectHandle handle, EndpointInbox** out);
// The copy grants query for identity objects or wait for events.
[[nodiscard]] ObjectStatus
object_table_duplicate_read_only(ObjectTable* table, ObjectHandle source, ObjectHandle* out);
[[nodiscard]] ObjectStatus object_table_close(ObjectTable* table, ObjectHandle handle);

[[nodiscard]] size_t object_table_drain(ObjectTable* table);
[[nodiscard]] bool object_table_empty(const ObjectTable* table);

// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "endpoint_inbox.h"
#include "lumira/hal.h"
#include "lumira/ipc.h"
#include "lumira/native_calls.h"
#include "lumira/user_service.h"
#include "lumira/vmm.h"
#include "native_call.h"
#include "object_table.h"

typedef struct NativeDelivery {
  const Vmm* user;
  uint64_t address;
  size_t capacity;
  UserServiceReply reply;
} NativeDelivery;

static_assert((sizeof(LumiraNativeBuffer) == 24 && offsetof(LumiraNativeBuffer, bytes) == 8 &&
               offsetof(LumiraNativeBuffer, timeout_ns) == 16) != 0,
              "The native buffer descriptor has three 64-bit fields");
static_assert((unsigned int)LUMIRA_NATIVE_MESSAGE_MAX == (unsigned int)IPC_MAX_MESSAGE_BYTES,
              "The native ABI exposes the channel message limit");
static_assert((sizeof(LumiraNativeChannel) == 16 && offsetof(LumiraNativeChannel, receiver) == 8) !=
                  0,
              "The native channel result has two 64-bit handles");

static UserServiceReply scalar_call(IpcEndpoint* endpoint, uint64_t operand, bool send);
static UserServiceReply
buffer_call(const Vmm* user, IpcEndpoint* endpoint, uint64_t descriptor, bool send);
static UserServiceReply
send_buffer(const Vmm* user, IpcEndpoint* endpoint, const LumiraNativeBuffer* buffer);
static bool deliver_buffer(void* context, const void* data, size_t bytes);
static LumiraNativeStatus copy_status(VmmStatus status);
static UserServiceReply ipc_reply(IpcStatus status, uint64_t value);

void native_endpoint_release(IpcEndpoint* endpoint) {
  if (ipc_endpoint_close(endpoint) != IPC_OK) {
    hal_halt();
  }
}

UserServiceReply native_channel_create(const NativeProcessService* service, uint64_t destination) {
  IpcEndpoint* sender;
  IpcEndpoint* receiver;
  IpcStatus created = ipc_channel_create(service->heap, service->scheduler, &sender, &receiver);
  if (created != IPC_OK) {
    return ipc_reply(created, 0);
  }
  ObjectChannelHandles handles;
  ObjectStatus attached = object_table_attach_channel(service->objects, sender, receiver, &handles);
  if (attached != OBJECT_OK) {
    native_endpoint_release(receiver);
    native_endpoint_release(sender);
    return native_object_reply(attached, 0);
  }

  const LumiraNativeChannel result = {handles.sender, handles.receiver};
  LumiraNativeStatus status =
      copy_status(vmm_copy_to_user(service->address_space, destination, &result, sizeof result));
  if (status != LUMIRA_NATIVE_OK) {
    // Both handles are still private. Close them before resuming the process.
    ObjectStatus closed_receiver = object_table_close(service->objects, handles.receiver);
    ObjectStatus closed_sender = object_table_close(service->objects, handles.sender);
    if (closed_receiver != OBJECT_OK || closed_sender != OBJECT_OK) {
      hal_halt();
    }
  }
  return (UserServiceReply){.status = status};
}

UserServiceReply
native_channel_transfer(const NativeProcessService* service, uint64_t permit, uint64_t endpoint) {
  EndpointInbox* inbox;
  ObjectStatus status = object_table_lookup_transfer(service->objects, permit, &inbox);
  if (status == OBJECT_OK) {
    status = endpoint_inbox_offer(inbox, service->objects, endpoint);
  }
  return native_object_reply(status, 0);
}

UserServiceReply native_channel_accept(const NativeProcessService* service, uint64_t timeout_ns) {
  if (service->inbox == NULL) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_ACCESS_DENIED};
  }
  uint64_t deadline;
  if (!native_deadline(timeout_ns, &deadline)) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  ObjectHandle handle = 0;
  ObjectStatus status = endpoint_inbox_receive(service->inbox, service->objects, deadline, &handle);
  return native_object_reply(status, handle);
}

UserServiceReply native_channel_call(const NativeProcessService* service,
                                     const UserServiceRequest* request) {
  uint64_t operation = request->operation;
  bool send =
      (operation == LUMIRA_NATIVE_SEND_MESSAGE || operation == LUMIRA_NATIVE_SEND_BUFFER) != 0;
  IpcDirection direction = send ? IPC_SEND : IPC_RECEIVE;
  IpcEndpoint* endpoint;
  ObjectStatus found =
      object_table_lookup_endpoint(service->objects, request->argument, direction, &endpoint);
  if (found != OBJECT_OK) {
    return native_object_reply(found, 0);
  }
  if (operation == LUMIRA_NATIVE_SEND_BUFFER || operation == LUMIRA_NATIVE_RECEIVE_BUFFER) {
    return buffer_call(service->address_space, endpoint, request->extra, send);
  }
  return scalar_call(endpoint, request->extra, send);
}

static UserServiceReply scalar_call(IpcEndpoint* endpoint, uint64_t operand, bool send) {
  if (send) {
    return ipc_reply(ipc_send(endpoint, operand), 0);
  }
  uint64_t deadline;
  if (!native_deadline(operand, &deadline)) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  uint64_t message = 0;
  IpcStatus status = ipc_receive(endpoint, deadline, &message);
  return ipc_reply(status, message);
}

static UserServiceReply
buffer_call(const Vmm* user, IpcEndpoint* endpoint, uint64_t descriptor, bool send) {
  LumiraNativeBuffer buffer;
  LumiraNativeStatus status =
      copy_status(vmm_copy_from_user(user, &buffer, descriptor, sizeof buffer));
  if (status != LUMIRA_NATIVE_OK) {
    return (UserServiceReply){.status = status};
  }
  if (buffer.bytes == 0 || buffer.bytes > LUMIRA_NATIVE_MESSAGE_MAX ||
      (send && buffer.timeout_ns != 0)) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  if (send) {
    return send_buffer(user, endpoint, &buffer);
  }
  uint64_t deadline;
  if (!native_deadline(buffer.timeout_ns, &deadline)) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  NativeDelivery delivery = {.user = user,
                             .address = buffer.address,
                             .capacity = (size_t)buffer.bytes};
  IpcStatus received = ipc_deliver(endpoint, deadline, deliver_buffer, &delivery);
  return received == IPC_OK || received == IPC_DELIVERY_REJECTED ? delivery.reply
                                                                 : ipc_reply(received, 0);
}

static UserServiceReply
send_buffer(const Vmm* user, IpcEndpoint* endpoint, const LumiraNativeBuffer* buffer) {
  unsigned char data[LUMIRA_NATIVE_MESSAGE_MAX];
  size_t bytes = (size_t)buffer->bytes;
  LumiraNativeStatus status = copy_status(vmm_copy_from_user(user, data, buffer->address, bytes));
  if (status != LUMIRA_NATIVE_OK) {
    return (UserServiceReply){.status = status};
  }
  return ipc_reply(ipc_send_bytes(endpoint, data, bytes), 0);
}

static bool deliver_buffer(void* context, const void* data, size_t bytes) {
  NativeDelivery* delivery = context;
  if (bytes > delivery->capacity) {
    delivery->reply = (UserServiceReply){.status = LUMIRA_NATIVE_MESSAGE_SIZE, .value = bytes};
    return false;
  }
  LumiraNativeStatus status =
      copy_status(vmm_copy_to_user(delivery->user, delivery->address, data, bytes));
  delivery->reply =
      (UserServiceReply){.status = status, .value = status == LUMIRA_NATIVE_OK ? bytes : 0};
  return status == LUMIRA_NATIVE_OK;
}

static LumiraNativeStatus copy_status(VmmStatus status) {
  switch (status) {
    case VMM_OK:
      return LUMIRA_NATIVE_OK;
    case VMM_INVALID_ARGUMENT:
    case VMM_NOT_MAPPED:
    case VMM_ACCESS_DENIED:
      return LUMIRA_NATIVE_INVALID_BUFFER;
    default:
      hal_halt();
  }
}

static UserServiceReply ipc_reply(IpcStatus status, uint64_t value) {
  switch (status) {
    case IPC_OK:
      return (UserServiceReply){.status = LUMIRA_NATIVE_OK, .value = value};
    case IPC_QUEUE_FULL:
      return (UserServiceReply){.status = LUMIRA_NATIVE_QUEUE_FULL};
    case IPC_NO_MEMORY:
      return (UserServiceReply){.status = LUMIRA_NATIVE_NO_MEMORY};
    case IPC_PEER_CLOSED:
      return (UserServiceReply){.status = LUMIRA_NATIVE_PEER_CLOSED};
    case IPC_DELIVERY_REJECTED:
      return (UserServiceReply){.status = LUMIRA_NATIVE_MESSAGE_SIZE};
    case IPC_TIMED_OUT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_TIMED_OUT};
    case IPC_INTERRUPTED:
      return (UserServiceReply){.action = USER_SERVICE_INTERRUPTED};
    default:
      hal_halt();
  }
}

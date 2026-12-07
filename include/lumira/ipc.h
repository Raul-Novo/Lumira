// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/scheduler.h"

enum {
  IPC_CHANNEL_CAPACITY = 4,
  IPC_MAX_MESSAGE_BYTES = 256
};

typedef struct IpcEndpoint IpcEndpoint;
typedef enum IpcDirection {
  IPC_SEND,
  IPC_RECEIVE,
} IpcDirection;

typedef enum IpcStatus {
  IPC_OK,
  IPC_INVALID_ARGUMENT,
  IPC_NO_MEMORY,
  IPC_QUEUE_FULL,
  IPC_TIMED_OUT,
  IPC_PEER_CLOSED,
  IPC_CORRUPT,
  IPC_DELIVERY_REJECTED,
  IPC_INTERRUPTED,
} IpcStatus;

// BSP threads under the kernel root. IF=0 serializes channel operations.
// The heap and scheduler outlive both endpoints. A successful create returns
// one unique owner for each direction. Each owner releases its endpoint once.
[[nodiscard]] IpcStatus ipc_channel_create(KernelHeap* heap,
                                           Scheduler* scheduler,
                                           IpcEndpoint** out_sender,
                                           IpcEndpoint** out_receiver);
[[nodiscard]] IpcDirection ipc_endpoint_direction(const IpcEndpoint* endpoint);
// Sending is nonblocking. A rejected send leaves the queue unchanged.
[[nodiscard]] IpcStatus ipc_send(IpcEndpoint* endpoint, uint64_t message);
// Finite absolute monotonic deadline, with zero for polling. This call may
// schedule. Queued messages precede end-of-stream. Failure preserves output.
// A message with a different size reports IPC_DELIVERY_REJECTED and stays queued.
// Cancellation of a deferred native receive reports IPC_INTERRUPTED.
[[nodiscard]] IpcStatus ipc_receive(IpcEndpoint* endpoint, uint64_t deadline, uint64_t* out);
// Copies 1..IPC_MAX_MESSAGE_BYTES into the queue before returning.
[[nodiscard]] IpcStatus ipc_send_bytes(IpcEndpoint* endpoint, const void* data, size_t bytes);
// The consumer borrows the queued bytes during the callback, with IF=0.
// It must not schedule, reenter the channel, or retain the pointer.
// Returning false reports IPC_DELIVERY_REJECTED and preserves the message.
typedef bool (*IpcDelivery)(void* context, const void* data, size_t bytes);
[[nodiscard]] IpcStatus
ipc_deliver(IpcEndpoint* endpoint, uint64_t deadline, IpcDelivery delivery, void* context);
// Closing a receiver discards pending messages. Closing a sender wakes the
// receiver, which can drain the queue. The last close frees the channel.
[[nodiscard]] IpcStatus ipc_endpoint_close(IpcEndpoint* endpoint);

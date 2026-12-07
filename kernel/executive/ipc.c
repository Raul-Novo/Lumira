// SPDX-License-Identifier: MIT
#include "lumira/ipc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../runtime/bytes.h"
#include "lumira/heap.h"
#include "lumira/scheduler.h"

typedef struct IpcChannel IpcChannel;

struct IpcEndpoint {
  IpcChannel* channel;
  IpcDirection direction;
  bool open;
};

typedef struct IpcMessage {
  unsigned char data[IPC_MAX_MESSAGE_BYTES];
  size_t bytes;
} IpcMessage;

struct IpcChannel {
  KernelHeap* heap;
  Scheduler* scheduler;
  KernelEvent* readable;
  IpcEndpoint sender;
  IpcEndpoint receiver;
  IpcMessage messages[IPC_CHANNEL_CAPACITY];
  unsigned int first;
  unsigned int count;
};

static bool deliver_scalar(void* context, const void* data, size_t bytes);
static IpcStatus release_channel(IpcChannel* channel);

IpcStatus ipc_channel_create(KernelHeap* heap,
                             Scheduler* scheduler,
                             IpcEndpoint** out_sender,
                             IpcEndpoint** out_receiver) {
  if (heap == NULL || scheduler == NULL || out_sender == NULL || out_receiver == NULL ||
      out_sender == out_receiver) {
    return IPC_INVALID_ARGUMENT;
  }
  void* storage;
  HeapStatus allocated = heap_allocate(heap, sizeof(IpcChannel), &storage);
  if (allocated != HEAP_OK) {
    return allocated == HEAP_OUT_OF_MEMORY || allocated == HEAP_NO_VIRTUAL_SPACE ||
                   allocated == HEAP_GENERATION_LIMIT
               ? IPC_NO_MEMORY
               : IPC_CORRUPT;
  }
  KernelEvent* readable;
  SchedulerStatus created = scheduler_event_create(scheduler, &readable);
  if (created != SCHEDULER_OK) {
    if (heap_free(heap, storage) != HEAP_OK) {
      return IPC_CORRUPT;
    }
    return created == SCHEDULER_OUT_OF_MEMORY || created == SCHEDULER_NO_VIRTUAL_SPACE ||
                   created == SCHEDULER_LIMIT
               ? IPC_NO_MEMORY
               : IPC_CORRUPT;
  }
  IpcChannel* channel = storage;
  *channel = (IpcChannel){.heap = heap,
                          .scheduler = scheduler,
                          .readable = readable,
                          .sender = {.channel = channel, .direction = IPC_SEND, .open = true},
                          .receiver = {.channel = channel, .direction = IPC_RECEIVE, .open = true}};
  *out_sender = &channel->sender;
  *out_receiver = &channel->receiver;
  return IPC_OK;
}

IpcDirection ipc_endpoint_direction(const IpcEndpoint* endpoint) {
  return endpoint->direction;
}

IpcStatus ipc_send(IpcEndpoint* endpoint, uint64_t message) {
  return ipc_send_bytes(endpoint, &message, sizeof message);
}

IpcStatus ipc_send_bytes(IpcEndpoint* endpoint, const void* data, size_t bytes) {
  if (endpoint == NULL || !endpoint->open || endpoint->direction != IPC_SEND || data == NULL ||
      bytes == 0 || bytes > IPC_MAX_MESSAGE_BYTES) {
    return IPC_INVALID_ARGUMENT;
  }
  IpcChannel* channel = endpoint->channel;
  if (!channel->receiver.open) {
    return IPC_PEER_CLOSED;
  }
  if (channel->count == IPC_CHANNEL_CAPACITY) {
    return IPC_QUEUE_FULL;
  }
  unsigned int tail = (channel->first + channel->count) % IPC_CHANNEL_CAPACITY;
  IpcMessage* message = &channel->messages[tail];
  copy_disjoint_bytes(message->data, data, bytes);
  message->bytes = bytes;
  ++channel->count;
  if (channel->count == 1 &&
      scheduler_event_signal(channel->scheduler, channel->readable) != SCHEDULER_OK) {
    return IPC_CORRUPT;
  }
  return IPC_OK;
}

IpcStatus ipc_receive(IpcEndpoint* endpoint, uint64_t deadline, uint64_t* out) {
  if (out == NULL) {
    return IPC_INVALID_ARGUMENT;
  }
  return ipc_deliver(endpoint, deadline, deliver_scalar, out);
}

IpcStatus
ipc_deliver(IpcEndpoint* endpoint, uint64_t deadline, IpcDelivery delivery, void* context) {
  if (endpoint == NULL || !endpoint->open || endpoint->direction != IPC_RECEIVE ||
      delivery == NULL || deadline == SCHEDULER_NO_DEADLINE) {
    return IPC_INVALID_ARGUMENT;
  }
  IpcChannel* channel = endpoint->channel;
  while (channel->count == 0) {
    if (!channel->sender.open) {
      return IPC_PEER_CLOSED;
    }
    if (deadline == 0) {
      return IPC_TIMED_OUT;
    }
    SchedulerStatus waited = scheduler_wait_until(channel->scheduler, channel->readable, deadline);
    if (waited == SCHEDULER_TIMED_OUT) {
      return IPC_TIMED_OUT;
    }
    if (waited == SCHEDULER_INTERRUPTED) {
      return IPC_INTERRUPTED;
    }
    if (waited != SCHEDULER_OK) {
      return IPC_CORRUPT;
    }
    // A retained wakeup from an earlier enqueue may be stale. Recheck both
    // queue predicates against the original deadline.
  }
  const IpcMessage* message = &channel->messages[channel->first];
  if (!delivery(context, message->data, message->bytes)) {
    return IPC_DELIVERY_REJECTED;
  }
  channel->first = (channel->first + 1U) % IPC_CHANNEL_CAPACITY;
  --channel->count;
  return IPC_OK;
}

static bool deliver_scalar(void* context, const void* data, size_t bytes) {
  if (bytes != sizeof(uint64_t)) {
    return false;
  }
  copy_disjoint_bytes(context, data, bytes);
  return true;
}

IpcStatus ipc_endpoint_close(IpcEndpoint* endpoint) {
  if (endpoint == NULL || !endpoint->open) {
    return IPC_INVALID_ARGUMENT;
  }
  IpcChannel* channel = endpoint->channel;
  endpoint->open = false;
  if (!channel->receiver.open) {
    channel->count = 0;
  }
  if (!channel->sender.open && !channel->receiver.open) {
    return release_channel(channel);
  }
  if (endpoint->direction == IPC_SEND &&
      scheduler_event_signal(channel->scheduler, channel->readable) != SCHEDULER_OK) {
    return IPC_CORRUPT;
  }
  return IPC_OK;
}

static IpcStatus release_channel(IpcChannel* channel) {
  if (scheduler_event_destroy(channel->scheduler, channel->readable) != SCHEDULER_OK ||
      heap_free(channel->heap, channel) != HEAP_OK) {
    return IPC_CORRUPT;
  }
  return IPC_OK;
}

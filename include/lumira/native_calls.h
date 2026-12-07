// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

enum {
  LUMIRA_NATIVE_ABI_VERSION = 8,
  LUMIRA_NATIVE_MESSAGE_MAX = 256,
};

typedef enum LumiraNativeOperation {
  LUMIRA_NATIVE_QUERY_VERSION = 0,
  LUMIRA_NATIVE_QUERY_PROCESS = 1,
  LUMIRA_NATIVE_EXIT = 2,
  LUMIRA_NATIVE_OPEN_CURRENT_PROCESS = 3,
  LUMIRA_NATIVE_QUERY_PROCESS_HANDLE = 4,
  LUMIRA_NATIVE_DUPLICATE_READ_ONLY = 5,
  LUMIRA_NATIVE_CLOSE_HANDLE = 6,
  LUMIRA_NATIVE_CREATE_EVENT = 7,
  LUMIRA_NATIVE_SIGNAL_EVENT = 8,
  LUMIRA_NATIVE_WAIT_EVENT = 9,
  LUMIRA_NATIVE_QUERY_MONOTONIC_NS = 10,
  LUMIRA_NATIVE_SEND_MESSAGE = 11,
  LUMIRA_NATIVE_RECEIVE_MESSAGE = 12,
  LUMIRA_NATIVE_SEND_BUFFER = 13,
  LUMIRA_NATIVE_RECEIVE_BUFFER = 14,
  LUMIRA_NATIVE_CREATE_CHANNEL = 15,
  LUMIRA_NATIVE_TRANSFER_ENDPOINT = 16,
  LUMIRA_NATIVE_ACCEPT_ENDPOINT = 17,
  LUMIRA_NATIVE_OPEN_SERVICE = 18,
} LumiraNativeOperation;

typedef enum LumiraNativeStatus {
  LUMIRA_NATIVE_OK = 0,
  LUMIRA_NATIVE_NOT_IMPLEMENTED = 1,
  LUMIRA_NATIVE_INVALID_ARGUMENT = 2,
  LUMIRA_NATIVE_INVALID_HANDLE = 3,
  LUMIRA_NATIVE_ACCESS_DENIED = 4,
  LUMIRA_NATIVE_HANDLE_LIMIT = 5,
  LUMIRA_NATIVE_TYPE_MISMATCH = 6,
  LUMIRA_NATIVE_TIMED_OUT = 7,
  LUMIRA_NATIVE_NO_MEMORY = 8,
  LUMIRA_NATIVE_QUEUE_FULL = 9,
  LUMIRA_NATIVE_PEER_CLOSED = 10,
  LUMIRA_NATIVE_MESSAGE_SIZE = 11,
  LUMIRA_NATIVE_INVALID_BUFFER = 12,
  LUMIRA_NATIVE_TARGET_BUSY = 13,
  LUMIRA_NATIVE_TARGET_CLOSED = 14,
} LumiraNativeStatus;

// Linked into a freestanding native application. Queries without a handle and
// OpenCurrentProcess and CreateEvent require zero. Handle operations take the full 64-bit
// handle. Exit accepts a 64-bit code and never returns on success. On a
// returning error the value is zero. If supplied, out_value is user memory.
// OpenService takes a nonzero service ID and returns a fresh endpoint
// transfer permit for a service explicitly authorized at launch.
[[nodiscard]] uint64_t
lumira_native_call(uint64_t operation, uint64_t argument, uint64_t* out_value);

// Wait for an auto-reset event until a relative monotonic deadline. Zero
// polls. The duration in nanoseconds must fit a finite deadline.
[[nodiscard]] uint64_t lumira_native_wait_event(uint64_t handle, uint64_t timeout_ns);

// An endpoint transmits scalar messages. Send is nonblocking. Receive
// drains queued messages before reporting peer closure. Zero timeout polls.
// Supplying out_message stores the received value or zero on error in Ring 3.
[[nodiscard]] uint64_t lumira_native_send_message(uint64_t handle, uint64_t message);
[[nodiscard]] uint64_t
lumira_native_receive_message(uint64_t handle, uint64_t timeout_ns, uint64_t* out_message);

typedef struct LumiraNativeChannel {
  uint64_t sender;
  uint64_t receiver;
} LumiraNativeChannel;

// Creates two independently closeable handles in the calling process.
// The kernel writes the result in one validated copy. On failure it leaves
// the output untouched and takes back any handles created during the call.
[[nodiscard]] uint64_t lumira_native_create_channel(LumiraNativeChannel* out_channel);

// A launcher-provided permit identifies the only authorized recipient.
// Success retires the endpoint handle. The permit remains reusable.
[[nodiscard]] uint64_t lumira_native_transfer_endpoint(uint64_t permit, uint64_t endpoint);
// Zero polls. On success the current process obtains a fresh endpoint handle.
// A full table leaves the endpoint pending. The optional result is written
// in Ring 3, with zero on error.
[[nodiscard]] uint64_t lumira_native_accept_endpoint(uint64_t timeout_ns, uint64_t* out_handle);

// Microsoft x64 layout. address is a virtual address in the calling process.
// Send requires timeout_ns=0. Receive polls with zero or waits for a relative
// timeout. bytes is the length on send and the capacity on receive (1..MAX).
typedef struct LumiraNativeBuffer {
  uint64_t address;
  uint64_t bytes;
  uint64_t timeout_ns;
} LumiraNativeBuffer;

[[nodiscard]] uint64_t lumira_native_send_buffer(uint64_t handle, const LumiraNativeBuffer* buffer);
// Optional disjoint out_bytes is written by the user stub. It receives bytes
// delivered, the required size on MESSAGE_SIZE, or zero on other errors.
// An invalid or undersized destination leaves the head of the queue pending.
[[nodiscard]] uint64_t lumira_native_receive_buffer(uint64_t handle,
                                                    const LumiraNativeBuffer* buffer,
                                                    uint64_t* out_bytes);

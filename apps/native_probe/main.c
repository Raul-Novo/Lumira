// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/native_calls.h"
#include "protocol.h"

static const uint64_t k_salt = UINT64_C(0x7e18b2a6834d905f);
// Fixed-base link resolves this address in the writable data initializer.
static const uint64_t* volatile s_salt = &k_salt;
static volatile uint64_t s_initialized = UINT64_C(0x1020304050607080);
static volatile uint64_t s_workspace[1024];
enum {
  PROBE_PAGE_BYTES = 4096,
  PROBE_PAYLOAD_SPLIT = LUMIRA_NATIVE_MESSAGE_MAX / 2
};
static unsigned char s_payload[2 * PROBE_PAGE_BYTES];

static uint64_t check_image(uintptr_t argument);
static bool check_handles(uint64_t identity);
static bool check_events(void);
static bool check_event_capacity(void);
static uint64_t check_channel(uint64_t handle, uint64_t identity);
static uint64_t check_granted_event(uint64_t handle);
static unsigned char* crossing_payload(void);
static unsigned char payload_byte(size_t index);
static bool send_payload(uint64_t handle);
static bool receive_payload(uint64_t handle);
static bool create_channel_with_two_slots(LumiraNativeChannel* out);
static bool check_created_channel(void);
static uint64_t check_granted_handle(uint64_t handle);
static bool offer_endpoint(uint64_t permit);
static bool reject_closed_target(uint64_t permit);
static bool accept_endpoint(void);
static uint64_t check_service(uintptr_t argument, uint64_t identity);
static bool host_service(void);
static bool connect_service(void);

uint64_t native_probe_main(uintptr_t argument) {
  // The shared-object trials receive a full native handle as launch argument.
  if (argument < NATIVE_PROBE_ARGUMENT || argument > NATIVE_PROBE_SERVICE_CLOSED_ARGUMENT) {
    return check_granted_handle(argument);
  }
  const uint64_t image_error = check_image(argument);
  if (image_error != 0) {
    return image_error;
  }
  if (argument == NATIVE_PROBE_FAULT_ARGUMENT) {
    uint64_t handle;
    return lumira_native_call(LUMIRA_NATIVE_CREATE_EVENT, 0, &handle) == LUMIRA_NATIVE_OK &&
                   handle != 0
               ? NATIVE_PROBE_TOUCH_GUARD
               : 8;
  }
  if (argument == NATIVE_PROBE_LEGACY_ARGUMENT) {
    return NATIVE_PROBE_TOUCH_LEGACY;
  }
  uint64_t result = UINT64_MAX;
  if (lumira_native_call(LUMIRA_NATIVE_QUERY_VERSION, 0, &result) != LUMIRA_NATIVE_OK ||
      result != LUMIRA_NATIVE_ABI_VERSION ||
      native_probe_gate_state(LUMIRA_NATIVE_ABI_VERSION) != 1) {
    return 4;
  }
  if (lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS, UINT64_MAX, &result) !=
          LUMIRA_NATIVE_INVALID_ARGUMENT ||
      result != 0) {
    return 5;
  }
  result = UINT64_MAX;
  // The low 32 bits name Exit. Dispatch must examine the entire operand.
  if (lumira_native_call(UINT64_C(0x100000002), 0, &result) != LUMIRA_NATIVE_NOT_IMPLEMENTED ||
      result != 0) {
    return 6;
  }
  uint64_t identity;
  if (lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS, 0, &identity) != LUMIRA_NATIVE_OK ||
      identity == 0) {
    return 7;
  }
  switch (argument) {
    case NATIVE_PROBE_CHANNEL_CREATE_ARGUMENT:
      return check_created_channel() ? NATIVE_PROBE_CHANNEL_CREATED ^ identity : 22;
    case NATIVE_PROBE_RECEIVE_ENDPOINT_ARGUMENT:
      return accept_endpoint() ? NATIVE_PROBE_ENDPOINT_ACCEPTED ^ identity : 23;
    case NATIVE_PROBE_SERVICE_HOST_ARGUMENT:
    case NATIVE_PROBE_SERVICE_CLIENT_ARGUMENT:
    case NATIVE_PROBE_SERVICE_DENIED_ARGUMENT:
    case NATIVE_PROBE_SERVICE_CLOSED_ARGUMENT:
      return check_service(argument, identity);
    default:
      break;
  }
  if (!check_handles(identity)) {
    return 9;
  }
  if (!check_events() || (argument == NATIVE_PROBE_ARGUMENT && !check_event_capacity())) {
    return 10;
  }
  return NATIVE_PROBE_SUCCESS ^ (argument - NATIVE_PROBE_ARGUMENT) ^ identity;
}

static uint64_t check_image(uintptr_t argument) {
  if (s_initialized != UINT64_C(0x1020304050607080) || *s_salt != UINT64_C(0x7e18b2a6834d905f)) {
    return 1;
  }
  for (size_t i = 0; i < sizeof s_workspace / sizeof s_workspace[0]; ++i) {
    if (s_workspace[i] != 0) {
      return 2;
    }
    s_workspace[i] = argument ^ *s_salt ^ i;
  }
  for (size_t i = 0; i < sizeof s_workspace / sizeof s_workspace[0]; ++i) {
    if (s_workspace[i] != (argument ^ *s_salt ^ i)) {
      return 3;
    }
  }
  // A later process at the same virtual base must still see the file's value.
  s_initialized = argument;
  return 0;
}

static bool check_handles(uint64_t identity) {
  uint64_t handle;
  uint64_t read_only;
  uint64_t value;
  if (lumira_native_call(LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 1, &value) !=
          LUMIRA_NATIVE_INVALID_ARGUMENT ||
      value != 0 ||
      lumira_native_call(LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 0, &handle) != LUMIRA_NATIVE_OK ||
      handle == 0 || lumira_native_wait_event(handle, 0) != LUMIRA_NATIVE_TYPE_MISMATCH ||
      lumira_native_call(LUMIRA_NATIVE_DUPLICATE_READ_ONLY, handle, &read_only) !=
          LUMIRA_NATIVE_OK ||
      read_only == 0 || read_only == handle ||
      lumira_native_call(LUMIRA_NATIVE_DUPLICATE_READ_ONLY, read_only, &value) !=
          LUMIRA_NATIVE_ACCESS_DENIED ||
      value != 0 ||
      lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handle, NULL) != LUMIRA_NATIVE_OK) {
    return false;
  }
  uint64_t replacement;
  // Reuse the released slot. Its stale token still fails, and the other
  // reference to the process identity remains usable after the source closes.
  // Leave that read-only reference for automatic cleanup at process exit.
  return (lumira_native_call(LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 0, &replacement) ==
              LUMIRA_NATIVE_OK &&
          replacement != handle && replacement != read_only &&
          lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS_HANDLE, handle, &value) ==
              LUMIRA_NATIVE_INVALID_HANDLE &&
          value == 0 &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handle, NULL) ==
              LUMIRA_NATIVE_INVALID_HANDLE &&
          lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS_HANDLE, read_only, &value) ==
              LUMIRA_NATIVE_OK &&
          value == identity &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, replacement, NULL) == LUMIRA_NATIVE_OK) !=
         0;
}

static bool check_events(void) {
  const uint64_t duration = UINT64_C(20000000);
  uint64_t event;
  uint64_t waiter;
  if (lumira_native_call(LUMIRA_NATIVE_CREATE_EVENT, 0, &event) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS_HANDLE, event, NULL) !=
          LUMIRA_NATIVE_TYPE_MISMATCH ||
      lumira_native_call(LUMIRA_NATIVE_DUPLICATE_READ_ONLY, event, &waiter) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, waiter, NULL) != LUMIRA_NATIVE_ACCESS_DENIED ||
      lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, event, NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, event, NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_wait_event(waiter, 0) != LUMIRA_NATIVE_OK ||
      lumira_native_wait_event(waiter, 0) != LUMIRA_NATIVE_TIMED_OUT ||
      lumira_native_wait_event(waiter, UINT64_MAX) != LUMIRA_NATIVE_INVALID_ARGUMENT ||
      lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, event, NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, event, NULL) != LUMIRA_NATIVE_INVALID_HANDLE) {
    return false;
  }
  uint64_t before;
  uint64_t after;
  // The wait-only duplicate survives closing the source. Keep it open so
  // process teardown must release the final reference to the event.
  return (lumira_native_call(LUMIRA_NATIVE_QUERY_MONOTONIC_NS, 0, &before) == LUMIRA_NATIVE_OK &&
          native_probe_wait_state(waiter, duration) == 1 &&
          lumira_native_call(LUMIRA_NATIVE_QUERY_MONOTONIC_NS, 0, &after) == LUMIRA_NATIVE_OK &&
          after >= before && after - before >= duration) != 0;
}

static uint64_t check_granted_event(uint64_t handle) {
  uint64_t identity;
  if (lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS, 0, &identity) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_DUPLICATE_READ_ONLY, handle, NULL) !=
          LUMIRA_NATIVE_ACCESS_DENIED) {
    return 11;
  }
  uint64_t polling = lumira_native_wait_event(handle, 0);
  if (polling == LUMIRA_NATIVE_TYPE_MISMATCH) {
    return check_channel(handle, identity);
  }
  if (polling == LUMIRA_NATIVE_TIMED_OUT) {
    if (lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, handle, NULL) !=
            LUMIRA_NATIVE_ACCESS_DENIED ||
        lumira_native_wait_event(handle, UINT64_C(1000000000)) != LUMIRA_NATIVE_OK ||
        lumira_native_wait_event(handle, 0) != LUMIRA_NATIVE_TIMED_OUT) {
      return 12;
    }
    // Teardown owns the waiter's last reference.
    return NATIVE_PROBE_WAITED ^ identity;
  }
  if (polling != LUMIRA_NATIVE_ACCESS_DENIED ||
      lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, handle, NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handle, NULL) != LUMIRA_NATIVE_OK) {
    return 13;
  }
  return NATIVE_PROBE_SIGNALED ^ identity;
}

static unsigned char* crossing_payload(void) {
  size_t boundary = PROBE_PAGE_BYTES - ((uintptr_t)s_payload % PROBE_PAGE_BYTES);
  if (boundary < PROBE_PAYLOAD_SPLIT) {
    boundary += PROBE_PAGE_BYTES;
  }
  return &s_payload[boundary - PROBE_PAYLOAD_SPLIT];
}

static unsigned char payload_byte(size_t index) {
  return (unsigned char)((index * 73U) ^ (index >> 1U));
}

static bool send_payload(uint64_t handle) {
  LumiraNativeBuffer buffer = {UINT64_C(0xffff800000000000), LUMIRA_NATIVE_MESSAGE_MAX, 0};
  if (lumira_native_send_buffer(handle, NULL) != LUMIRA_NATIVE_INVALID_BUFFER ||
      lumira_native_send_buffer(handle, &buffer) != LUMIRA_NATIVE_INVALID_BUFFER) {
    return false;
  }
  unsigned char* payload = crossing_payload();
  for (size_t i = 0; i < LUMIRA_NATIVE_MESSAGE_MAX; ++i) {
    payload[i] = payload_byte(i);
  }
  buffer.address = (uintptr_t)payload;
  if (lumira_native_send_buffer(handle, &buffer) != LUMIRA_NATIVE_OK) {
    return false;
  }
  payload[1] = 0;
  return true;
}

static bool receive_payload(uint64_t handle) {
  uint64_t bytes = UINT64_MAX;
  uint64_t scalar = UINT64_MAX;
  LumiraNativeBuffer buffer = {(uintptr_t)s_salt, LUMIRA_NATIVE_MESSAGE_MAX, 0};
  if (lumira_native_receive_message(handle, 0, &scalar) != LUMIRA_NATIVE_MESSAGE_SIZE ||
      scalar != 0 ||
      lumira_native_receive_buffer(handle, &buffer, &bytes) != LUMIRA_NATIVE_INVALID_BUFFER ||
      bytes != 0 || *s_salt != k_salt) {
    return false;
  }
  unsigned char* payload = crossing_payload();
  buffer.address = (uintptr_t)payload;
  if (lumira_native_receive_buffer(handle, &buffer, &bytes) != LUMIRA_NATIVE_OK ||
      bytes != LUMIRA_NATIVE_MESSAGE_MAX) {
    return false;
  }
  for (size_t i = 0; i < bytes; ++i) {
    if (payload[i] != payload_byte(i)) {
      return false;
    }
  }
  return true;
}

static uint64_t check_channel(uint64_t handle, uint64_t identity) {
  static const uint64_t k_messages[] = {UINT64_MAX,
                                        UINT64_C(0x8000000000000000),
                                        UINT64_C(0x4c756d6972610102)};
  const uint64_t duration = UINT64_C(1000000000);
  uint64_t value = UINT64_MAX;
  uint64_t empty = lumira_native_receive_message(handle, 0, &value);
  if (value != 0) {
    return 14;
  }
  if (empty == LUMIRA_NATIVE_ACCESS_DENIED) {
    if (!send_payload(handle)) {
      return 20;
    }
    for (size_t i = 0; i < sizeof k_messages / sizeof k_messages[0]; ++i) {
      if (lumira_native_send_message(handle, k_messages[i]) != LUMIRA_NATIVE_OK) {
        return 15;
      }
    }
    return lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handle, NULL) == LUMIRA_NATIVE_OK
               ? NATIVE_PROBE_MESSAGES_SENT ^ identity
               : 16;
  }
  if (empty != LUMIRA_NATIVE_TIMED_OUT ||
      lumira_native_send_message(handle, 0) != LUMIRA_NATIVE_ACCESS_DENIED ||
      lumira_native_receive_message(handle, UINT64_MAX, &value) != LUMIRA_NATIVE_INVALID_ARGUMENT ||
      value != 0) {
    return 17;
  }
  unsigned char* payload = crossing_payload();
  *payload = 0xa5;
  const LumiraNativeBuffer short_buffer = {(uintptr_t)payload, 1, duration};
  uint64_t first = lumira_native_receive_buffer(handle, &short_buffer, &value);
  if (first == LUMIRA_NATIVE_PEER_CLOSED && value == 0) {
    return NATIVE_PROBE_CHANNEL_EOF ^ identity;
  }
  if (first != LUMIRA_NATIVE_MESSAGE_SIZE || value != LUMIRA_NATIVE_MESSAGE_MAX ||
      *payload != 0xa5 || !receive_payload(handle)) {
    return 21;
  }
  for (size_t i = 0; i < sizeof k_messages / sizeof k_messages[0]; ++i) {
    if (lumira_native_receive_message(handle, duration, &value) != LUMIRA_NATIVE_OK ||
        value != k_messages[i]) {
      return 18;
    }
  }
  if (lumira_native_receive_message(handle, duration, &value) != LUMIRA_NATIVE_PEER_CLOSED ||
      value != 0) {
    return 19;
  }
  return NATIVE_PROBE_MESSAGES_RECEIVED ^ identity;
}

static bool check_event_capacity(void) {
  // The retained identity and wait-only event already occupy two slots.
  enum {
    PROBE_FREE_HANDLES = 14
  };
  uint64_t handles[PROBE_FREE_HANDLES];
  for (size_t i = 0; i < PROBE_FREE_HANDLES; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_CREATE_EVENT, 0, &handles[i]) != LUMIRA_NATIVE_OK) {
      return false;
    }
  }
  uint64_t overflow = UINT64_MAX;
  if (lumira_native_call(LUMIRA_NATIVE_CREATE_EVENT, 0, &overflow) != LUMIRA_NATIVE_HANDLE_LIMIT ||
      overflow != 0) {
    return false;
  }
  for (size_t i = 0; i < PROBE_FREE_HANDLES; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handles[i], NULL) != LUMIRA_NATIVE_OK) {
      return false;
    }
  }
  return true;
}

static bool create_channel_with_two_slots(LumiraNativeChannel* out) {
  enum {
    TABLE_SLOTS = 16,
    TWO_SLOTS_FREE = TABLE_SLOTS - 2
  };
  uint64_t handles[TABLE_SLOTS];
  for (size_t i = 0; i < TABLE_SLOTS - 1; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 0, &handles[i]) !=
        LUMIRA_NATIVE_OK) {
      return false;
    }
  }
  const LumiraNativeChannel sentinel = {UINT64_MAX, UINT64_MAX - 1};
  *out = sentinel;
  if (lumira_native_create_channel(out) != LUMIRA_NATIVE_HANDLE_LIMIT ||
      out->sender != sentinel.sender || out->receiver != sentinel.receiver ||
      lumira_native_call(LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 0, &handles[TABLE_SLOTS - 1]) !=
          LUMIRA_NATIVE_OK) {
    return false;
  }
  for (size_t i = TWO_SLOTS_FREE; i < TABLE_SLOTS; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handles[i], NULL) != LUMIRA_NATIVE_OK) {
      return false;
    }
  }

  // Exactly two slots remain. Rejected copy-outs must give back both.
  if (lumira_native_create_channel(NULL) != LUMIRA_NATIVE_INVALID_BUFFER ||
      lumira_native_create_channel((LumiraNativeChannel*)(uintptr_t)s_salt) !=
          LUMIRA_NATIVE_INVALID_BUFFER ||
      lumira_native_create_channel(out) != LUMIRA_NATIVE_OK || out->sender == 0 ||
      out->receiver == 0 || out->sender == out->receiver) {
    return false;
  }
  for (size_t i = 0; i < TWO_SLOTS_FREE; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handles[i], NULL) != LUMIRA_NATIVE_OK) {
      return false;
    }
  }
  return true;
}

static bool check_created_channel(void) {
  LumiraNativeChannel channel;
  uint64_t value = UINT64_MAX;
  const uint64_t message = UINT64_C(0x9fe2123456789000);
  if (!create_channel_with_two_slots(&channel) ||
      lumira_native_receive_message(channel.receiver, 0, &value) != LUMIRA_NATIVE_TIMED_OUT ||
      value != 0 ||
      lumira_native_send_message(channel.receiver, 0) != LUMIRA_NATIVE_ACCESS_DENIED ||
      lumira_native_receive_message(channel.sender, 0, &value) != LUMIRA_NATIVE_ACCESS_DENIED ||
      lumira_native_call(LUMIRA_NATIVE_DUPLICATE_READ_ONLY, channel.receiver, NULL) !=
          LUMIRA_NATIVE_ACCESS_DENIED ||
      lumira_native_send_message(channel.sender, message) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, channel.sender, NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_send_message(channel.sender, 0) != LUMIRA_NATIVE_INVALID_HANDLE) {
    return false;
  }
  // Drain the queued value and leave the remaining handle for process teardown.
  return (lumira_native_receive_message(channel.receiver, 0, &value) == LUMIRA_NATIVE_OK &&
          value == message &&
          lumira_native_receive_message(channel.receiver, 0, &value) == LUMIRA_NATIVE_PEER_CLOSED &&
          value == 0) != 0;
}

static uint64_t check_granted_handle(uint64_t handle) {
  if ((handle & NATIVE_PROBE_SPIN_FLAG) != 0) {
    uint64_t ready = handle & ~NATIVE_PROBE_SPIN_FLAG;
    if (lumira_native_call(LUMIRA_NATIVE_SIGNAL_EVENT, ready, NULL) != LUMIRA_NATIVE_OK) {
      return 8;
    }
    // The timer is the only way back from this process to its supervisor.
    for (;;) {
    }
  }
  uint64_t probe = lumira_native_transfer_endpoint(handle, 0);
  if (probe != LUMIRA_NATIVE_TARGET_CLOSED && probe != LUMIRA_NATIVE_INVALID_HANDLE) {
    return check_granted_event(handle);
  }
  uint64_t identity;
  if (lumira_native_call(LUMIRA_NATIVE_QUERY_PROCESS, 0, &identity) != LUMIRA_NATIVE_OK ||
      lumira_native_accept_endpoint(0, NULL) != LUMIRA_NATIVE_ACCESS_DENIED) {
    return 24;
  }
  if (probe == LUMIRA_NATIVE_TARGET_CLOSED) {
    return reject_closed_target(handle) ? NATIVE_PROBE_ENDPOINT_REFUSED ^ identity : 25;
  }
  return offer_endpoint(handle) ? NATIVE_PROBE_ENDPOINT_OFFERED ^ identity : 26;
}

static bool offer_endpoint(uint64_t permit) {
  LumiraNativeChannel channel;
  return (lumira_native_create_channel(&channel) == LUMIRA_NATIVE_OK &&
          lumira_native_call(LUMIRA_NATIVE_DUPLICATE_READ_ONLY, permit, NULL) ==
              LUMIRA_NATIVE_ACCESS_DENIED &&
          lumira_native_transfer_endpoint(channel.sender, channel.receiver) ==
              LUMIRA_NATIVE_TYPE_MISMATCH &&
          lumira_native_transfer_endpoint(permit, permit) == LUMIRA_NATIVE_TYPE_MISMATCH &&
          lumira_native_send_message(channel.sender, NATIVE_PROBE_ENDPOINT_MESSAGE) ==
              LUMIRA_NATIVE_OK &&
          lumira_native_transfer_endpoint(permit, channel.receiver) == LUMIRA_NATIVE_OK &&
          lumira_native_receive_message(channel.receiver, 0, NULL) ==
              LUMIRA_NATIVE_INVALID_HANDLE &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, channel.sender, NULL) ==
              LUMIRA_NATIVE_OK) != 0;
}

static bool reject_closed_target(uint64_t permit) {
  LumiraNativeChannel channel;
  uint64_t read = 0;
  return (lumira_native_create_channel(&channel) == LUMIRA_NATIVE_OK &&
          lumira_native_transfer_endpoint(permit, channel.receiver) ==
              LUMIRA_NATIVE_TARGET_CLOSED &&
          lumira_native_send_message(channel.sender, NATIVE_PROBE_ENDPOINT_MESSAGE) ==
              LUMIRA_NATIVE_OK &&
          lumira_native_receive_message(channel.receiver, 0, &read) == LUMIRA_NATIVE_OK &&
          read == NATIVE_PROBE_ENDPOINT_MESSAGE &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, channel.sender, NULL) ==
              LUMIRA_NATIVE_OK &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, channel.receiver, NULL) ==
              LUMIRA_NATIVE_OK) != 0;
}

static bool accept_endpoint(void) {
  enum {
    TABLE_SLOTS = 16
  };
  const uint64_t duration = UINT64_C(1000000000);
  uint64_t handles[TABLE_SLOTS];
  for (size_t i = 0; i < TABLE_SLOTS; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 0, &handles[i]) !=
        LUMIRA_NATIVE_OK) {
      return false;
    }
  }
  uint64_t endpoint = UINT64_MAX;
  if (lumira_native_accept_endpoint(0, &endpoint) != LUMIRA_NATIVE_TIMED_OUT || endpoint != 0 ||
      lumira_native_accept_endpoint(duration, &endpoint) != LUMIRA_NATIVE_HANDLE_LIMIT ||
      endpoint != 0 ||
      lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handles[0], NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_accept_endpoint(0, &endpoint) != LUMIRA_NATIVE_OK || endpoint == 0) {
    return false;
  }
  for (size_t i = 1; i < TABLE_SLOTS; ++i) {
    if (lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handles[i], NULL) != LUMIRA_NATIVE_OK) {
      return false;
    }
  }
  uint64_t value = UINT64_MAX;
  return (lumira_native_accept_endpoint(0, &value) == LUMIRA_NATIVE_TIMED_OUT && value == 0 &&
          lumira_native_send_message(endpoint, 0) == LUMIRA_NATIVE_ACCESS_DENIED &&
          lumira_native_receive_message(endpoint, duration, &value) == LUMIRA_NATIVE_OK &&
          value == NATIVE_PROBE_ENDPOINT_MESSAGE &&
          lumira_native_receive_message(endpoint, duration, &value) == LUMIRA_NATIVE_PEER_CLOSED) !=
         0;
}

static uint64_t check_service(uintptr_t argument, uint64_t identity) {
  if (argument == NATIVE_PROBE_SERVICE_HOST_ARGUMENT) {
    return host_service() ? NATIVE_PROBE_SERVICE_HOSTED ^ identity : 27;
  }
  if (argument == NATIVE_PROBE_SERVICE_CLIENT_ARGUMENT) {
    return connect_service() ? NATIVE_PROBE_SERVICE_CONNECTED ^ identity : 28;
  }
  uint64_t permit = UINT64_MAX;
  bool closed = argument == NATIVE_PROBE_SERVICE_CLOSED_ARGUMENT;
  LumiraNativeStatus expected = closed ? LUMIRA_NATIVE_TARGET_CLOSED : LUMIRA_NATIVE_ACCESS_DENIED;
  if (lumira_native_call(LUMIRA_NATIVE_OPEN_SERVICE, NATIVE_PROBE_SERVICE_ID, &permit) !=
          (uint64_t)expected ||
      permit != 0) {
    return 29;
  }
  return (closed ? NATIVE_PROBE_SERVICE_CLOSED : NATIVE_PROBE_SERVICE_DENIED) ^ identity;
}

static bool host_service(void) {
  uint64_t reply;
  return (lumira_native_accept_endpoint(UINT64_C(1000000000), &reply) == LUMIRA_NATIVE_OK &&
          lumira_native_send_message(reply, NATIVE_PROBE_SERVICE_ID) == LUMIRA_NATIVE_OK &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, reply, NULL) == LUMIRA_NATIVE_OK) != 0;
}

static bool connect_service(void) {
  uint64_t original;
  uint64_t permit;
  LumiraNativeChannel reply;
  uint64_t revision;
  if (lumira_native_call(LUMIRA_NATIVE_OPEN_SERVICE, NATIVE_PROBE_SERVICE_ID, &original) !=
          LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, original, NULL) != LUMIRA_NATIVE_OK ||
      lumira_native_call(LUMIRA_NATIVE_OPEN_SERVICE, NATIVE_PROBE_SERVICE_ID, &permit) !=
          LUMIRA_NATIVE_OK ||
      original == permit || lumira_native_create_channel(&reply) != LUMIRA_NATIVE_OK ||
      lumira_native_transfer_endpoint(permit, reply.sender) != LUMIRA_NATIVE_OK ||
      lumira_native_receive_message(reply.receiver, UINT64_C(1000000000), &revision) !=
          LUMIRA_NATIVE_OK ||
      revision != NATIVE_PROBE_SERVICE_ID) {
    return false;
  }
  return (lumira_native_receive_message(reply.receiver, UINT64_C(1000000000), &revision) ==
              LUMIRA_NATIVE_PEER_CLOSED &&
          lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, reply.receiver, NULL) ==
              LUMIRA_NATIVE_OK) != 0;
}

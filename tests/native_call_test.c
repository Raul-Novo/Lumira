// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../kernel/executive/native_call.h"
#include "../kernel/executive/object_table.h"
#include "lumira/ipc.h"
#include "lumira/native_calls.h"
#include "lumira/scheduler.h"
#include "lumira/user_service.h"

enum {
  TEST_CAPACITY = 16,
};

struct KernelEvent {
  bool released;
};

struct IpcEndpoint {
  unsigned int releases;
};

static void release_event(void* context, KernelEvent* event);
static void release_endpoint(IpcEndpoint* endpoint);
static bool test_dispatch(ObjectTable* table);
static bool test_events(ObjectTable* table, const size_t* releases);
static bool test_handles(ObjectTable* table, ObjectTable* other);
static bool test_grants(ObjectTable* waiter, ObjectTable* signaler, const size_t* releases);
static bool test_capacity(ObjectTable* table);
static bool test_channel_pair(ObjectTable* table, ObjectTable* other);
static bool check_channel_rights(ObjectTable* table,
                                 ObjectTable* other,
                                 ObjectChannelHandles handles,
                                 IpcEndpoint* sender,
                                 IpcEndpoint* receiver);

int main(void) {
  const size_t bytes = object_table_size();
  void* storage = malloc(bytes);
  void* other_storage = malloc(bytes);
  size_t releases = 0;
  ObjectDisposal disposal = {.event = release_event,
                             .event_context = &releases,
                             .endpoint = release_endpoint};
  ObjectTable* table = object_table_initialize(storage, bytes, UINT64_MAX, disposal);
  ObjectTable* other = object_table_initialize(other_storage, bytes, UINT64_MAX, disposal);
  bool passed =
      (table != NULL && other != NULL &&
       object_table_initialize(storage, bytes - 1, 1, disposal) == NULL &&
       object_table_initialize(storage, bytes, 0, disposal) == NULL && test_dispatch(table) &&
       test_handles(table, other) && test_capacity(table) && test_channel_pair(table, other) &&
       test_events(table, &releases) && test_grants(table, other, &releases)) != 0;
  free(other_storage);
  free(storage);
  puts(passed ? "Native ABI dispatch: PASS (scalar calls, handles, channel pairs and event grants)"
              : "Native ABI dispatch: FAIL");
  return passed ? 0 : 1;
}

static bool test_dispatch(ObjectTable* table) {
  NativeProcessService service = {.objects = table};
  static const struct {
    bool has_context;
    uint64_t operation;
    uint64_t argument;
    UserServiceReply expected;
  } k_cases[] = {
      {true,
       LUMIRA_NATIVE_QUERY_VERSION,
       0,
       {LUMIRA_NATIVE_OK, LUMIRA_NATIVE_ABI_VERSION, USER_SERVICE_RETURN}},
      {true, LUMIRA_NATIVE_QUERY_PROCESS, 0, {LUMIRA_NATIVE_OK, UINT64_MAX, USER_SERVICE_RETURN}},
      {true, LUMIRA_NATIVE_QUERY_VERSION, 1, {.status = LUMIRA_NATIVE_INVALID_ARGUMENT}},
      {true, LUMIRA_NATIVE_QUERY_PROCESS, UINT64_MAX, {.status = LUMIRA_NATIVE_INVALID_ARGUMENT}},
      {true, LUMIRA_NATIVE_OPEN_CURRENT_PROCESS, 1, {.status = LUMIRA_NATIVE_INVALID_ARGUMENT}},
      {true, LUMIRA_NATIVE_QUERY_PROCESS_HANDLE, 0, {.status = LUMIRA_NATIVE_INVALID_HANDLE}},
      {true, LUMIRA_NATIVE_EXIT, 0, {LUMIRA_NATIVE_OK, 0, USER_SERVICE_EXIT}},
      {true, LUMIRA_NATIVE_EXIT, UINT64_MAX, {LUMIRA_NATIVE_OK, UINT64_MAX, USER_SERVICE_EXIT}},
      {true, UINT64_C(0x100000002), 0, {.status = LUMIRA_NATIVE_NOT_IMPLEMENTED}},
      {true, UINT64_MAX, 5, {.status = LUMIRA_NATIVE_NOT_IMPLEMENTED}},
      {false, LUMIRA_NATIVE_EXIT, UINT64_MAX, {.status = LUMIRA_NATIVE_INVALID_ARGUMENT}},
      {true, LUMIRA_NATIVE_CREATE_EVENT, 5, {.status = LUMIRA_NATIVE_INVALID_ARGUMENT}},
      {true, LUMIRA_NATIVE_CREATE_EVENT, 0, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_SIGNAL_EVENT, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_WAIT_EVENT, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_CLOSE_HANDLE, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_QUERY_MONOTONIC_NS, 0, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_SEND_MESSAGE, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_RECEIVE_MESSAGE, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_SEND_BUFFER, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_RECEIVE_BUFFER, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_CREATE_CHANNEL, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_TRANSFER_ENDPOINT, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_ACCEPT_ENDPOINT, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_OPEN_SERVICE, 5, {.action = USER_SERVICE_DEFER}},
      {true, LUMIRA_NATIVE_OPEN_SERVICE, 0, {.status = LUMIRA_NATIVE_INVALID_ARGUMENT}},
  };
  for (size_t i = 0; i < sizeof k_cases / sizeof k_cases[0]; ++i) {
    UserServiceRequest request = {k_cases[i].operation, k_cases[i].argument, 0};
    UserServiceReply actual =
        native_call_dispatch(k_cases[i].has_context ? &service : NULL, &request);
    if (actual.status != k_cases[i].expected.status || actual.value != k_cases[i].expected.value ||
        actual.action != k_cases[i].expected.action) {
      fprintf_s(stderr, "Native ABI dispatch failed in case %zu\n", i);
      return false;
    }
  }
  const UserServiceRequest reserved = {LUMIRA_NATIVE_CREATE_CHANNEL, 5, 1};
  UserServiceReply refused = native_call_dispatch(&service, &reserved);
  const UserServiceRequest service_reserved = {LUMIRA_NATIVE_OPEN_SERVICE, 5, 1};
  UserServiceReply service_refused = native_call_dispatch(&service, &service_reserved);
  return (refused.status == LUMIRA_NATIVE_INVALID_ARGUMENT && refused.value == 0 &&
          refused.action == USER_SERVICE_RETURN &&
          service_refused.status == LUMIRA_NATIVE_INVALID_ARGUMENT && service_refused.value == 0 &&
          service_refused.action == USER_SERVICE_RETURN) != 0;
}

static bool test_handles(ObjectTable* table, ObjectTable* other) {
  ObjectHandle handle;
  ObjectHandle read_only;
  ObjectHandle foreign;
  uint64_t value = 0;
  if (!object_table_empty(table) || !object_table_empty(other) ||
      object_table_open_self(table, &handle) != OBJECT_OK ||
      object_table_open_self(other, &foreign) != OBJECT_OK || handle == foreign ||
      object_table_query(other, handle, &value) != OBJECT_INVALID_HANDLE || value != 0 ||
      object_table_close(other, handle) != OBJECT_INVALID_HANDLE ||
      object_table_duplicate_read_only(table, foreign, &value) != OBJECT_INVALID_HANDLE ||
      value != 0 || object_table_duplicate_read_only(table, handle, &read_only) != OBJECT_OK ||
      read_only == handle || read_only == foreign) {
    fputs("Handle scope or duplicate failed\n", stderr);
    return false;
  }
  if (object_table_duplicate_read_only(table, read_only, &value) != OBJECT_ACCESS_DENIED ||
      value != 0 || object_table_close(table, handle) != OBJECT_OK || object_table_empty(table) ||
      object_table_query(table, read_only, &value) != OBJECT_OK || value != UINT64_MAX ||
      object_table_drain(table) != 1 || !object_table_empty(table) ||
      object_table_query(table, read_only, &value) != OBJECT_INVALID_HANDLE ||
      object_table_query(other, foreign, &value) != OBJECT_OK || object_table_drain(other) != 1 ||
      !object_table_empty(other)) {
    fputs("Handle rights, lifetime or cleanup failed\n", stderr);
    return false;
  }
  return true;
}

static bool test_capacity(ObjectTable* table) {
  ObjectHandle handles[TEST_CAPACITY];
  for (size_t i = 0; i < TEST_CAPACITY; ++i) {
    if (object_table_open_self(table, &handles[i]) != OBJECT_OK ||
        (i != 0 && handles[i] <= handles[i - 1])) {
      return false;
    }
  }
  NativeProcessService service = {.objects = table};
  const UserServiceRequest request = {.operation = LUMIRA_NATIVE_OPEN_CURRENT_PROCESS};
  UserServiceReply full = native_call_dispatch(&service, &request);
  KernelEvent event = {.released = false};
  ObjectHandle replacement = 0;
  if (full.status != LUMIRA_NATIVE_HANDLE_LIMIT || full.value != 0 ||
      full.action != USER_SERVICE_RETURN ||
      object_table_duplicate_read_only(table, handles[0], &replacement) != OBJECT_LIMIT ||
      replacement != 0 || object_table_attach_event(table, &event, &replacement) != OBJECT_LIMIT ||
      replacement != 0 || event.released || object_table_close(table, handles[0]) != OBJECT_OK ||
      object_table_open_self(table, &replacement) != OBJECT_OK ||
      replacement <= handles[TEST_CAPACITY - 1] ||
      object_table_close(table, handles[0]) != OBJECT_INVALID_HANDLE ||
      object_table_drain(table) != TEST_CAPACITY || object_table_drain(table) != 0 ||
      !object_table_empty(table)) {
    fputs("Handle table capacity or slot reuse failed\n", stderr);
    return false;
  }
  return true;
}

static bool test_channel_pair(ObjectTable* table, ObjectTable* other) {
  ObjectHandle occupied[TEST_CAPACITY - 1];
  for (size_t i = 0; i < TEST_CAPACITY - 1; ++i) {
    if (object_table_open_self(table, &occupied[i]) != OBJECT_OK) {
      return false;
    }
  }
  IpcEndpoint sender = {0};
  IpcEndpoint receiver = {0};
  ObjectChannelHandles handles = {UINT64_MAX, UINT64_MAX - 1};
  if (object_table_attach_channel(table, &sender, &sender, &handles) != OBJECT_INVALID_ARGUMENT ||
      object_table_attach_channel(table, &sender, &receiver, &handles) != OBJECT_LIMIT ||
      handles.sender != UINT64_MAX || handles.receiver != UINT64_MAX - 1 || sender.releases != 0 ||
      receiver.releases != 0 || object_table_close(table, occupied[0]) != OBJECT_OK ||
      object_table_attach_channel(table, &sender, &receiver, &handles) != OBJECT_OK ||
      !check_channel_rights(table, other, handles, &sender, &receiver)) {
    fputs("Channel handle publication or isolation failed\n", stderr);
    return false;
  }
  return (object_table_close(table, handles.sender) == OBJECT_OK && sender.releases == 1 &&
          receiver.releases == 0 && object_table_drain(table) == TEST_CAPACITY - 1 &&
          sender.releases == 1 && receiver.releases == 1 && object_table_empty(table)) != 0;
}

static bool check_channel_rights(ObjectTable* table,
                                 ObjectTable* other,
                                 ObjectChannelHandles handles,
                                 IpcEndpoint* sender,
                                 IpcEndpoint* receiver) {
  IpcEndpoint* endpoint = NULL;
  ObjectHandle duplicate = 0;
  return (handles.sender != 0 && handles.receiver != 0 && handles.sender != handles.receiver &&
          object_table_lookup_endpoint(other, handles.receiver, IPC_RECEIVE, &endpoint) ==
              OBJECT_INVALID_HANDLE &&
          endpoint == NULL &&
          object_table_lookup_endpoint(table, handles.sender, IPC_SEND, &endpoint) == OBJECT_OK &&
          endpoint == sender &&
          object_table_lookup_endpoint(table, handles.receiver, IPC_SEND, &endpoint) ==
              OBJECT_ACCESS_DENIED &&
          endpoint == sender &&
          object_table_lookup_endpoint(table, handles.receiver, IPC_RECEIVE, &endpoint) ==
              OBJECT_OK &&
          endpoint == receiver &&
          object_table_duplicate_read_only(table, handles.receiver, &duplicate) ==
              OBJECT_ACCESS_DENIED &&
          duplicate == 0) != 0;
}

static void release_endpoint(IpcEndpoint* endpoint) {
  ++endpoint->releases;
}

static void release_event(void* context, KernelEvent* event) {
  size_t* releases = context;
  event->released = true;
  ++*releases;
}

static bool test_events(ObjectTable* table, const size_t* releases) {
  KernelEvent event = {.released = false};
  KernelEvent other = {.released = false};
  KernelEvent* borrowed = NULL;
  ObjectHandle handle;
  ObjectHandle clone;
  ObjectHandle separate;
  uint64_t identity = 0;
  if (object_table_attach_event(table, &event, &handle) != OBJECT_OK ||
      object_table_attach_event(table, &other, &separate) != OBJECT_OK ||
      object_table_query(table, handle, &identity) != OBJECT_TYPE_MISMATCH || identity != 0 ||
      object_table_duplicate_read_only(table, handle, &clone) != OBJECT_OK ||
      object_table_lookup_event(table, clone, OBJECT_EVENT_SIGNAL, &borrowed) !=
          OBJECT_ACCESS_DENIED ||
      borrowed != NULL ||
      object_table_lookup_event(table, handle, OBJECT_EVENT_SIGNAL, &borrowed) != OBJECT_OK ||
      borrowed != &event || object_table_close(table, handle) != OBJECT_OK || *releases != 0 ||
      object_table_lookup_event(table, clone, OBJECT_EVENT_WAIT, &borrowed) != OBJECT_OK ||
      borrowed != &event || object_table_close(table, clone) != OBJECT_OK || !event.released ||
      other.released || *releases != 1 || object_table_drain(table) != 1 || !other.released ||
      *releases != 2 || !object_table_empty(table)) {
    fputs("Event type, access or last-reference cleanup failed\n", stderr);
    return false;
  }
  return true;
}

static bool test_grants(ObjectTable* waiter, ObjectTable* signaler, const size_t* releases) {
  KernelEvent event = {.released = false};
  ObjectHandle wait_handle;
  ObjectHandle signal_handle;
  ObjectHandle refused = UINT64_MAX;
  KernelEvent* borrowed = NULL;
  const size_t before = *releases;
  if (object_table_grant_event(waiter, &event, OBJECT_EVENT_WAIT, &wait_handle) != OBJECT_OK ||
      object_table_grant_event(signaler, &event, OBJECT_EVENT_SIGNAL, &signal_handle) !=
          OBJECT_OK ||
      wait_handle == signal_handle ||
      object_table_lookup_event(waiter, signal_handle, OBJECT_EVENT_WAIT, &borrowed) !=
          OBJECT_INVALID_HANDLE ||
      object_table_lookup_event(waiter, wait_handle, OBJECT_EVENT_SIGNAL, &borrowed) !=
          OBJECT_ACCESS_DENIED ||
      object_table_lookup_event(signaler, signal_handle, OBJECT_EVENT_WAIT, &borrowed) !=
          OBJECT_ACCESS_DENIED ||
      borrowed != NULL ||
      object_table_duplicate_read_only(waiter, wait_handle, &refused) != OBJECT_ACCESS_DENIED ||
      object_table_duplicate_read_only(signaler, signal_handle, &refused) != OBJECT_ACCESS_DENIED ||
      refused != UINT64_MAX) {
    fputs("Granted handles did not enforce scope or rights\n", stderr);
    return false;
  }
  return (object_table_lookup_event(signaler, signal_handle, OBJECT_EVENT_SIGNAL, &borrowed) ==
              OBJECT_OK &&
          borrowed == &event && object_table_close(signaler, signal_handle) == OBJECT_OK &&
          *releases == before + 1 &&
          object_table_lookup_event(waiter, wait_handle, OBJECT_EVENT_WAIT, &borrowed) ==
              OBJECT_OK &&
          borrowed == &event && object_table_drain(waiter) == 1 && *releases == before + 2 &&
          object_table_empty(waiter) && object_table_empty(signaler)) != 0;
}

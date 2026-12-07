// SPDX-License-Identifier: MIT
#include "native_call.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/native_calls.h"
#include "lumira/user_service.h"
#include "object_table.h"

static UserServiceReply handle_call(ObjectTable* table, uint64_t operation, uint64_t argument);

UserServiceReply native_call_dispatch(void* context, const UserServiceRequest* request) {
  const NativeProcessService* service = context;
  if (service == NULL) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  uint64_t operation = request->operation;
  uint64_t argument = request->argument;
  if (argument != 0 &&
      (operation == LUMIRA_NATIVE_QUERY_VERSION || operation == LUMIRA_NATIVE_QUERY_PROCESS ||
       operation == LUMIRA_NATIVE_OPEN_CURRENT_PROCESS || operation == LUMIRA_NATIVE_CREATE_EVENT ||
       operation == LUMIRA_NATIVE_QUERY_MONOTONIC_NS)) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  if (operation == LUMIRA_NATIVE_OPEN_SERVICE && argument == 0) {
    return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
  }
  switch (operation) {
    case LUMIRA_NATIVE_QUERY_VERSION:
    case LUMIRA_NATIVE_QUERY_PROCESS:
      return (UserServiceReply){.status = LUMIRA_NATIVE_OK,
                                .value = operation == LUMIRA_NATIVE_QUERY_VERSION
                                             ? LUMIRA_NATIVE_ABI_VERSION
                                             : object_table_identity(service->objects)};
    case LUMIRA_NATIVE_EXIT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_OK,
                                .value = argument,
                                .action = USER_SERVICE_EXIT};
    case LUMIRA_NATIVE_CREATE_CHANNEL:
    case LUMIRA_NATIVE_ACCEPT_ENDPOINT:
    case LUMIRA_NATIVE_OPEN_SERVICE:
      return request->extra == 0 ? (UserServiceReply){.action = USER_SERVICE_DEFER}
                                 : (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
    case LUMIRA_NATIVE_CLOSE_HANDLE:
    case LUMIRA_NATIVE_CREATE_EVENT:
    case LUMIRA_NATIVE_SIGNAL_EVENT:
    case LUMIRA_NATIVE_WAIT_EVENT:
    case LUMIRA_NATIVE_QUERY_MONOTONIC_NS:
    case LUMIRA_NATIVE_SEND_MESSAGE:
    case LUMIRA_NATIVE_RECEIVE_MESSAGE:
    case LUMIRA_NATIVE_SEND_BUFFER:
    case LUMIRA_NATIVE_RECEIVE_BUFFER:
    case LUMIRA_NATIVE_TRANSFER_ENDPOINT:
      return (UserServiceReply){.action = USER_SERVICE_DEFER};
    default:
      return handle_call(service->objects, operation, argument);
  }
}

static UserServiceReply handle_call(ObjectTable* table, uint64_t operation, uint64_t argument) {
  uint64_t value = 0;
  ObjectStatus status;
  switch (operation) {
    case LUMIRA_NATIVE_OPEN_CURRENT_PROCESS:
      status = object_table_open_self(table, &value);
      break;
    case LUMIRA_NATIVE_QUERY_PROCESS_HANDLE:
      status = object_table_query(table, argument, &value);
      break;
    case LUMIRA_NATIVE_DUPLICATE_READ_ONLY:
      status = object_table_duplicate_read_only(table, argument, &value);
      break;
    default:
      return (UserServiceReply){.status = LUMIRA_NATIVE_NOT_IMPLEMENTED};
  }
  return native_object_reply(status, value);
}

UserServiceReply native_object_reply(ObjectStatus status, uint64_t value) {
  switch (status) {
    case OBJECT_OK:
      return (UserServiceReply){.status = LUMIRA_NATIVE_OK, .value = value};
    case OBJECT_INVALID_HANDLE:
      return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_HANDLE};
    case OBJECT_ACCESS_DENIED:
      return (UserServiceReply){.status = LUMIRA_NATIVE_ACCESS_DENIED};
    case OBJECT_LIMIT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_HANDLE_LIMIT};
    case OBJECT_TYPE_MISMATCH:
      return (UserServiceReply){.status = LUMIRA_NATIVE_TYPE_MISMATCH};
    case OBJECT_INVALID_ARGUMENT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
    case OBJECT_TARGET_BUSY:
      return (UserServiceReply){.status = LUMIRA_NATIVE_TARGET_BUSY};
    case OBJECT_TARGET_CLOSED:
      return (UserServiceReply){.status = LUMIRA_NATIVE_TARGET_CLOSED};
    case OBJECT_TIMED_OUT:
      return (UserServiceReply){.status = LUMIRA_NATIVE_TIMED_OUT};
    case OBJECT_INTERRUPTED:
      return (UserServiceReply){.action = USER_SERVICE_INTERRUPTED};
  }
  return (UserServiceReply){.status = LUMIRA_NATIVE_INVALID_ARGUMENT};
}

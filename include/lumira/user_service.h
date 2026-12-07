// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

typedef enum UserServiceAction {
  USER_SERVICE_RETURN,
  USER_SERVICE_EXIT,
  USER_SERVICE_DEFER,
  USER_SERVICE_INTERRUPTED,  // Deferred work unwound after native cancellation.
} UserServiceAction;

typedef struct UserServiceRequest {
  uint64_t operation;
  uint64_t argument;
  uint64_t extra;
} UserServiceRequest;

typedef struct UserServiceReply {
  uint64_t status;
  uint64_t value;
  UserServiceAction action;
} UserServiceReply;

// The gate borrows a kernel context and copies scalar operands. Its handler
// must return promptly with IRQs masked. A deferred handler runs after the
// private root and transition lease are released and must return a result.
typedef UserServiceReply (*UserServiceHandler)(void* context, const UserServiceRequest* request);

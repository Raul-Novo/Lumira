// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/user_service.h"

enum {
  X64_USER_PROBE_VECTOR = 0x7f,
  X64_NATIVE_CALL_VECTOR = 0x80,
  X64_USER_KERNEL_STACK_BYTES = 16384,
};

typedef struct X64UserSaved X64UserSaved;

typedef struct X64UserServiceJob {
  UserServiceRequest request;
  UserServiceReply reply;
  bool pending;
} X64UserServiceJob;

typedef struct X64UserCall {
  uintptr_t entry;
  uintptr_t stack_top;
  uintptr_t argument;
  uintptr_t kernel_base;
  uintptr_t kernel_top;
  UserServiceHandler service;
  void* service_context;
  X64UserServiceJob* job;
} X64UserCall;

typedef struct X64UserExit {
  uint64_t instruction;
  uint64_t stack;
  uint64_t flags;
  uint64_t vector;
  uint64_t error;
  uint64_t address;
  uint64_t code;  // Exit value, zero for a hardware fault.
  bool completed;
} X64UserExit;

// BSP boot test only. IF and DF stay clear in kernel mode. The caller supplies
// a valid user entry and aligned stack, and a separate RW/NX kernel stack of
// at least 16 KiB. This probe executes bounded diagnostic code with IF=0 and
// finishes on a hardware exception or INT 7Fh. Output is unchanged on refusal.
[[nodiscard]] bool x64_run_user_probe(const X64UserCall* call, X64UserExit* out_exit);

// With interruptible=true, the APIC or a native call may suspend a slice. An initially
// null saved context is consumed and replaced only on suspension. Keep the
// same entry, user root and exclusive RSP0 storage across all slices.
// A registered service replaces the legacy completion gate during the slice.
[[nodiscard]] bool x64_run_user_slice(const X64UserCall* call,
                                      bool interruptible,
                                      X64UserSaved** suspended,
                                      X64UserExit* out_exit);

// Position-independent payload; copy exactly the bytes between these labels.
extern const unsigned char k_x64_user_probe_start[];
extern const unsigned char k_x64_user_probe_end[];
extern const unsigned char k_x64_user_signal[];
extern const unsigned char k_x64_user_signal_resume[];
extern const unsigned char k_x64_user_read[];
extern const unsigned char k_x64_user_write[];
extern const unsigned char k_x64_user_execute[];
extern const unsigned char k_x64_user_io[];
extern const unsigned char k_x64_user_worker[];
extern const unsigned char k_x64_user_worker_exit[];

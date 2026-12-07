// SPDX-License-Identifier: MIT
#include "lumira/context.h"

#include <stddef.h>
#include <stdint.h>

#include "cpu_internal.h"

enum {
  CONTEXT_STACK_ALIGNMENT = 16,
  CONTEXT_MINIMUM_STACK = 4096,
};

typedef struct LegacyState {
  uint16_t control;
  uint16_t status;
  uint8_t tags;
  uint8_t reserved;
  uint16_t opcode;
  uint64_t instruction;
  uint64_t data;
  uint32_t mxcsr;
  uint32_t mxcsr_mask;
  unsigned char registers[480];
} LegacyState;

// Mirrors the suspended RSP in context_switch.asm. Keep this private to x64.
struct CpuContext {
  LegacyState legacy;
  uint64_t alignment;
  uint64_t r15;
  uint64_t r14;
  uint64_t r13;
  uint64_t r12;
  uint64_t rdi;
  uint64_t rsi;
  uint64_t rbp;
  uint64_t rbx;
  uintptr_t resume;
};

static_assert(sizeof(LegacyState) == 512, "FXSAVE image size");
static_assert(offsetof(LegacyState, mxcsr) == 24, "FXSAVE MXCSR offset");
static_assert(offsetof(CpuContext, r15) == 0x208, "First popped register");
static_assert(offsetof(CpuContext, r13) == 0x218, "Bootstrap argument register");
static_assert(offsetof(CpuContext, r12) == 0x220, "Bootstrap entry register");
static_assert(offsetof(CpuContext, rbx) == 0x240, "Last popped register");
static_assert(offsetof(CpuContext, resume) == 0x248, "Saved return address");
static_assert(sizeof(CpuContext) == 0x250, "Saved stack size and alignment");

bool cpu_context_supported(void) {
  return x64_legacy_state_supported() != 0;
}

bool cpu_context_prepare(uintptr_t stack,
                         size_t bytes,
                         CpuContextEntry entry,
                         void* argument,
                         CpuContext** out_context) {
  if (stack == 0 || stack % CONTEXT_STACK_ALIGNMENT != 0 || bytes < CONTEXT_MINIMUM_STACK ||
      bytes % CONTEXT_STACK_ALIGNMENT != 0 || bytes > UINTPTR_MAX - stack || entry == NULL ||
      out_context == NULL) {
    return false;
  }
  CpuContext* frame = (CpuContext*)(stack + bytes - sizeof(CpuContext));
  // Fresh threads start with an empty x87 stack and default FP/SSE control.
  *frame = (CpuContext){.legacy = {.control = 0x037f, .mxcsr = 0x1f80},
                        .r13 = (uintptr_t)argument,
                        .r12 = (uintptr_t)entry,
                        .resume = (uintptr_t)x64_context_entry};
  *out_context = frame;
  return true;
}

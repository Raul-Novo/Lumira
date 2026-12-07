// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct CpuContext CpuContext;
typedef void (*CpuContextEntry)(void* argument);

// Ring 0, BSP, IF=0. The context borrows an exclusive writable stack. The entry
// receives argument on that stack and must transfer control away before exiting.
// The stack must remain mapped and disjoint from output storage while in use.
[[nodiscard]] bool cpu_context_supported(void);
[[nodiscard]] bool cpu_context_prepare(uintptr_t stack,
                                       size_t bytes,
                                       CpuContextEntry entry,
                                       void* argument,
                                       CpuContext** out_context);

// Cooperative Microsoft x64 call boundary. IF=DF=0 on both contexts. Saves the
// live frame into *out_previous; that handle is valid only while suspended.
// next must be a distinct suspended context. This call returns on resumption.
void cpu_context_switch(CpuContext** out_previous, const CpuContext* next);

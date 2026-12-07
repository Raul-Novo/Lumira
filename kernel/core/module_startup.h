// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/memory_map.h"
#include "lumira/vmm.h"

typedef struct KernelModule {
  const unsigned char* borrowed;  // Accessible up to boot_retire().
  size_t bytes;
  uint64_t physical;
  uint64_t span;
} KernelModule;

typedef enum KernelModuleStatus {
  KERNEL_MODULE_OK,
  KERNEL_MODULE_ABSENT,
  KERNEL_MODULE_INVALID,
  KERNEL_MODULE_RANGE,
} KernelModuleStatus;

[[nodiscard]] KernelModuleStatus kernel_module_lookup(const BootInfo* info,
                                                      const MemoryRange* ranges,
                                                      size_t count,
                                                      uint64_t image_size,
                                                      const char* tag,
                                                      size_t limit,
                                                      KernelModule* out);
// Build-time boot root only. Caller must discard a partially built root on failure.
[[nodiscard]] bool kernel_module_map(Vmm* vmm, uint64_t window, const KernelModule* module);

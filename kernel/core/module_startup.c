// SPDX-License-Identifier: MIT
#include "module_startup.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vmm.h"

static bool owns_span(const MemoryRange* ranges, size_t count, uint64_t start, uint64_t bytes);
static bool overlap(uint64_t left, uint64_t left_size, uint64_t right, uint64_t right_size);

KernelModuleStatus kernel_module_lookup(const BootInfo* info,
                                        const MemoryRange* ranges,
                                        size_t count,
                                        uint64_t image_size,
                                        const char* tag,
                                        size_t limit,
                                        KernelModule* out) {
  BootModule module;
  BootStatus status = boot_find_module(tag, info->hhdm_offset, &module);
  if (status == BOOT_MODULE_NOT_FOUND) {
    return KERNEL_MODULE_ABSENT;
  }
  if (status != BOOT_OK || module.bytes > limit || module.bytes > UINT64_MAX - PMM_PAGE_SIZE) {
    return KERNEL_MODULE_INVALID;
  }
  uint64_t span = ((module.bytes + PMM_PAGE_SIZE - 1U) / PMM_PAGE_SIZE) * PMM_PAGE_SIZE;
  if (!owns_span(ranges, count, module.physical, span) ||
      overlap(module.physical, span, info->kernel_physical, image_size)) {
    return KERNEL_MODULE_RANGE;
  }
  *out = (KernelModule){(const unsigned char*)(uintptr_t)(info->hhdm_offset + module.physical),
                        module.bytes,
                        module.physical,
                        span};
  return KERNEL_MODULE_OK;
}

bool kernel_module_map(Vmm* vmm, uint64_t window, const KernelModule* module) {
  for (uint64_t offset = 0; offset < module->span; offset += PMM_PAGE_SIZE) {
    uint64_t address = window + offset;
    VmmMapping mapping;
    if (vmm_map(vmm, address, module->physical + offset, VMM_READ_ONLY) != VMM_OK ||
        vmm_query(vmm, address, &mapping) != VMM_OK || mapping.user ||
        mapping.access != VMM_READ_ONLY || mapping.type != VMM_WRITE_BACK ||
        mapping.physical != module->physical + offset) {
      return false;
    }
  }
  return true;
}

static bool owns_span(const MemoryRange* ranges, size_t count, uint64_t start, uint64_t bytes) {
  for (size_t i = 0; i < count; ++i) {
    const MemoryRange* range = &ranges[i];
    if (range->kind == MEMORY_KERNEL_MODULES && start >= range->base &&
        start - range->base < range->length && bytes <= range->length - (start - range->base)) {
      return true;
    }
  }
  return false;
}

static bool overlap(uint64_t left, uint64_t left_size, uint64_t right, uint64_t right_size) {
  return ((left <= right && right - left < left_size) ||
          (right < left && left - right < right_size)) != 0;
}

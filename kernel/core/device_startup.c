// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vmm.h"
#include "startup.h"

static bool covers_memory(uint64_t physical, const MemoryRange* ranges, size_t count);

bool kernel_map_device(Vmm* virtual_memory,
                       uint64_t window,
                       uint64_t physical,
                       const MemoryRange* ranges,
                       size_t count) {
  if (physical == 0 || physical > UINT64_MAX - PMM_PAGE_SIZE || physical % PMM_PAGE_SIZE != 0 ||
      covers_memory(physical, ranges, count) ||
      vmm_map_mmio(virtual_memory, window, physical) != VMM_OK) {
    return false;
  }
  VmmMapping mapping;
  return (vmm_query(virtual_memory, window, &mapping) == VMM_OK && mapping.physical == physical &&
          mapping.access == VMM_READ_WRITE && mapping.type == VMM_UNCACHEABLE) != 0;
}

static bool covers_memory(uint64_t physical, const MemoryRange* ranges, size_t count) {
  // MMIO may be outside the described ranges or inside a generic reserved one.
  // Reject intersection with RAM and other memory types owned by the firmware.
  for (size_t i = 0; i < count; ++i) {
    if (ranges[i].kind != MEMORY_RESERVED && ranges[i].base < physical + PMM_PAGE_SIZE &&
        physical < ranges[i].base + ranges[i].length) {
      return true;
    }
  }
  return false;
}

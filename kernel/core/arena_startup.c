// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "address_windows.h"
#include "lumira/boot.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/pmm.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "startup.h"

static VmArena* s_kernel_arena;
static const uint64_t k_arena_base = KERNEL_WINDOW_ARENA;
static const uint64_t k_arena_size = UINT64_C(64) * 1024 * 1024;

static bool test_regions(Pmm* physical, Vmm* virtual_memory);
static bool check_region(Vmm* virtual_memory, VmRegion region, uint64_t pattern);

bool kernel_arena_prepare(Pmm* physical,
                          Vmm* virtual_memory,
                          uint64_t direct_map,
                          VmArena** out_arena) {
  if (s_kernel_arena != NULL || out_arena == NULL ||
      vm_arena_create(physical,
                      virtual_memory,
                      direct_map,
                      k_arena_base,
                      k_arena_size,
                      &s_kernel_arena) != VM_ARENA_OK) {
    return false;
  }
  *out_arena = s_kernel_arena;
  return true;
}

bool kernel_arena_initialize(const BootInfo* info, Pmm* physical, Vmm* virtual_memory) {
  if (s_kernel_arena == NULL) {
    return false;
  }
  if (info->test_mode != BOOT_TEST_NONE) {
    if (!test_regions(physical, virtual_memory)) {
      return false;
    }
    static const char k_test[] = "ARENA:SELFTEST:OK\r\n";
    diag_write(k_test, sizeof k_test - 1);
  }
  static const char k_ready[] = "ARENA:READY\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
  if (!kernel_heap_initialize(s_kernel_arena,
                              physical,
                              virtual_memory,
                              info->test_mode != BOOT_TEST_NONE)) {
    static const char k_failure[] = "HEAP:FAIL\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    return false;
  }
  return true;
}

void kernel_guard_test_fault(BootTestMode mode) {
  VmRegion region;
  if (s_kernel_arena == NULL || vm_arena_allocate(s_kernel_arena, 8192, &region) != VM_ARENA_OK) {
    hal_halt();
  }
  if (mode == BOOT_TEST_GUARD_LOW) {
    cpu_run_fault_test(CPU_FAULT_UNMAPPED, region.address - sizeof(uint64_t));
  }
  if (mode == BOOT_TEST_GUARD_HIGH) {
    cpu_run_fault_test(CPU_FAULT_UNMAPPED, region.address + region.size);
  }
  hal_halt();
}

static bool test_regions(Pmm* physical, Vmm* virtual_memory) {
  enum {
    TEST_REGIONS = 120
  };
  // BSP-only startup diagnostic: avoid a large automatic stack frame.
  // Large enough to exercise growth and reclamation of multiple record slabs.
  static VmRegion s_regions[TEST_REGIONS];
  PmmStats before;
  VmArenaStats arena_before;
  if (pmm_get_stats(physical, &before) != PMM_OK ||
      vm_arena_get_stats(s_kernel_arena, &arena_before) != VM_ARENA_OK) {
    return false;
  }
  for (size_t i = 0; i < TEST_REGIONS; ++i) {
    if (vm_arena_allocate(s_kernel_arena, ((i % 3) * PMM_PAGE_SIZE) + 17, &s_regions[i]) !=
            VM_ARENA_OK ||
        !check_region(virtual_memory, s_regions[i], 0)) {
      return false;
    }
    volatile uint64_t* data = (volatile uint64_t*)(uintptr_t)s_regions[i].address;
    for (size_t word = 0; word < s_regions[i].size / sizeof *data; ++word) {
      data[word] = i + 1;
    }
  }
  // Verify after all writes to detect overlapping allocations.
  for (size_t i = 0; i < TEST_REGIONS; ++i) {
    if (!check_region(virtual_memory, s_regions[i], i + 1) ||
        vm_arena_free(s_kernel_arena, s_regions[i]) != VM_ARENA_OK) {
      return false;
    }
  }
  VmRegion reused;
  if (vm_arena_allocate(s_kernel_arena, 17, &reused) != VM_ARENA_OK ||
      reused.address != s_regions[0].address || reused.generation == s_regions[0].generation ||
      vm_arena_free(s_kernel_arena, s_regions[0]) != VM_ARENA_INVALID_REGION ||
      !check_region(virtual_memory, reused, 0) ||
      vm_arena_free(s_kernel_arena, reused) != VM_ARENA_OK) {
    return false;
  }
  PmmStats after;
  VmArenaStats stats;
  return (pmm_get_stats(physical, &after) == PMM_OK && after.free_pages == before.free_pages &&
          vm_arena_get_stats(s_kernel_arena, &stats) == VM_ARENA_OK &&
          stats.allocations == arena_before.allocations &&
          stats.reserved_pages == arena_before.reserved_pages &&
          stats.committed_pages == arena_before.committed_pages &&
          stats.metadata_pages == arena_before.metadata_pages && pmm_check(physical) == PMM_OK) !=
         0;
}

static bool check_region(Vmm* virtual_memory, VmRegion region, uint64_t pattern) {
  VmmMapping mapping;
  if (vmm_query(virtual_memory, region.address - 1, &mapping) != VMM_NOT_MAPPED ||
      vmm_query(virtual_memory, region.address + region.size, &mapping) != VMM_NOT_MAPPED) {
    return false;
  }
  const volatile uint64_t* data = (const volatile uint64_t*)(uintptr_t)region.address;
  for (size_t word = 0; word < region.size / sizeof *data; ++word) {
    if (data[word] != pattern) {
      return false;
    }
  }
  return true;
}

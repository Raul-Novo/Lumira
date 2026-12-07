// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/diagnostic.h"
#include "lumira/heap.h"
#include "lumira/pmm.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "startup.h"

static KernelHeap* s_kernel_heap;

static bool test_heap(VmArena* arena, Pmm* physical, const Vmm* virtual_memory);
static bool test_small(KernelHeap* heap);
static bool test_large(KernelHeap* heap, const Vmm* virtual_memory);
static bool check_slot(const void* block, uint64_t expected);
static void fill_slot(void* block, uint64_t value);

bool kernel_heap_initialize(VmArena* arena, Pmm* physical, Vmm* virtual_memory, bool run_test) {
  if (s_kernel_heap != NULL || heap_create(arena, &s_kernel_heap) != HEAP_OK) {
    return false;
  }
  if (run_test) {
    if (!test_heap(arena, physical, virtual_memory)) {
      return false;
    }
    static const char k_test[] = "HEAP:SELFTEST:OK\r\n";
    diag_write(k_test, sizeof k_test - 1);
  }
  static const char k_ready[] = "HEAP:READY\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
  return kernel_execution_initialize(arena, s_kernel_heap, physical, virtual_memory);
}

KernelHeap* kernel_heap_get(void) {
  return s_kernel_heap;
}

static bool test_heap(VmArena* arena, Pmm* physical, const Vmm* virtual_memory) {
  VmArenaStats arena_before;
  PmmStats physical_before;
  if (vm_arena_get_stats(arena, &arena_before) != VM_ARENA_OK ||
      pmm_get_stats(physical, &physical_before) != PMM_OK || !test_small(s_kernel_heap) ||
      !test_large(s_kernel_heap, virtual_memory)) {
    return false;
  }
  VmArenaStats arena_after;
  PmmStats physical_after;
  HeapStats heap;
  return (vm_arena_get_stats(arena, &arena_after) == VM_ARENA_OK &&
          arena_after.allocations == arena_before.allocations &&
          arena_after.committed_pages == arena_before.committed_pages &&
          arena_after.reserved_pages == arena_before.reserved_pages &&
          arena_after.metadata_pages == arena_before.metadata_pages &&
          pmm_get_stats(physical, &physical_after) == PMM_OK &&
          physical_after.free_pages == physical_before.free_pages &&
          pmm_check(physical) == PMM_OK && heap_get_stats(s_kernel_heap, &heap) == HEAP_OK &&
          heap.allocations == 0 && heap.slot_bytes == 0 && heap.backing_bytes == 0 &&
          heap.metadata_bytes == PMM_PAGE_SIZE) != 0;
}

static bool test_small(KernelHeap* heap) {
  enum {
    TEST_BLOCKS = 300
  };
  void* scratch;
  if (heap_allocate(heap, TEST_BLOCKS * sizeof(void*), &scratch) != HEAP_OK) {
    return false;
  }
  void** blocks = (void**)scratch;
  for (size_t i = 0; i < TEST_BLOCKS; ++i) {
    if (heap_allocate(heap, HEAP_ALIGNMENT, &blocks[i]) != HEAP_OK ||
        (uintptr_t)blocks[i] % HEAP_ALIGNMENT != 0 || !check_slot(blocks[i], 0)) {
      return false;
    }
    fill_slot(blocks[i], i + 1);
  }
  HeapStats stats;
  if (heap_get_stats(heap, &stats) != HEAP_OK || stats.allocations != TEST_BLOCKS + 1 ||
      stats.backing_bytes != UINT64_C(3) * PMM_PAGE_SIZE ||
      stats.metadata_bytes != UINT64_C(2) * PMM_PAGE_SIZE) {
    return false;
  }
  if (heap_free(heap, (unsigned char*)blocks[0] + 1) != HEAP_INVALID_BLOCK ||
      heap_free(heap, blocks[0]) != HEAP_OK || heap_free(heap, blocks[0]) != HEAP_INVALID_BLOCK) {
    return false;
  }
  void* reused;
  if (heap_allocate(heap, HEAP_ALIGNMENT, &reused) != HEAP_OK || reused != blocks[0] ||
      !check_slot(reused, 0)) {
    return false;
  }
  fill_slot(reused, 1);
  for (size_t i = 0; i < TEST_BLOCKS; ++i) {
    if (!check_slot(blocks[i], i + 1) || heap_free(heap, blocks[i]) != HEAP_OK) {
      return false;
    }
  }
  return heap_free(heap, scratch) == HEAP_OK;
}

static bool test_large(KernelHeap* heap, const Vmm* virtual_memory) {
  enum {
    TEST_BYTES = (2 * PMM_PAGE_SIZE) + 1
  };
  void* block;
  if (heap_allocate(heap, TEST_BYTES, &block) != HEAP_OK) {
    return false;
  }
  uint64_t address = (uintptr_t)block;
  VmmMapping mapping;
  if (address % PMM_PAGE_SIZE != 0 ||
      vmm_query(virtual_memory, address - 1, &mapping) != VMM_NOT_MAPPED ||
      vmm_query(virtual_memory, address + ((uint64_t)3 * PMM_PAGE_SIZE), &mapping) !=
          VMM_NOT_MAPPED ||
      vmm_query(virtual_memory, address + TEST_BYTES - 1, &mapping) != VMM_OK ||
      mapping.access != VMM_READ_WRITE) {
    return false;
  }
  volatile unsigned char* data = block;
  for (size_t i = 0; i < TEST_BYTES; ++i) {
    if (data[i] != 0) {
      return false;
    }
    data[i] = 0xa5;
  }
  return (heap_free(heap, block) == HEAP_OK &&
          vmm_query(virtual_memory, address, &mapping) == VMM_NOT_MAPPED) != 0;
}

static bool check_slot(const void* block, uint64_t expected) {
  const volatile uint64_t* words = block;
  return (words[0] == expected && words[1] == expected) != 0;
}

static void fill_slot(void* block, uint64_t value) {
  volatile uint64_t* words = block;
  words[0] = value;
  words[1] = value;
}

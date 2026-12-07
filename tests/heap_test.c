// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <malloc.h>

#include "lumira/heap.h"
#include "lumira/pmm.h"
#include "lumira/vm_arena.h"

enum {
  TEST_REGIONS = 128,
  TEST_SLOTS = 64,
  TEST_LARGE_COUNT = 70
};

// Hosted backing for the exact arena contract consumed by heap.obj.
// QEMU tests use the real arena with page permissions and guard mappings.
struct VmArena {
  VmRegion regions[TEST_REGIONS];
  uint64_t generation;
  size_t calls_before_failure;
  size_t live;
  VmArenaStatus failure;
};

typedef struct Entry {
  void* block;
  size_t size;
  unsigned char pattern;
} Entry;

static int s_failures;
static void check(bool condition, const char* name);
static void expect(HeapStatus actual, HeapStatus expected, const char* name);
static KernelHeap* create_heap(VmArena* arena);
static void check_empty(const KernelHeap* heap);
static void check_data(const void* block, size_t bytes, unsigned char value);
static void fill_data(void* block, size_t bytes, unsigned char value);
static void test_classes(VmArena* arena);
static void test_growth(VmArena* arena);
static void test_failure(VmArena* arena);
static void test_model(VmArena* arena);
static bool model_allocate(KernelHeap* heap, Entry* entry, uint32_t random);

int main(void) {
  VmArena arena = {.calls_before_failure = SIZE_MAX, .failure = VM_ARENA_OUT_OF_MEMORY};
  test_classes(&arena);
  test_growth(&arena);
  test_failure(&arena);
  test_model(&arena);
  check(arena.live == 0, "all host regions returned");
  for (size_t i = 0; i < TEST_REGIONS; ++i) {
    // Clean up on failed assertions so the primary failure remains visible.
    if (arena.regions[i].address != 0) {
      _aligned_free((void*)arena.regions[i].address);
    }
  }
  printf("kernel heap: %s (classes, ownership, growth, rollback, 5000 model operations)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

VmArenaStatus vm_arena_allocate(VmArena* arena, size_t bytes, VmRegion* out_region) {
  if (arena == NULL || bytes == 0 || out_region == NULL ||
      bytes > SIZE_MAX - (PMM_PAGE_SIZE - 1U)) {
    return VM_ARENA_INVALID_ARGUMENT;
  }
  if (arena->calls_before_failure == 0) {
    return arena->failure;
  }
  size_t index = 0;
  while (index < TEST_REGIONS && arena->regions[index].address != 0) {
    ++index;
  }
  if (index == TEST_REGIONS) {
    return VM_ARENA_OUT_OF_MEMORY;
  }
  size_t rounded = (bytes + (PMM_PAGE_SIZE - 1U)) & ~(size_t)(PMM_PAGE_SIZE - 1U);
  void* block = _aligned_malloc(rounded, PMM_PAGE_SIZE);
  if (block == NULL) {
    return VM_ARENA_OUT_OF_MEMORY;
  }
  fill_data(block, rounded, 0);
  VmRegion result = {(uintptr_t)block, rounded, ++arena->generation, (uintptr_t)arena};
  arena->regions[index] = result;
  ++arena->live;
  --arena->calls_before_failure;
  *out_region = result;
  return VM_ARENA_OK;
}

VmArenaStatus vm_arena_free(VmArena* arena, VmRegion region) {
  if (arena == NULL || region.owner != (uintptr_t)arena || region.generation == 0) {
    return VM_ARENA_INVALID_REGION;
  }
  for (size_t i = 0; i < TEST_REGIONS; ++i) {
    VmRegion* saved = &arena->regions[i];
    if (saved->address == region.address && saved->generation == region.generation &&
        saved->size == region.size) {
      _aligned_free((void*)saved->address);
      *saved = (VmRegion){0};
      --arena->live;
      return VM_ARENA_OK;
    }
  }
  return VM_ARENA_INVALID_REGION;
}

static void check(bool condition, const char* name) {
  if (!condition) {
    fprintf_s(stderr, "heap %s: failed\n", name);
    ++s_failures;
  }
}

static void expect(HeapStatus actual, HeapStatus expected, const char* name) {
  if (actual != expected) {
    fprintf_s(stderr, "heap %s: expected %d, got %d\n", name, (int)expected, (int)actual);
    ++s_failures;
  }
}

static KernelHeap* create_heap(VmArena* arena) {
  KernelHeap* heap = NULL;
  expect(heap_create(arena, &heap), HEAP_OK, "create");
  return heap;
}

static void check_empty(const KernelHeap* heap) {
  HeapStats stats = {0};
  expect(heap_get_stats(heap, &stats), HEAP_OK, "statistics");
  check((stats.allocations == 0 && stats.slot_bytes == 0 && stats.backing_bytes == 0 &&
         stats.metadata_bytes == PMM_PAGE_SIZE) != 0,
        "all data and record pages reclaimed");
}

static void check_data(const void* block, size_t bytes, unsigned char value) {
  const unsigned char* data = block;
  for (size_t i = 0; i < bytes; ++i) {
    if (data[i] != value) {
      check(false, "allocation contents");
      return;
    }
  }
}

static void fill_data(void* block, size_t bytes, unsigned char value) {
  unsigned char* data = block;
  for (size_t i = 0; i < bytes; ++i) {
    data[i] = value;
  }
}

static void test_classes(VmArena* arena) {
  KernelHeap* heap = create_heap(arena);
  if (heap == NULL) {
    return;
  }
  static const size_t k_sizes[] = {1, 16, 17, 32, 33, 65, 129, 257, 513, 1025, 2048, 2049, 4097};
  static const size_t k_rounded[] =
      {16, 16, 32, 32, 64, 128, 256, 512, 1024, 2048, 2048, 4096, 8192};
  enum {
    CLASS_CASES = sizeof k_sizes / sizeof k_sizes[0]
  };
  static_assert(CLASS_CASES == sizeof k_rounded / sizeof k_rounded[0], "Each size has a reference");
  void* blocks[CLASS_CASES];
  size_t live_bytes = 0;
  for (size_t i = 0; i < CLASS_CASES; ++i) {
    if (heap_allocate(heap, k_sizes[i], &blocks[i]) != HEAP_OK) {
      check(false, "allocate across size boundaries");
      return;
    }
    check((uintptr_t)blocks[i] % HEAP_ALIGNMENT == 0, "alignment");
    check_data(blocks[i], k_sizes[i], 0);
    fill_data(blocks[i], k_sizes[i], (unsigned char)(i + 1));
    live_bytes += k_rounded[i];
  }
  HeapStats stats = {0};
  expect(heap_get_stats(heap, &stats), HEAP_OK, "class statistics");
  check((stats.slot_bytes == live_bytes && stats.allocations == CLASS_CASES) != 0,
        "account size classes and large rounding");
  expect(heap_destroy(heap), HEAP_IN_USE, "live destruction rejected");
  for (size_t i = CLASS_CASES; i > 0; --i) {
    check_data(blocks[i - 1], k_sizes[i - 1], (unsigned char)i);
    expect(heap_free(heap, blocks[i - 1]), HEAP_OK, "reverse-order release");
  }
  check_empty(heap);
  expect(heap_destroy(heap), HEAP_OK, "destroy empty heap");
  check(arena->live == 0, "class fixture no leak");
}

static void test_growth(VmArena* arena) {
  KernelHeap* heap = create_heap(arena);
  KernelHeap* other = create_heap(arena);
  if (heap == NULL || other == NULL) {
    return;
  }
  void* blocks[TEST_LARGE_COUNT];
  for (size_t i = 0; i < TEST_LARGE_COUNT; ++i) {
    if (heap_allocate(heap, 3000, &blocks[i]) != HEAP_OK) {
      check(false, "grow data and metadata");
      return;
    }
    fill_data(blocks[i], 3000, (unsigned char)(i + 1));
  }
  HeapStats stats = {0};
  expect(heap_get_stats(heap, &stats), HEAP_OK, "growth statistics");
  check(stats.metadata_bytes > (size_t)2 * PMM_PAGE_SIZE, "grew into multiple record pages");
  expect(heap_free(other, blocks[0]), HEAP_INVALID_BLOCK, "foreign block");
  expect(heap_free(heap, (unsigned char*)blocks[0] + HEAP_ALIGNMENT),
         HEAP_INVALID_BLOCK,
         "aligned interior of large block");
  uintptr_t first = (uintptr_t)blocks[0];
  for (size_t i = 0; i < TEST_LARGE_COUNT; ++i) {
    check_data(blocks[i], 3000, (unsigned char)(i + 1));
    expect(heap_free(heap, blocks[i]), HEAP_OK, "return large allocation");
  }
  expect(heap_free(heap, (void*)first), HEAP_INVALID_BLOCK, "already reclaimed large block");
  check_empty(heap);
  expect(heap_destroy(other), HEAP_OK, "destroy other heap");
  expect(heap_destroy(heap), HEAP_OK, "destroy grown heap");
  check(arena->live == 0, "growth fixture no leak");
}

static void test_failure(VmArena* arena) {
  KernelHeap* heap = NULL;
  arena->calls_before_failure = 0;
  expect(heap_create(arena, &heap), HEAP_OUT_OF_MEMORY, "handle OOM");
  check((heap == NULL && arena->live == 0) != 0, "handle output and accounting unchanged");
  arena->calls_before_failure = SIZE_MAX;
  heap = create_heap(arena);
  if (heap == NULL) {
    return;
  }
  int marker = 0;
  void* block = &marker;
  expect(heap_allocate(heap, 0, &block), HEAP_INVALID_ARGUMENT, "zero bytes");
  expect(heap_allocate(heap, SIZE_MAX, &block), HEAP_SIZE_OVERFLOW, "overflow on rounding");
  for (size_t budget = 0; budget < 2; ++budget) {
    arena->calls_before_failure = budget;
    expect(heap_allocate(heap, 16, &block), HEAP_OUT_OF_MEMORY, "record or data OOM");
    check(block == &marker, "output unchanged on OOM");
    check_empty(heap);
    check(arena->live == 1, "rollback leaves only handle region");
  }
  arena->failure = VM_ARENA_NO_VIRTUAL_SPACE;
  arena->calls_before_failure = 1;
  expect(heap_allocate(heap, 4097, &block), HEAP_NO_VIRTUAL_SPACE, "data virtual exhaustion");
  check(block == &marker, "output unchanged on virtual exhaustion");
  check_empty(heap);
  arena->calls_before_failure = SIZE_MAX;
  arena->failure = VM_ARENA_OUT_OF_MEMORY;
  if (heap_allocate(heap, 16, &block) != HEAP_OK) {
    check(false, "retry after failure");
    return;
  }
  fill_data(block, 16, 0x77);
  arena->calls_before_failure = 0;
  void* another = &marker;
  expect(heap_allocate(heap, 32, &another), HEAP_OUT_OF_MEMORY, "grow with existing live span");
  check(another == &marker, "live failure output unchanged");
  check_data(block, 16, 0x77);
  expect(heap_allocate(heap, 16, &another), HEAP_OK, "existing slot requires no arena allocation");
  if (another != &marker) {
    check_data(another, 16, 0);
    expect(heap_free(heap, block), HEAP_OK, "release with live neighbor");
    expect(heap_free(heap, block), HEAP_INVALID_BLOCK, "reject cleared allocation bit");
    void* reused = NULL;
    expect(heap_allocate(heap, 16, &reused), HEAP_OK, "reuse with arena exhausted");
    if (reused != NULL) {
      check(reused == block, "reused exact slot");
      check_data(reused, 16, 0);
      expect(heap_free(heap, reused), HEAP_OK, "release reused slot");
    }
    expect(heap_free(heap, another), HEAP_OK, "release last slot");
  }
  arena->calls_before_failure = SIZE_MAX;
  check_empty(heap);
  expect(heap_destroy(heap), HEAP_OK, "destroy after rollback");
  check(arena->live == 0, "rollback fixture no leak");
}

static void test_model(VmArena* arena) {
  KernelHeap* heap = create_heap(arena);
  if (heap == NULL) {
    return;
  }
  Entry entries[TEST_SLOTS] = {{0}};
  uint32_t random = 0xe1752a31U;
  size_t live = 0;
  for (size_t i = 0; i < 5000; ++i) {
    random = (random * 1664525U) + 1013904223U;
    Entry* entry = &entries[(random >> 10U) % TEST_SLOTS];
    if (entry->block != NULL) {
      check_data(entry->block, entry->size, entry->pattern);
      expect(heap_free(heap, entry->block), HEAP_OK, "model release");
      *entry = (Entry){0};
      --live;
    } else if (model_allocate(heap, entry, random)) {
      ++live;
    } else {
      break;
    }
    HeapStats stats = {0};
    expect(heap_get_stats(heap, &stats), HEAP_OK, "model statistics");
    check((stats.allocations == live && stats.slot_bytes <= stats.backing_bytes) != 0,
          "model live accounting");
  }
  for (size_t i = 0; i < TEST_SLOTS; ++i) {
    if (entries[i].block != NULL) {
      check_data(entries[i].block, entries[i].size, entries[i].pattern);
      expect(heap_free(heap, entries[i].block), HEAP_OK, "model drain");
    }
  }
  check_empty(heap);
  expect(heap_destroy(heap), HEAP_OK, "model destroy");
}

static bool model_allocate(KernelHeap* heap, Entry* entry, uint32_t random) {
  entry->size = 1 + ((random >> 16U) % 7168U);
  entry->pattern = (unsigned char)(1 + (random % 255U));
  if (heap_allocate(heap, entry->size, &entry->block) != HEAP_OK) {
    check(false, "model allocation");
    return false;
  }
  check((uintptr_t)entry->block % HEAP_ALIGNMENT == 0, "model alignment");
  check_data(entry->block, entry->size, 0);
  fill_data(entry->block, entry->size, entry->pattern);
  return true;
}

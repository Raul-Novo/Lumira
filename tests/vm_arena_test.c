// SPDX-License-Identifier: MIT
#include "vm_arena_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <malloc.h>

#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

enum {
  POOL_PAGES = 512,
  ARENA_PAGES = 1024,
  MODEL_PAGES = 256,
  MODEL_SLOTS = 64,
  GROWTH_REGIONS = 120
};

typedef struct ArenaFixture {
  unsigned char* storage;
  Pmm* physical;
  Vmm* virtual_memory;
  VmArena* arena;
} ArenaFixture;

static int s_failures;
// A four-page allocation crosses a PT boundary, exercising late table OOM.
static const uint64_t k_base = UINT64_C(0xffffc200001fd000);

static void check(bool condition, const char* name);
static void expect(VmArenaStatus actual, VmArenaStatus expected, const char* name);
static bool initialize(ArenaFixture* fixture, size_t pages);
static void finish(ArenaFixture* fixture);
static uint64_t free_pages(const ArenaFixture* fixture);
static void check_empty(const ArenaFixture* fixture, uint64_t expected_free);
static void check_payload(const ArenaFixture* fixture, VmRegion region, uint64_t pattern);
static void fill_payload(const ArenaFixture* fixture, VmRegion region, uint64_t pattern);
static void test_arguments(ArenaFixture* fixture);
static void test_lifetime(ArenaFixture* fixture);
static void test_growth(ArenaFixture* fixture);
static void test_growth_failure(ArenaFixture* fixture);
static void test_rollback(ArenaFixture* fixture);
static void test_model(ArenaFixture* fixture);
static bool model_allocate(const ArenaFixture* fixture,
                           unsigned char* occupied,
                           size_t pages,
                           VmRegion* slot,
                           uint64_t pattern);
static size_t model_gap(const unsigned char* occupied, size_t pages);
static void check_model(const ArenaFixture* fixture, const unsigned char* occupied);

int vm_arena_tests(void) {
  ArenaFixture fixture = {.storage =
                              _aligned_malloc((size_t)POOL_PAGES * PMM_PAGE_SIZE, PMM_PAGE_SIZE)};
  if (fixture.storage == NULL) {
    return 1;
  }
  test_arguments(&fixture);
  test_lifetime(&fixture);
  test_growth(&fixture);
  test_rollback(&fixture);
  test_model(&fixture);
  _aligned_free(fixture.storage);
  printf("virtual regions: %s (guards, zeroing, tickets, growth, OOM, 5000 model operations)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures;
}

static void check(bool condition, const char* name) {
  if (!condition) {
    fprintf_s(stderr, "arena %s: failed\n", name);
    ++s_failures;
  }
}

static void expect(VmArenaStatus actual, VmArenaStatus expected, const char* name) {
  if (actual != expected) {
    fprintf_s(stderr, "arena %s: expected %d, received %d\n", name, (int)expected, (int)actual);
    ++s_failures;
  }
}

static bool initialize(ArenaFixture* fixture, size_t pages) {
  // Poison all available backing; allocation must zero data, not rely on malloc.
  for (size_t i = 0; i < (size_t)POOL_PAGES * PMM_PAGE_SIZE; ++i) {
    fixture->storage[i] = 0xa5;
  }
  MemoryRange range = {0, (uint64_t)POOL_PAGES * PMM_PAGE_SIZE, MEMORY_USABLE};
  fixture->physical = NULL;
  fixture->virtual_memory = NULL;
  fixture->arena = NULL;
  if (pmm_initialize(&range, 1, fixture->storage, PMM_PAGE_SIZE, 0, &fixture->physical) != PMM_OK ||
      vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual_memory) !=
          VMM_OK ||
      vm_arena_create(fixture->physical,
                      fixture->virtual_memory,
                      (uintptr_t)fixture->storage,
                      k_base,
                      pages * PMM_PAGE_SIZE,
                      &fixture->arena) != VM_ARENA_OK) {
    check(false, "fixture initialization");
    return false;
  }
  return true;
}

static uint64_t free_pages(const ArenaFixture* fixture) {
  PmmStats stats = {0};
  check(pmm_get_stats(fixture->physical, &stats) == PMM_OK, "physical statistics");
  check(pmm_check(fixture->physical) == PMM_OK, "physical consistency");
  return stats.free_pages;
}

static void finish(ArenaFixture* fixture) {
  expect(vm_arena_destroy(fixture->arena), VM_ARENA_OK, "empty destruction");
  fixture->arena = NULL;
  check(vmm_destroy(fixture->virtual_memory) == VMM_OK, "inactive VMM destruction");
  fixture->virtual_memory = NULL;
  check(free_pages(fixture) == POOL_PAGES - 1, "all owned pages returned");
}

static void check_empty(const ArenaFixture* fixture, uint64_t expected_free) {
  VmArenaStats stats;
  expect(vm_arena_get_stats(fixture->arena, &stats), VM_ARENA_OK, "empty statistics");
  check((stats.allocations == 0 && stats.reserved_pages == 0 && stats.committed_pages == 0 &&
         stats.metadata_pages == 1) != 0,
        "empty arena accounting");
  VmmStats virtual_stats;
  check(vmm_get_stats(fixture->virtual_memory, &virtual_stats) == VMM_OK, "VMM statistics");
  check((virtual_stats.mapped_pages == 0 && virtual_stats.table_pages == 1) != 0,
        "no payload mappings or intermediate tables remain");
  check(free_pages(fixture) == expected_free, "no physical leak");
}

static void check_payload(const ArenaFixture* fixture, VmRegion region, uint64_t pattern) {
  VmmMapping mapping;
  check(vmm_query(fixture->virtual_memory, region.address - 1, &mapping) == VMM_NOT_MAPPED,
        "lower guard absent");
  check(vmm_query(fixture->virtual_memory, region.address + region.size, &mapping) ==
            VMM_NOT_MAPPED,
        "upper guard absent");
  for (uint64_t offset = 0; offset < region.size; offset += PMM_PAGE_SIZE) {
    if (vmm_query(fixture->virtual_memory, region.address + offset, &mapping) != VMM_OK ||
        mapping.physical >= (uint64_t)POOL_PAGES * PMM_PAGE_SIZE) {
      check(false, "payload translation bounds");
      return;
    }
    check(mapping.access == VMM_READ_WRITE, "payload supervisor RW/NX");
    const uint64_t* page = (const uint64_t*)(fixture->storage + mapping.physical);
    for (size_t word = 0; word < PMM_PAGE_SIZE / sizeof *page; ++word) {
      if (page[word] != pattern) {
        check(false, "payload content");
        return;
      }
    }
  }
}

static void fill_payload(const ArenaFixture* fixture, VmRegion region, uint64_t pattern) {
  for (uint64_t offset = 0; offset < region.size; offset += PMM_PAGE_SIZE) {
    VmmMapping mapping;
    if (vmm_query(fixture->virtual_memory, region.address + offset, &mapping) != VMM_OK ||
        mapping.physical >= (uint64_t)POOL_PAGES * PMM_PAGE_SIZE) {
      check(false, "fill translation bounds");
      return;
    }
    uint64_t* page = (uint64_t*)(fixture->storage + mapping.physical);
    for (size_t word = 0; word < PMM_PAGE_SIZE / sizeof *page; ++word) {
      page[word] = pattern;
    }
  }
}

static void test_arguments(ArenaFixture* fixture) {
  if (!initialize(fixture, ARENA_PAGES)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  VmArena* output = NULL;
  static const uint64_t k_bases[] = {0, 1, UINT64_C(0x800000000000), UINT64_MAX - 4095};
  for (size_t i = 0; i < sizeof k_bases / sizeof k_bases[0]; ++i) {
    expect(vm_arena_create(fixture->physical,
                           fixture->virtual_memory,
                           (uintptr_t)fixture->storage,
                           k_bases[i],
                           UINT64_C(3) * PMM_PAGE_SIZE,
                           &output),
           VM_ARENA_INVALID_ARGUMENT,
           "invalid virtual range");
    check(output == NULL, "creation output unchanged");
  }
  VmRegion region = {7, 9, 11, 13};
  expect(vm_arena_allocate(NULL, 1, &region), VM_ARENA_INVALID_ARGUMENT, "null allocator");
  expect(vm_arena_allocate(fixture->arena, 0, &region), VM_ARENA_INVALID_ARGUMENT, "zero bytes");
  expect(vm_arena_allocate(fixture->arena, 1, NULL), VM_ARENA_INVALID_ARGUMENT, "null output");
  expect(vm_arena_allocate(fixture->arena, SIZE_MAX, &region),
         VM_ARENA_NO_VIRTUAL_SPACE,
         "huge allocation does not overflow");
  check((region.address == 7 && region.size == 9 && region.generation == 11 &&
         region.owner == 13) != 0,
        "allocation output unchanged");
  expect(vm_arena_get_stats(fixture->arena, NULL), VM_ARENA_INVALID_ARGUMENT, "null statistics");
  expect(vm_arena_destroy(NULL), VM_ARENA_INVALID_ARGUMENT, "null destruction");
  check(vmm_map(fixture->virtual_memory, k_base, 0, VMM_READ_ONLY) == VMM_OK, "inject conflict");
  expect(vm_arena_allocate(fixture->arena, 1, &region),
         VM_ARENA_CONFLICT,
         "guard mapping conflict");
  expect(vm_arena_create(fixture->physical,
                         fixture->virtual_memory,
                         (uintptr_t)fixture->storage,
                         k_base,
                         UINT64_C(3) * PMM_PAGE_SIZE,
                         &output),
         VM_ARENA_CONFLICT,
         "creation conflict");
  check(vmm_unmap(fixture->virtual_memory, k_base) == VMM_OK, "remove conflict");
  check_empty(fixture, before);
  finish(fixture);
}

static void test_lifetime(ArenaFixture* fixture) {
  if (!initialize(fixture, 3)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  VmRegion old = {0};
  expect(vm_arena_allocate(fixture->arena, 1, &old), VM_ARENA_OK, "one-byte allocation");
  check((old.address == k_base + PMM_PAGE_SIZE && old.size == PMM_PAGE_SIZE) != 0, "rounding");
  check_payload(fixture, old, 0);
  fill_payload(fixture, old, UINT64_MAX);
  VmRegion untouched = {7, 9, 11, 13};
  expect(vm_arena_allocate(fixture->arena, 1, &untouched), VM_ARENA_NO_VIRTUAL_SPACE, "full arena");
  expect(vm_arena_destroy(fixture->arena), VM_ARENA_IN_USE, "live destruction rejected");
  VmRegion invalid = old;
  invalid.size += PMM_PAGE_SIZE;
  expect(vm_arena_free(fixture->arena, invalid), VM_ARENA_INVALID_REGION, "wrong size");
  invalid = old;
  ++invalid.address;
  expect(vm_arena_free(fixture->arena, invalid), VM_ARENA_INVALID_REGION, "interior pointer");
  invalid = old;
  ++invalid.generation;
  expect(vm_arena_free(fixture->arena, invalid), VM_ARENA_INVALID_REGION, "wrong generation");
  VmArena* other = NULL;
  expect(vm_arena_create(fixture->physical,
                         fixture->virtual_memory,
                         (uintptr_t)fixture->storage,
                         k_base + (UINT64_C(16) * PMM_PAGE_SIZE),
                         UINT64_C(3) * PMM_PAGE_SIZE,
                         &other),
         VM_ARENA_OK,
         "second arena");
  expect(vm_arena_free(other, old), VM_ARENA_INVALID_REGION, "foreign ticket");
  expect(vm_arena_destroy(other), VM_ARENA_OK, "second destruction");
  check_payload(fixture, old, UINT64_MAX);
  expect(vm_arena_free(fixture->arena, old), VM_ARENA_OK, "release live ticket");
  expect(vm_arena_free(fixture->arena, old), VM_ARENA_INVALID_REGION, "double free");
  VmRegion reused = {0};
  expect(vm_arena_allocate(fixture->arena, PMM_PAGE_SIZE, &reused),
         VM_ARENA_OK,
         "exact-page reuse");
  check((reused.address == old.address && reused.generation != old.generation) != 0,
        "new identity");
  expect(vm_arena_free(fixture->arena, old), VM_ARENA_INVALID_REGION, "stale ticket after reuse");
  check_payload(fixture, reused, 0);
  expect(vm_arena_free(fixture->arena, reused), VM_ARENA_OK, "release reused region");
  check_empty(fixture, before);
  finish(fixture);
}

static void test_growth(ArenaFixture* fixture) {
  if (!initialize(fixture, ARENA_PAGES)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  VmRegion regions[GROWTH_REGIONS] = {{0}};
  for (size_t i = 0; i < GROWTH_REGIONS; ++i) {
    if (i == 100) {
      test_growth_failure(fixture);
    }
    expect(vm_arena_allocate(fixture->arena, 1 + ((i % 3) * PMM_PAGE_SIZE), &regions[i]),
           VM_ARENA_OK,
           "grow records");
    check_payload(fixture, regions[i], 0);
    fill_payload(fixture, regions[i], i + 1);
  }
  VmArenaStats stats;
  expect(vm_arena_get_stats(fixture->arena, &stats), VM_ARENA_OK, "growth statistics");
  check((stats.allocations == GROWTH_REGIONS && stats.committed_pages == 240 &&
         stats.reserved_pages == 480 && stats.metadata_pages == 3) != 0,
        "multiple record slabs");
  for (size_t i = GROWTH_REGIONS; i > 0; --i) {
    check_payload(fixture, regions[i - 1], i);
    expect(vm_arena_free(fixture->arena, regions[i - 1]), VM_ARENA_OK, "reverse-order free");
  }
  check_empty(fixture, before);
  finish(fixture);
}

static void test_growth_failure(ArenaFixture* fixture) {
  uint64_t held[POOL_PAGES];
  size_t count = 0;
  VmArenaStats before;
  expect(vm_arena_get_stats(fixture->arena, &before), VM_ARENA_OK, "before growth OOM");
  while (count < POOL_PAGES && pmm_allocate(fixture->physical, &held[count]) == PMM_OK) {
    ++count;
  }
  for (size_t budget = 0; budget < 3; ++budget) {
    VmRegion region = {7, 9, 11, 13};
    expect(vm_arena_allocate(fixture->arena, (size_t)2 * PMM_PAGE_SIZE, &region),
           VM_ARENA_OUT_OF_MEMORY,
           "growth failure preserves live allocations");
    check((region.address == 7 && region.generation == 11) != 0, "growth OOM output unchanged");
    VmArenaStats after;
    expect(vm_arena_get_stats(fixture->arena, &after), VM_ARENA_OK, "after growth OOM");
    check((after.allocations == before.allocations &&
           after.metadata_pages == before.metadata_pages &&
           after.committed_pages == before.committed_pages &&
           after.reserved_pages == before.reserved_pages) != 0,
          "growth OOM accounting unchanged");
    check(free_pages(fixture) == budget, "growth OOM releases new slab and data");
    check(pmm_free(fixture->physical, held[--count]) == PMM_OK, "growth budget increase");
  }
  while (count > 0) {
    check(pmm_free(fixture->physical, held[--count]) == PMM_OK, "growth release held pages");
  }
}

static void test_rollback(ArenaFixture* fixture) {
  if (!initialize(fixture, ARENA_PAGES)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  uint64_t held[POOL_PAGES];
  size_t count = 0;
  while (count < POOL_PAGES && pmm_allocate(fixture->physical, &held[count]) == PMM_OK) {
    ++count;
  }
  VmArena* failed = NULL;
  expect(vm_arena_create(fixture->physical,
                         fixture->virtual_memory,
                         (uintptr_t)fixture->storage,
                         k_base + (UINT64_C(2048) * PMM_PAGE_SIZE),
                         UINT64_C(3) * PMM_PAGE_SIZE,
                         &failed),
         VM_ARENA_OUT_OF_MEMORY,
         "handle allocation OOM");
  check(failed == NULL, "OOM handle output unchanged");
  // One slab, four payload pages, three initial tables and one additional PT.
  for (size_t budget = 0; budget < 9; ++budget) {
    VmRegion region = {7, 9, 11, 13};
    expect(vm_arena_allocate(fixture->arena, (size_t)4 * PMM_PAGE_SIZE, &region),
           VM_ARENA_OUT_OF_MEMORY,
           "each metadata/data/table OOM point");
    check((region.address == 7 && region.size == 9 && region.generation == 11 &&
           region.owner == 13) != 0,
          "OOM ticket unchanged");
    check_empty(fixture, budget);
    check(pmm_free(fixture->physical, held[--count]) == PMM_OK, "increase allocation budget");
  }
  VmRegion region = {0};
  expect(vm_arena_allocate(fixture->arena, (size_t)4 * PMM_PAGE_SIZE, &region),
         VM_ARENA_OK,
         "retry with exact sufficient budget");
  check(region.generation == 1, "failed requests consume no generation");
  check_payload(fixture, region, 0);
  expect(vm_arena_free(fixture->arena, region), VM_ARENA_OK, "release after retry");
  while (count > 0) {
    check(pmm_free(fixture->physical, held[--count]) == PMM_OK, "release held pages");
  }
  check_empty(fixture, before);
  finish(fixture);
}

static size_t model_gap(const unsigned char* occupied, size_t pages) {
  size_t run = 0;
  for (size_t i = 0; i < MODEL_PAGES; ++i) {
    run = occupied[i] == 0 ? run + 1 : 0;
    if (run == pages + 2) {
      return i + 1 - run;
    }
  }
  return MODEL_PAGES;
}

static void check_model(const ArenaFixture* fixture, const unsigned char* occupied) {
  uint64_t reserved = 0;
  uint64_t committed = 0;
  for (size_t i = 0; i < MODEL_PAGES; ++i) {
    reserved += occupied[i] != 0 ? 1U : 0U;
    committed += occupied[i] == 2 ? 1U : 0U;
    VmmMapping mapping;
    check(vmm_query(fixture->virtual_memory, k_base + (i * PMM_PAGE_SIZE), &mapping) ==
              (occupied[i] == 2 ? VMM_OK : VMM_NOT_MAPPED),
          "model mapping presence");
  }
  VmArenaStats stats;
  expect(vm_arena_get_stats(fixture->arena, &stats), VM_ARENA_OK, "model statistics");
  check((stats.reserved_pages == reserved && stats.committed_pages == committed &&
         stats.allocations == (reserved - committed) / 2) != 0,
        "model accounting");
  check(pmm_check(fixture->physical) == PMM_OK, "model PMM audit");
}

static void test_model(ArenaFixture* fixture) {
  if (!initialize(fixture, MODEL_PAGES)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  unsigned char occupied[MODEL_PAGES] = {0};
  VmRegion slots[MODEL_SLOTS] = {{0}};
  uint32_t random = 0x9329a51U;
  for (size_t step = 0; step < 5000; ++step) {
    random = (random * 1664525U) + 1013904223U;
    size_t index = (random >> 8U) % MODEL_SLOTS;
    VmRegion* slot = &slots[index];
    if (slot->generation != 0) {
      check_payload(fixture, *slot, index + 1);
      expect(vm_arena_free(fixture->arena, *slot), VM_ARENA_OK, "model free");
      size_t start = (size_t)((slot->address - k_base) / PMM_PAGE_SIZE) - 1;
      for (size_t i = 0; i < (slot->size / PMM_PAGE_SIZE) + 2; ++i) {
        occupied[start + i] = 0;
      }
      slot->generation = 0;
    } else if (!model_allocate(fixture, occupied, 1 + ((random >> 16U) % 12), slot, index + 1)) {
      break;
    }
    if (step % 32 == 0) {
      check_model(fixture, occupied);
    }
  }
  check_model(fixture, occupied);
  for (size_t i = 0; i < MODEL_SLOTS; ++i) {
    if (slots[i].generation != 0) {
      check_payload(fixture, slots[i], i + 1);
      expect(vm_arena_free(fixture->arena, slots[i]), VM_ARENA_OK, "model final cleanup");
    }
  }
  check_empty(fixture, before);
  finish(fixture);
}

static bool model_allocate(const ArenaFixture* fixture,
                           unsigned char* occupied,
                           size_t pages,
                           VmRegion* slot,
                           uint64_t pattern) {
  size_t start = model_gap(occupied, pages);
  VmArenaStatus status = vm_arena_allocate(fixture->arena, pages * PMM_PAGE_SIZE, slot);
  VmArenaStatus expected = start == MODEL_PAGES ? VM_ARENA_NO_VIRTUAL_SPACE : VM_ARENA_OK;
  expect(status, expected, "model allocation");
  if (status != expected) {
    return false;
  }
  if (expected == VM_ARENA_NO_VIRTUAL_SPACE) {
    return true;
  }
  if (slot->address != k_base + ((start + 1) * PMM_PAGE_SIZE) ||
      slot->size != pages * PMM_PAGE_SIZE) {
    check(false, "independent first-fit model");
    return false;
  }
  occupied[start] = 1;
  occupied[start + pages + 1] = 1;
  for (size_t i = 1; i <= pages; ++i) {
    occupied[start + i] = 2;
  }
  check_payload(fixture, *slot, 0);
  fill_payload(fixture, *slot, pattern);
  return true;
}

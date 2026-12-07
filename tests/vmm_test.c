// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <malloc.h>

#include "../kernel/arch/x86_64/paging.h"
#include "lumira/kernel_image.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vmm.h"
#include "vm_arena_test.h"

enum {
  POOL_PAGES = 512,
  MODEL_SLOTS = 64
};
static int s_failures;
static uint64_t s_root;
static uint64_t s_flushes;
static uint64_t s_last_flush;
static uint64_t s_allocated_at_flush;
static unsigned int s_capabilities = 48;
static uint64_t s_pat = UINT64_C(0x0007040600070406);
static Pmm* s_observed_physical;
static const void* s_observed_storage;
static uint64_t s_remote_flushes;
static bool s_inject_accessed_dirty;
static const uint64_t k_window = UINT64_C(0xffffc00000000000);

typedef struct Fixture {
  void* storage;
  Pmm* physical;
  Vmm* virtual;
} Fixture;

typedef struct MappingModel {
  uint64_t physical;
  VmmAccess access;
  bool present;
} MappingModel;

typedef struct UserRootTrial {
  const void* storage;
  Vmm* kernel;
  Vmm* child;
  uint64_t address;
  uint64_t supervisor_leaf;
  unsigned int calls;
} UserRootTrial;

static void check(bool condition, const char* name);
static void expect(VmmStatus actual, VmmStatus expected, const char* name);
static bool initialize(Fixture* fixture, size_t pages);
static uint64_t free_pages(const Fixture* fixture);
static uint64_t raw_leaf(const Fixture* fixture, uint64_t address);
static uint64_t decode_leaf(const void* storage, uint64_t root, uint64_t address, bool user);
static void observe_shootdown(uint64_t root, uint64_t address);
static void test_map(Fixture* fixture);
static void test_mmio(Fixture* fixture);
static void
test_device_encoding(Fixture* fixture, uint64_t pat, uint64_t cache_bits, VmmMemoryType type);
static void test_rollback(Fixture* fixture);
static void test_creation_failure(Fixture* fixture);
static void test_model(Fixture* fixture);
static void test_active(Fixture* fixture);
static void test_user_roots(Fixture* fixture);
static void inspect_user_root(void* context);
static void test_user_copy(Fixture* fixture, Vmm* kernel);
static void check_user_copy(Vmm* user,
                            uint64_t second,
                            unsigned char* first_alias,
                            unsigned char* second_alias,
                            uint64_t physical);
static void test_image(void);
static void make_headers(unsigned char* headers);
static void store_le(unsigned char* bytes, size_t size, uint64_t value);
static void check_model(const Fixture* fixture, const MappingModel* model);

int main(void) {
  Fixture fixture = {.storage = _aligned_malloc((size_t)POOL_PAGES * PMM_PAGE_SIZE, PMM_PAGE_SIZE)};
  if (fixture.storage == NULL) {
    return 1;
  }
  test_map(&fixture);
  test_mmio(&fixture);
  test_rollback(&fixture);
  test_creation_failure(&fixture);
  test_model(&fixture);
  test_image();
  s_failures += vm_arena_tests();
  test_active(&fixture);  // Simulated hardware, no privileged instruction on host.
  test_user_roots(&fixture);
  _aligned_free(fixture.storage);
  printf("virtual memory: %s (paging, user roots and copies, UC MMIO, rollback, 10000 model "
         "operations, PE "
         "layout)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

unsigned int x64_paging_capabilities(void) {
  return s_capabilities;
}

uint64_t x64_paging_pat(void) {
  return s_pat;
}

uint64_t x64_paging_root(void) {
  return s_root;
}

void x64_paging_switch(uint64_t root) {
  s_root = root;
}

void x64_paging_invalidate(uint64_t address) {
  ++s_flushes;
  s_last_flush = address;
  PmmStats stats;
  if (pmm_get_stats(s_observed_physical, &stats) == PMM_OK) {
    s_allocated_at_flush = stats.allocated_pages;
  } else {
    check(false, "invalid PMM at TLB invalidation");
  }
}

uint64_t x64_paging_compare_exchange(volatile uint64_t* slot, uint64_t expected, uint64_t desired) {
  if (s_inject_accessed_dirty) {
    *slot = *slot | 0x60U;
    s_inject_accessed_dirty = false;
  }
  uint64_t previous = *slot;
  if (previous == expected) {
    *slot = desired;
  }
  return previous;
}

static void check(bool condition, const char* name) {
  if (!condition) {
    fprintf_s(stderr, "%s: failed\n", name);
    ++s_failures;
  }
}

static void expect(VmmStatus actual, VmmStatus expected, const char* name) {
  if (actual != expected) {
    fprintf_s(stderr, "%s: expected %d, received %d\n", name, (int)expected, (int)actual);
    ++s_failures;
  }
}

static bool initialize(Fixture* fixture, size_t pages) {
  MemoryRange range = {0, pages * PMM_PAGE_SIZE, MEMORY_USABLE};
  fixture->physical = NULL;
  fixture->virtual = NULL;
  if (pmm_initialize(&range, 1, fixture->storage, PMM_PAGE_SIZE, 0, &fixture->physical) != PMM_OK) {
    check(false, "fixture PMM initialization");
    return false;
  }
  return true;
}

static uint64_t free_pages(const Fixture* fixture) {
  PmmStats stats = {0};
  check(pmm_get_stats(fixture->physical, &stats) == PMM_OK, "fixture statistics");
  check(pmm_check(fixture->physical) == PMM_OK, "physical accounting");
  return stats.free_pages;
}

// Independent four-level decoder, intentionally not using vmm_query.
static uint64_t raw_leaf(const Fixture* fixture, uint64_t address) {
  VmmStats stats;
  if (vmm_get_stats(fixture->virtual, &stats) != VMM_OK) {
    check(false, "VMM statistics for independent walker");
    return 0;
  }
  return decode_leaf(fixture->storage, stats.root_physical, address, false);
}

static uint64_t decode_leaf(const void* storage, uint64_t root, uint64_t address, bool user) {
  uint64_t physical = root;
  for (unsigned int shift = 39; shift >= 12; shift -= 9) {
    if (physical >= (uint64_t)POOL_PAGES * PMM_PAGE_SIZE) {
      check(false, "table escaped physical pool");
      return 0;
    }
    const uint64_t* table = (const uint64_t*)((const unsigned char*)storage + physical);
    uint64_t entry = table[(address >> shift) % 512];
    if ((entry & 1U) == 0 || shift == 12) {
      return entry;
    }
    check((entry & 0xfffU) == (user ? 7U : 3U), "expected RW/U privilege at each ancestor");
    physical = entry & UINT64_C(0x0000fffffffff000);
  }
  return 0;
}

static void test_map(Fixture* fixture) {
  if (!initialize(fixture, POOL_PAGES)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
         VMM_OK,
         "create");
  if (fixture->virtual == NULL) {
    return;
  }
  static const uint64_t k_addresses[] = {0,
                                         0x1ff000,
                                         0x200000,
                                         0x3ffff000,
                                         0x40000000,
                                         UINT64_C(0x7ffffffff000),
                                         UINT64_C(0xffff800000000000),
                                         UINT64_C(0xfffffffffffff000)};
  for (size_t i = 0; i < sizeof k_addresses / sizeof k_addresses[0]; ++i) {
    uint64_t physical = UINT64_C(0x100000000) + (i * PMM_PAGE_SIZE);
    expect(vmm_map(fixture->virtual, k_addresses[i], physical, VMM_READ_WRITE),
           VMM_OK,
           "boundary map");
    check(raw_leaf(fixture, k_addresses[i]) == (physical | UINT64_C(0x8000000000000003)),
          "raw RW/NX entry");
    VmmMapping mapping;
    expect(vmm_query(fixture->virtual, k_addresses[i] + 15, &mapping), VMM_OK, "query byte offset");
    check((mapping.physical == physical + 15 && mapping.access == VMM_READ_WRITE) != 0,
          "query result");
  }
  uint64_t after_maps = free_pages(fixture);
  expect(vmm_map(fixture->virtual, 0, 0, VMM_READ_ONLY), VMM_ALREADY_MAPPED, "no overwrite");
  expect(vmm_map(fixture->virtual, UINT64_C(0x800000000000), 0, VMM_READ_ONLY),
         VMM_INVALID_ARGUMENT,
         "noncanonical low");
  expect(vmm_map(fixture->virtual, UINT64_C(0xffff7ffffffff000), 0, VMM_READ_ONLY),
         VMM_INVALID_ARGUMENT,
         "noncanonical high");
  expect(vmm_map(fixture->virtual, 4097, 0, VMM_READ_ONLY),
         VMM_INVALID_ARGUMENT,
         "unaligned virtual");
  expect(vmm_map(fixture->virtual, 4096, 1, VMM_READ_ONLY),
         VMM_INVALID_ARGUMENT,
         "unaligned physical");
  expect(vmm_map(fixture->virtual, 4096, UINT64_C(1) << 48U, VMM_READ_ONLY),
         VMM_INVALID_ARGUMENT,
         "MAXPHYADDR");
  expect(vmm_map(fixture->virtual, 4096, 0, (VmmAccess)99), VMM_INVALID_ARGUMENT, "invalid access");
  check(free_pages(fixture) == after_maps, "rejected operations do not allocate");
  expect(vmm_protect(fixture->virtual, 0, VMM_READ_EXECUTE), VMM_OK, "RX protection");
  check(raw_leaf(fixture, 0) == UINT64_C(0x100000001), "RX raw entry");
  expect(vmm_protect(fixture->virtual, 0, VMM_READ_ONLY), VMM_OK, "RO protection");
  check(raw_leaf(fixture, 0) == UINT64_C(0x8000000100000001), "RO NX raw entry");
  VmmMapping sentinel = {123, VMM_READ_EXECUTE, VMM_WRITE_BACK, false};
  expect(vmm_query(fixture->virtual, 4096, &sentinel), VMM_NOT_MAPPED, "absent query");
  check((sentinel.physical == 123 && sentinel.access == VMM_READ_EXECUTE) != 0,
        "failed query output unchanged");
  expect(vmm_unmap(fixture->virtual, 4096), VMM_NOT_MAPPED, "absent unmap");
  expect(vmm_protect(fixture->virtual, 4096, VMM_READ_ONLY), VMM_NOT_MAPPED, "absent protect");
  expect(vmm_destroy(fixture->virtual), VMM_OK, "destroy populated inactive root");
  check(free_pages(fixture) == before, "destroy releases every table and handle");
  check(s_flushes == 0, "inactive roots do not invalidate current TLB");
}

static void test_mmio(Fixture* fixture) {
  uint64_t saved = s_pat;
  test_device_encoding(fixture, saved, 0x18, VMM_UNCACHEABLE);
  test_device_encoding(fixture, UINT64_C(0x0606000606060606), 0x88, VMM_UNCACHEABLE);
  test_device_encoding(fixture, UINT64_C(0x0000010500070406), 0x88, VMM_WRITE_COMBINING);
  if (initialize(fixture, POOL_PAGES)) {
    uint64_t before = free_pages(fixture);
    s_pat = 0;
    expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
           VMM_UNSUPPORTED,
           "PAT absent");
    check((fixture->virtual == NULL && free_pages(fixture) == before) != 0,
          "unsupported PAT leaves output and resources unchanged");
    s_pat = UINT64_C(0x0606060606060606);
    expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
           VMM_OK,
           "PAT supports WB only");
    if (fixture->virtual != NULL) {
      expect(vmm_map_mmio(fixture->virtual, k_window, 0xfee00000U),
             VMM_UNSUPPORTED,
             "reject device mapping without strong UC");
      expect(vmm_map_framebuffer(fixture->virtual, k_window, 0xfee00000U),
             VMM_UNSUPPORTED,
             "reject framebuffer mapping without WC");
      check(raw_leaf(fixture, k_window) == 0, "unsupported mapping has no leaf");
      expect(vmm_destroy(fixture->virtual), VMM_OK, "destroy WB-only address space");
      check(free_pages(fixture) == before, "unsupported cache mapping does not leak");
    }
  }
  s_pat = saved;
}

static void
test_device_encoding(Fixture* fixture, uint64_t pat, uint64_t cache_bits, VmmMemoryType type) {
  if (!initialize(fixture, POOL_PAGES)) {
    return;
  }
  uint64_t before = free_pages(fixture);
  s_pat = pat;
  expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
         VMM_OK,
         "create MMIO address space");
  if (fixture->virtual == NULL) {
    return;
  }
  uint64_t device = UINT64_C(0xfee00000);  // Synthetic device address, never dereferenced.
  VmmStatus status = type == VMM_UNCACHEABLE
                         ? vmm_map_mmio(fixture->virtual, k_window, device)
                         : vmm_map_framebuffer(fixture->virtual, k_window, device);
  expect(status, VMM_OK, "map device page with requested cache policy");
  uint64_t expected = device | cache_bits | 3U | (UINT64_C(1) << 63U);
  check(raw_leaf(fixture, k_window) == expected, "independent cache/NX/RW leaf bits");
  VmmMapping mapping = {0};
  expect(vmm_query(fixture->virtual, k_window + 27, &mapping), VMM_OK, "query device page");
  check((mapping.physical == device + 27 && mapping.access == VMM_READ_WRITE &&
         mapping.type == type) != 0,
        "device type and byte offset");
  expect(vmm_map(fixture->virtual, k_window, device, VMM_READ_WRITE),
         VMM_ALREADY_MAPPED,
         "ordinary map cannot replace MMIO");
  expect(vmm_protect(fixture->virtual, k_window, VMM_READ_EXECUTE),
         VMM_UNSUPPORTED,
         "device memory cannot execute");
  expect(vmm_protect(fixture->virtual, k_window, VMM_READ_WRITE), VMM_OK, "retain protection");
  check(raw_leaf(fixture, k_window) == expected, "protect preserves memory type");
  expect(vmm_unmap(fixture->virtual, k_window), VMM_OK, "unmap device without freeing it");
  expect(vmm_destroy(fixture->virtual), VMM_OK, "destroy MMIO address space");
  check(free_pages(fixture) == before, "device table pages returned");
}

static void test_rollback(Fixture* fixture) {
  for (size_t available = 0; available < 3; ++available) {
    if (!initialize(fixture, POOL_PAGES)) {
      return;
    }
    expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
           VMM_OK,
           "rollback create");
    if (fixture->virtual == NULL) {
      return;
    }
    uint64_t held[POOL_PAGES];
    size_t count = 0;
    while (count < POOL_PAGES && pmm_allocate(fixture->physical, &held[count]) == PMM_OK) {
      ++count;
    }
    for (size_t i = 0; i < available; ++i) {
      check(pmm_free(fixture->physical, held[--count]) == PMM_OK, "release budget page");
    }
    expect(vmm_map(fixture->virtual, k_window, 0, VMM_READ_WRITE),
           VMM_OUT_OF_MEMORY,
           "fail each branch allocation");
    check(free_pages(fixture) == available, "rollback restores PMM budget");
    check(raw_leaf(fixture, k_window) == 0, "failed branch never published");
    VmmStats stats;
    expect(vmm_get_stats(fixture->virtual, &stats), VMM_OK, "rollback stats");
    check((stats.table_pages == 1 && stats.mapped_pages == 0) != 0, "rollback tree accounting");
    while (count > 0) {
      check(pmm_free(fixture->physical, held[--count]) == PMM_OK, "release held pages");
    }
    expect(vmm_map(fixture->virtual, k_window, 0, VMM_READ_WRITE),
           VMM_OK,
           "retry after allocation failure");
    expect(vmm_unmap(fixture->virtual, k_window), VMM_OK, "remove only leaf and ancestors");
    expect(vmm_destroy(fixture->virtual), VMM_OK, "rollback fixture destroy");
    check(free_pages(fixture) == POOL_PAGES - 1, "rollback fixture no leak");
  }
}

static void test_creation_failure(Fixture* fixture) {
  for (size_t pages = 1; pages <= 2; ++pages) {
    if (!initialize(fixture, pages)) {
      return;
    }
    expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
           VMM_OUT_OF_MEMORY,
           "creation rollback");
    check(fixture->virtual == NULL, "creation output unchanged");
    check(free_pages(fixture) == pages - 1, "creation rollback frees handle");
  }
  expect(vmm_create(NULL, 0, 48, &fixture->virtual),
         VMM_INVALID_ARGUMENT,
         "null physical allocator");
  expect(vmm_create(fixture->physical, 1, 48, &fixture->virtual),
         VMM_INVALID_ARGUMENT,
         "unaligned direct map");
  expect(vmm_create(fixture->physical, 0, 53, &fixture->virtual),
         VMM_INVALID_ARGUMENT,
         "invalid physical width");
  expect(vmm_destroy(NULL), VMM_INVALID_ARGUMENT, "null handle");
}

static void test_model(Fixture* fixture) {
  if (!initialize(fixture, POOL_PAGES)) {
    return;
  }
  expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
         VMM_OK,
         "model create");
  if (fixture->virtual == NULL) {
    return;
  }
  MappingModel model[MODEL_SLOTS] = {{.present = false}};
  uint32_t random = 0x74123U;
  for (size_t step = 0; step < 10000; ++step) {
    random = (random * 1664525U) + 1013904223U;
    size_t index = (random >> 8U) % MODEL_SLOTS;
    uint64_t address = k_window + (index * UINT64_C(0x200000));
    MappingModel* item = &model[index];
    VmmAccess access = (VmmAccess)((random >> 16U) % 3);
    if (random % 3 == 0) {
      uint64_t physical = (uint64_t)(random >> 8U) * PMM_PAGE_SIZE;
      expect(vmm_map(fixture->virtual, address, physical, access),
             item->present ? VMM_ALREADY_MAPPED : VMM_OK,
             "model map");
      if (!item->present) {
        *item = (MappingModel){.physical = physical, .access = access, .present = true};
      }
    } else if (random % 3 == 1) {
      expect(vmm_protect(fixture->virtual, address, access),
             item->present ? VMM_OK : VMM_NOT_MAPPED,
             "model protect");
      if (item->present) {
        item->access = access;
      }
    } else {
      expect(vmm_unmap(fixture->virtual, address),
             item->present ? VMM_OK : VMM_NOT_MAPPED,
             "model unmap");
      item->present = false;
    }
    if (step % 64 == 0) {
      check_model(fixture, model);
    }
  }
  check_model(fixture, model);
  expect(vmm_destroy(fixture->virtual), VMM_OK, "model destroy");
  check(free_pages(fixture) == POOL_PAGES - 1, "model no leak");
}

static void check_model(const Fixture* fixture, const MappingModel* model) {
  uint64_t count = 0;
  for (size_t i = 0; i < MODEL_SLOTS; ++i) {
    uint64_t address = k_window + (i * UINT64_C(0x200000));
    VmmMapping mapping;
    expect(vmm_query(fixture->virtual, address, &mapping),
           model[i].present ? VMM_OK : VMM_NOT_MAPPED,
           "model query");
    if (model[i].present) {
      check((mapping.physical == model[i].physical && mapping.access == model[i].access &&
             mapping.type == VMM_WRITE_BACK) != 0,
            "model translation");
      uint64_t expected = model[i].physical | 1U;
      expected |= model[i].access == VMM_READ_EXECUTE ? 0 : UINT64_C(1) << 63U;
      expected |= model[i].access == VMM_READ_WRITE ? 2U : 0U;
      check(raw_leaf(fixture, address) == expected, "model independent page-table decoding");
      ++count;
    } else {
      check(raw_leaf(fixture, address) == 0, "model absent raw entry");
    }
  }
  VmmStats stats;
  expect(vmm_get_stats(fixture->virtual, &stats), VMM_OK, "model counters");
  check(stats.mapped_pages == count, "model mapped count");
  check(pmm_check(fixture->physical) == PMM_OK, "model physical consistency");
}

static void test_active(Fixture* fixture) {
  if (!initialize(fixture, POOL_PAGES)) {
    return;
  }
  s_observed_physical = fixture->physical;
  s_observed_storage = fixture->storage;
  expect(vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &fixture->virtual),
         VMM_OK,
         "active create");
  if (fixture->virtual == NULL) {
    return;
  }
  expect(vmm_bind_shootdown(fixture->virtual, observe_shootdown),
         VMM_INVALID_ARGUMENT,
         "reject binding on an inactive root");
  s_capabilities = 0;
  expect(vmm_activate(fixture->virtual), VMM_UNSUPPORTED, "unsupported CPU rejected");
  s_capabilities = 48;
  s_pat ^= UINT64_C(1) << 8U;
  expect(vmm_activate(fixture->virtual), VMM_UNSUPPORTED, "reject PAT change before activation");
  s_pat ^= UINT64_C(1) << 8U;
  expect(vmm_activate(fixture->virtual), VMM_OK, "activate via simulated hardware");
  expect(vmm_activate(fixture->virtual), VMM_ACTIVE, "reject second activation");
  expect(vmm_destroy(fixture->virtual), VMM_ACTIVE, "reject active destruction");
  expect(vmm_bind_shootdown(fixture->virtual, NULL), VMM_INVALID_ARGUMENT, "reject empty binding");
  expect(vmm_bind_shootdown(fixture->virtual, observe_shootdown), VMM_OK, "bind active root");
  expect(vmm_bind_shootdown(fixture->virtual, observe_shootdown), VMM_ACTIVE, "bind only once");
  expect(vmm_map(fixture->virtual, k_window, 0, VMM_READ_WRITE), VMM_OK, "active map");
  check(s_remote_flushes == 0, "new mapping needs no remote invalidation");
  s_inject_accessed_dirty = true;
  expect(vmm_protect(fixture->virtual, k_window, VMM_READ_ONLY), VMM_OK, "active protect");
  expect(vmm_unmap(fixture->virtual, k_window), VMM_OK, "active unmap");
  check((s_flushes == 3 && s_last_flush == k_window) != 0, "each active mutation flushes locally");
  check(s_remote_flushes == 2, "protect and unmap wait for remote invalidation");
  PmmStats stats;
  check(pmm_get_stats(fixture->physical, &stats) == PMM_OK, "active physical count");
  check(stats.allocated_pages + 3 == s_allocated_at_flush, "flush precedes table reuse");
}

static void test_user_roots(Fixture* fixture) {
  if (!initialize(fixture, POOL_PAGES)) {
    return;
  }
  s_observed_physical = fixture->physical;
  Vmm* kernel;
  if (vmm_create(fixture->physical, (uintptr_t)fixture->storage, 48, &kernel) != VMM_OK) {
    check(false, "create user-test kernel root");
    return;
  }
  Vmm* refused = kernel;
  expect(vmm_create_user(kernel, &refused), VMM_INVALID_ARGUMENT, "reject inactive parent");
  check(refused == kernel, "failed child creation preserves output");
  uint64_t low = UINT64_C(0x700000);
  expect(vmm_map(kernel, k_window, 0x1000, VMM_READ_ONLY), VMM_OK, "supervisor high half");
  expect(vmm_map(kernel, low, 0x2000, VMM_READ_ONLY), VMM_OK, "parent-only low half");
  expect(vmm_activate(kernel), VMM_OK, "select parent root");
  uint64_t original_root = s_root;
  uint64_t available = free_pages(fixture);

  Vmm* first;
  Vmm* second;
  if (vmm_create_user(kernel, &first) != VMM_OK || vmm_create_user(kernel, &second) != VMM_OK) {
    check(false, "create independent children");
    return;
  }
  expect(vmm_create_user(first, &refused), VMM_INVALID_ARGUMENT, "reject child as root parent");
  expect(vmm_activate(first), VMM_INVALID_ARGUMENT, "reject permanent child activation");
  expect(vmm_map(first, 0, 0x3000, VMM_READ_WRITE), VMM_INVALID_ARGUMENT, "user page zero");
  expect(vmm_map_mmio(first, low, 0x3000), VMM_INVALID_ARGUMENT, "reject user MMIO");
  expect(vmm_protect(first, k_window, VMM_READ_WRITE), VMM_INVALID_ARGUMENT, "read-only borrowing");
  expect(vmm_unmap(first, k_window), VMM_INVALID_ARGUMENT, "cannot detach kernel table");
  expect(vmm_map(kernel, low + PMM_PAGE_SIZE, 0x4000, VMM_READ_ONLY),
         VMM_OK,
         "dormant child leaves parent mutable");

  VmmMapping mapping = {0};
  expect(vmm_query(first, low, &mapping), VMM_NOT_MAPPED, "parent low half is not borrowed");
  expect(vmm_map(first, low, 0x3000, VMM_READ_WRITE), VMM_OK, "first private page");
  expect(vmm_map(second, low, 0x4000, VMM_READ_EXECUTE), VMM_OK, "second private page");
  expect(vmm_protect(first, low, VMM_READ_ONLY), VMM_OK, "protect user page");
  expect(vmm_query(first, low, &mapping), VMM_OK, "query first page");
  check((mapping.user && mapping.access == VMM_READ_ONLY && mapping.physical == 0x3000) != 0,
        "protection retains user permission");
  expect(vmm_query(second, low, &mapping), VMM_OK, "query second page");
  check((mapping.user && mapping.access == VMM_READ_EXECUTE && mapping.physical == 0x4000) != 0,
        "same address, other owned tree");
  VmmStats stats = {0};
  expect(vmm_get_stats(second, &stats), VMM_OK, "child table accounting");
  check((stats.root_physical != original_root && stats.table_pages == 4 &&
         decode_leaf(fixture->storage, stats.root_physical, low, true) == 0x4005 &&
         decode_leaf(fixture->storage, stats.root_physical, k_window, false) == 0) != 0,
        "distinct root, user flags at all private levels and no dormant borrowing");

  UserRootTrial trial = {.storage = fixture->storage,
                         .kernel = kernel,
                         .child = first,
                         .address = low,
                         .supervisor_leaf = UINT64_C(0x8000000000001001)};
  expect(vmm_with_user_root(first, inspect_user_root, &trial), VMM_OK, "scope child activation");
  check((trial.calls == 1 && s_root == original_root) != 0, "parent CR3 is restored");
  expect(vmm_get_stats(first, &stats), VMM_OK, "child inactive after scope");
  check((!stats.active &&
         decode_leaf(fixture->storage, stats.root_physical, k_window, false) == 0) != 0,
        "all borrowed root slots are cleared after scope");
  expect(vmm_destroy(first), VMM_OK, "free first child's private tables");
  expect(vmm_unmap(kernel, k_window), VMM_OK, "parent can free the table with a dormant child");
  expect(vmm_query(second, k_window, &mapping), VMM_NOT_MAPPED, "dormant view follows parent");
  expect(vmm_map(kernel, k_window, 0x5000, VMM_READ_ONLY), VMM_OK, "republish supervisor page");
  expect(vmm_query(second, k_window, &mapping), VMM_OK, "dormant view sees current parent");
  check((!mapping.user && mapping.access == VMM_READ_ONLY && mapping.physical == 0x5000) != 0,
        "borrowed leaf still supervisor and read only");
  trial.child = second;
  trial.supervisor_leaf = UINT64_C(0x8000000000005001);
  expect(vmm_with_user_root(second, inspect_user_root, &trial), VMM_OK, "borrow fresh parent map");
  expect(vmm_destroy(second), VMM_OK, "free last child's private tables");
  check(free_pages(fixture) == available, "child ownership fully reclaimed");
  expect(vmm_unmap(kernel, k_window), VMM_OK, "parent still owns the borrowed mapping");
  expect(vmm_unmap(kernel, low), VMM_OK, "parent low half remained owned");
  test_user_copy(fixture, kernel);
}

static void inspect_user_root(void* context) {
  UserRootTrial* trial = context;
  VmmStats stats = {0};
  ++trial->calls;
  expect(vmm_get_stats(trial->child, &stats), VMM_OK, "read active child stats");
  check((stats.active && s_root == stats.root_physical) != 0, "child is loaded for callback");
  check(decode_leaf(trial->storage, s_root, k_window, false) == trial->supervisor_leaf,
        "active child borrows supervisor page with exact permissions");
  expect(vmm_unmap(trial->child, trial->address), VMM_ACTIVE, "active child cannot mutate");
  expect(vmm_destroy(trial->child), VMM_ACTIVE, "active child cannot be destroyed");
  unsigned char byte = 0;
  expect(vmm_copy_from_user(trial->child, &byte, trial->address, 1),
         VMM_ACTIVE,
         "copy requires the installed kernel root");
  expect(vmm_unmap(trial->kernel, k_window), VMM_ACTIVE, "live parent remains frozen");
  expect(vmm_with_user_root(trial->child, inspect_user_root, trial),
         VMM_ACTIVE,
         "reject recursive root scope");
}

static void observe_shootdown(uint64_t root, uint64_t address) {
  ++s_remote_flushes;
  check((root == s_root && address == k_window && s_flushes == s_remote_flushes + 1 &&
         s_last_flush == address) != 0,
        "shootdown addresses the active root and follows local invalidation");
  uint64_t expected = s_remote_flushes == 1 ? UINT64_C(0x8000000000000061) : 0;
  check(decode_leaf(s_observed_storage, root, address, false) == expected,
        "new permissions preserve hardware A/D; detached tables stay unpublished");
  PmmStats stats = {0};
  check(pmm_get_stats(s_observed_physical, &stats) == PMM_OK, "PMM at remote invalidation");
  check(stats.allocated_pages == s_allocated_at_flush, "tables stay owned until remote completion");
}

static void store_le(unsigned char* bytes, size_t size, uint64_t value) {
  for (size_t i = 0; i < size; ++i) {
    bytes[i] = (unsigned char)(value & 0xffU);
    value >>= 8U;
  }
}

static void make_headers(unsigned char* headers) {
  for (size_t i = 0; i < KERNEL_IMAGE_HEADER_BYTES; ++i) {
    headers[i] = 0;
  }
  store_le(headers, 2, 0x5a4d);
  store_le(headers + 0x3c, 4, 64);
  store_le(headers + 64, 4, 0x4550);
  store_le(headers + 68, 2, 0x8664);
  store_le(headers + 70, 2, 2);
  store_le(headers + 84, 2, 240);
  unsigned char* optional = headers + 88;
  store_le(optional, 2, 0x20b);
  store_le(optional + 16, 4, 4096);
  store_le(optional + 24, 8, UINT64_C(0xffffffff80000000));
  store_le(optional + 32, 4, 4096);
  store_le(optional + 56, 4, 16384);
  store_le(optional + 60, 4, 512);
  store_le(optional + 68, 2, 1);
  unsigned char* section = optional + 240;
  store_le(section + 8, 4, 4096);
  store_le(section + 12, 4, 4096);
  store_le(section + 36, 4, 0x60000000);
  store_le(section + 48, 4, 4097);
  store_le(section + 52, 4, 8192);
  store_le(section + 76, 4, 0xc0000000);
}

static void test_user_copy(Fixture* fixture, Vmm* kernel) {
  uint64_t available = free_pages(fixture);
  const uint64_t address = UINT64_C(0x480000);
  Vmm* user;
  uint64_t first;
  uint64_t gap;
  uint64_t second;
  if (vmm_create_user(kernel, &user) != VMM_OK ||
      pmm_allocate(fixture->physical, &first) != PMM_OK ||
      pmm_allocate(fixture->physical, &gap) != PMM_OK ||
      pmm_allocate(fixture->physical, &second) != PMM_OK) {
    check(false, "allocate independent user-copy pages");
    return;
  }
  unsigned char* first_alias = (unsigned char*)fixture->storage + first;
  unsigned char* second_alias = (unsigned char*)fixture->storage + second;
  unsigned char* gap_alias = (unsigned char*)fixture->storage + gap;
  *gap_alias = 0x7b;
  check(first + PMM_PAGE_SIZE != second, "adjacent user pages have disjoint physical runs");
  expect(vmm_map(kernel, (uintptr_t)first_alias, first, VMM_READ_WRITE), VMM_OK, "first RAM alias");
  expect(vmm_map(kernel, (uintptr_t)second_alias, second, VMM_READ_WRITE),
         VMM_OK,
         "second RAM alias");
  expect(vmm_map(user, address, first, VMM_READ_WRITE), VMM_OK, "first user page");
  check_user_copy(user, address + PMM_PAGE_SIZE, first_alias, second_alias, second);
  check(*gap_alias == 0x7b, "copy-out leaves the intervening physical page intact");

  expect(vmm_unmap(kernel, (uintptr_t)second_alias), VMM_OK, "remove backing RAM alias");
  unsigned char byte = 0;
  expect(vmm_copy_from_user(user, &byte, address + PMM_PAGE_SIZE, 1),
         VMM_CORRUPT,
         "missing alias is an invariant failure");
  expect(vmm_unmap(kernel, (uintptr_t)first_alias), VMM_OK, "release first alias");
  expect(vmm_destroy(user), VMM_OK, "release test user tables");
  check(pmm_free(fixture->physical, first) == PMM_OK, "release first data page");
  check(pmm_free(fixture->physical, second) == PMM_OK, "release second data page");
  check(pmm_free(fixture->physical, gap) == PMM_OK, "release intervening page");
  check(free_pages(fixture) == available, "copy and validation allocate no persistent resources");
}

static void check_user_copy(Vmm* user,
                            uint64_t second,
                            unsigned char* first_alias,
                            unsigned char* second_alias,
                            uint64_t physical) {
  const uint64_t start = second - 1;
  unsigned char* end = &first_alias[PMM_PAGE_SIZE - 1];
  *end = 0xa5;
  second_alias[0] = 0x5a;
  unsigned char result[2] = {1, 2};
  expect(vmm_copy_from_user(user, result, start, sizeof result),
         VMM_NOT_MAPPED,
         "reject copy-in across an unmapped tail");
  check((result[0] == 1 && result[1] == 2) != 0, "unmapped copy-in preserves the whole output");
  expect(vmm_copy_to_user(user, start, result, sizeof result),
         VMM_NOT_MAPPED,
         "reject copy-out across an unmapped tail");
  check(*end == 0xa5, "unmapped tail cannot cause a partial write");

  expect(vmm_map(user, second, physical, VMM_READ_ONLY), VMM_OK, "map read-only tail");
  expect(vmm_copy_from_user(user, result, start, sizeof result),
         VMM_OK,
         "copy across two user pages");
  check((result[0] == 0xa5 && result[1] == 0x5a) != 0, "copy-in preserves byte order");
  const unsigned char update[] = {3, 4};
  expect(vmm_copy_to_user(user, start, update, sizeof update),
         VMM_ACCESS_DENIED,
         "reject copy-out to a read-only tail");
  check((*end == 0xa5 && second_alias[0] == 0x5a) != 0, "read-only tail preserves both pages");
  expect(vmm_protect(user, second, VMM_READ_WRITE), VMM_OK, "enable copy-out to tail");
  expect(vmm_copy_to_user(user, start, update, sizeof update), VMM_OK, "copy-out crosses pages");
  check((*end == 3 && second_alias[0] == 4) != 0, "copy-out writes both page fragments");

  expect(vmm_copy_from_user(user, result, UINT64_C(0x00007fffffffffff), sizeof result),
         VMM_INVALID_ARGUMENT,
         "reject range crossing the user ceiling");
  expect(vmm_copy_to_user(user, UINT64_MAX, update, sizeof update),
         VMM_INVALID_ARGUMENT,
         "reject wrapping high address");
  expect(vmm_copy_from_user(user, result, start, PMM_PAGE_SIZE + 1U),
         VMM_INVALID_ARGUMENT,
         "reject oversized copy before touching kernel buffer");
}

static void test_image(void) {
  unsigned char headers[KERNEL_IMAGE_HEADER_BYTES];
  make_headers(headers);
  KernelImage image;
  check(kernel_image_layout(headers, sizeof headers, &image), "valid kernel image");
  check((image.region_count == 3 && image.size == 16384 &&
         image.regions[0].access == VMM_READ_ONLY && image.regions[1].access == VMM_READ_EXECUTE &&
         image.regions[2].access == VMM_READ_WRITE && image.regions[2].size == 8192) != 0,
        "section permissions and zero-tail rounding");
  for (size_t size = 0; size < 408; ++size) {
    image.size = 123;
    check((!kernel_image_layout(headers, size, &image)) != 0, "truncated headers rejected");
    check(image.size == 123, "truncated output unchanged");
  }
  static const size_t k_offsets[] = {0,
                                     0x3c,
                                     64,
                                     68,
                                     70,
                                     84,
                                     88,
                                     88 + 24,
                                     88 + 32,
                                     88 + 56,
                                     88 + 60,
                                     88 + 68,
                                     328 + 12,
                                     328 + 36,
                                     368 + 8,
                                     368 + 12};
  for (size_t i = 0; i < sizeof k_offsets / sizeof k_offsets[0]; ++i) {
    make_headers(headers);
    store_le(headers + k_offsets[i], 4, UINT32_MAX);
    image.size = 123;
    check((!kernel_image_layout(headers, sizeof headers, &image)) != 0,
          "invalid PE field rejected");
    check(image.size == 123, "invalid PE output unchanged");
  }
  make_headers(headers);
  store_le(headers + 88 + 16, 4, 8192);
  check((!kernel_image_layout(headers, sizeof headers, &image)) != 0,
        "entry in nonexecutable data rejected");
}

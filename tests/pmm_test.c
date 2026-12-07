// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <malloc.h>

#include "lumira/memory_map.h"
#include "lumira/pmm.h"

enum {
  STORAGE_BYTES = 65536,
  MODEL_PAGES = 145,
  METADATA_INDEX = 2
};
static int s_failures;
static const uint64_t k_high_base = UINT64_C(0x100000000);

typedef struct PageModel {
  bool allocated[MODEL_PAGES];
  uint64_t active;
} PageModel;

static void expect(PmmStatus actual, PmmStatus expected, const char* name);
static void check(bool condition, const char* name);
static void test_invalid_inputs(void* storage);
static void test_exhaustion(void* storage);
static void test_word_boundaries(void* storage);
static void test_model(void* storage);
static void test_multiple_metadata_pages(void* storage);
static Pmm* make_fixture(void* storage);
static uint64_t model_physical(size_t index);
static size_t model_index(uint64_t physical);
static void check_stats(Pmm* pmm, uint64_t allocated, uint64_t total);
static void fill_storage(void* storage, size_t capacity);
static bool model_allocate(Pmm* pmm, PageModel* model);
static void model_release(Pmm* pmm, PageModel* model, size_t index);

int main(void) {
  void* storage = _aligned_malloc(STORAGE_BYTES, PMM_PAGE_SIZE);
  if (storage == NULL) {
    fputs("Unable to allocate PMM test storage\n", stderr);
    return 1;
  }
  test_invalid_inputs(storage);
  test_exhaustion(storage);
  test_word_boundaries(storage);
  test_model(storage);
  test_multiple_metadata_pages(storage);
  _aligned_free(storage);
  printf(
      "physical page allocator: %s (exhaustion, holes, >4GiB, ownership, 30000 model operations)\n",
      s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void expect(PmmStatus actual, PmmStatus expected, const char* name) {
  if (actual != expected) {
    fprintf_s(stderr, "%s: expected %d, received %d\n", name, (int)expected, (int)actual);
    ++s_failures;
  }
}

static void check(bool condition, const char* name) {
  if (!condition) {
    fprintf_s(stderr, "%s: failed\n", name);
    ++s_failures;
  }
}

static Pmm* make_fixture(void* storage) {
  MemoryRange ranges[] = {{0, UINT64_C(80) * PMM_PAGE_SIZE, MEMORY_USABLE},
                          {0x100000, 1, MEMORY_RESERVED},
                          {0x101000, PMM_PAGE_SIZE, MEMORY_BOOT_RECLAIMABLE},
                          {0x102000, PMM_PAGE_SIZE, MEMORY_ACPI_RECLAIMABLE},
                          {0x103000, PMM_PAGE_SIZE, MEMORY_ACPI_NVS},
                          {0x104000, PMM_PAGE_SIZE, MEMORY_KERNEL_MODULES},
                          {0x105000, PMM_PAGE_SIZE, MEMORY_FRAMEBUFFER},
                          {0x106000, PMM_PAGE_SIZE, MEMORY_BAD},
                          {0x107000, PMM_PAGE_SIZE, MEMORY_RESERVED_MAPPED},
                          {k_high_base, UINT64_C(65) * PMM_PAGE_SIZE, MEMORY_USABLE}};
  Pmm* pmm = NULL;
  fill_storage(storage, STORAGE_BYTES);
  expect(pmm_initialize(ranges,
                        sizeof ranges / sizeof ranges[0],
                        storage,
                        STORAGE_BYTES,
                        (uint64_t)METADATA_INDEX * PMM_PAGE_SIZE,
                        &pmm),
         PMM_OK,
         "initialize sparse map");
  // The caller's array leaves scope: successful operations must use copied records.
  return pmm;
}

static uint64_t model_physical(size_t index) {
  return index < 80 ? index * PMM_PAGE_SIZE : k_high_base + ((index - 80) * PMM_PAGE_SIZE);
}

static size_t model_index(uint64_t physical) {
  if (physical % PMM_PAGE_SIZE != 0) {
    return MODEL_PAGES;
  }
  if (physical < UINT64_C(80) * PMM_PAGE_SIZE) {
    return (size_t)(physical / PMM_PAGE_SIZE);
  }
  if (physical >= k_high_base && physical - k_high_base < UINT64_C(65) * PMM_PAGE_SIZE) {
    return 80 + (size_t)((physical - k_high_base) / PMM_PAGE_SIZE);
  }
  return MODEL_PAGES;
}

static void check_stats(Pmm* pmm, uint64_t allocated, uint64_t total) {
  PmmStats stats;
  PmmStatus status = pmm_get_stats(pmm, &stats);
  expect(status, PMM_OK, "read statistics");
  if (status != PMM_OK) {
    return;
  }
  check(stats.total_pages == total, "total accounting");
  check(stats.reserved_pages == 1, "single metadata page");
  check(stats.allocated_pages == allocated, "allocation accounting");
  check(stats.free_pages == total - 1 - allocated, "free accounting");
  expect(pmm_check(pmm), PMM_OK, "consistency audit");
}

static void test_invalid_inputs(void* storage) {
  PmmRequirements requirements = {7, 9};
  MemoryRange valid = {0, UINT64_C(128) * PMM_PAGE_SIZE, MEMORY_USABLE};
  expect(pmm_requirements(NULL, 1, &requirements), PMM_INVALID_ARGUMENT, "null ranges");
  expect(pmm_requirements(&valid, 0, &requirements), PMM_INVALID_ARGUMENT, "zero range count");
  expect(pmm_requirements(&valid, SIZE_MAX, &requirements), PMM_INVALID_ARGUMENT, "count overflow");
  expect(pmm_requirements(&valid, 1, NULL), PMM_INVALID_ARGUMENT, "null requirements");
  MemoryRange invalid[] = {{0, 0, MEMORY_USABLE},
                           {1, PMM_PAGE_SIZE, MEMORY_USABLE},
                           {0, PMM_PAGE_SIZE + 1, MEMORY_USABLE},
                           {UINT64_MAX - 4095, PMM_PAGE_SIZE, MEMORY_USABLE},
                           {0, PMM_PAGE_SIZE, MEMORY_RESERVED}};
  for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
    expect(pmm_requirements(&invalid[i], 1, &requirements), PMM_INVALID_MAP, "invalid range");
  }
  MemoryRange overlap[] = {valid, {PMM_PAGE_SIZE, PMM_PAGE_SIZE, MEMORY_RESERVED}};
  expect(pmm_requirements(overlap, 2, &requirements), PMM_INVALID_MAP, "overlapping map");
  check((requirements.storage_bytes == 7 && requirements.total_pages == 9) != 0,
        "requirements unchanged on failure");
  expect(pmm_requirements(&valid, 1, &requirements), PMM_OK, "valid requirements");
  check(requirements.storage_bytes == PMM_PAGE_SIZE, "small bitmap needs one page");
  fill_storage(storage, STORAGE_BYTES);
  Pmm* pmm = NULL;
  expect(pmm_initialize(&valid, 1, storage, requirements.storage_bytes - 1, 0, &pmm),
         PMM_BUFFER_TOO_SMALL,
         "short storage");
  expect(pmm_initialize(&valid, 1, storage, STORAGE_BYTES, valid.length, &pmm),
         PMM_INVALID_STORAGE,
         "metadata outside usable range");
  expect(pmm_initialize(&valid, 1, (unsigned char*)storage + 1, STORAGE_BYTES - 1, 0, &pmm),
         PMM_INVALID_ARGUMENT,
         "unaligned virtual storage");
  expect(pmm_initialize(&valid, 1, storage, STORAGE_BYTES, 1, &pmm),
         PMM_INVALID_ARGUMENT,
         "unaligned physical storage");
  expect(pmm_initialize(&valid, 1, storage, STORAGE_BYTES, 0, (Pmm**)storage),
         PMM_INVALID_ARGUMENT,
         "output aliases storage");
  check(pmm == NULL, "handle unchanged on failure");
  const unsigned char* bytes = storage;
  for (size_t i = 0; i < STORAGE_BYTES; ++i) {
    if (bytes[i] != 0xa5) {
      check(false, "failed initialization changed storage");
      break;
    }
  }
  expect(pmm_allocate(NULL, NULL), PMM_INVALID_ARGUMENT, "null allocation");
  expect(pmm_free(NULL, 0), PMM_INVALID_ARGUMENT, "null release");
  expect(pmm_get_stats(NULL, NULL), PMM_INVALID_ARGUMENT, "null statistics");
  expect(pmm_check(NULL), PMM_INVALID_ARGUMENT, "null audit");
}

static void test_exhaustion(void* storage) {
  Pmm* pmm = make_fixture(storage);
  if (pmm == NULL) {
    return;
  }
  bool seen[MODEL_PAGES] = {false};
  for (size_t i = 0; i < MODEL_PAGES - 1; ++i) {
    uint64_t physical = UINT64_MAX;
    expect(pmm_allocate(pmm, &physical), PMM_OK, "allocate to exhaustion");
    size_t index = model_index(physical);
    if (index >= MODEL_PAGES || index == METADATA_INDEX) {
      check(false, "allocation escaped usable pages");
      return;
    }
    check((!seen[index]) != 0, "unique allocation");
    seen[index] = true;
  }
  check_stats(pmm, MODEL_PAGES - 1, MODEL_PAGES);
  uint64_t sentinel = UINT64_MAX;
  expect(pmm_allocate(pmm, &sentinel), PMM_OUT_OF_MEMORY, "exhausted allocator");
  check(sentinel == UINT64_MAX, "OOM leaves output unchanged");
  expect(pmm_free(pmm, (uint64_t)METADATA_INDEX * PMM_PAGE_SIZE),
         PMM_RESERVED_PAGE,
         "protect metadata");
  expect(pmm_free(pmm, 1), PMM_INVALID_ARGUMENT, "unaligned release");
  for (uint64_t base = 0x100000; base <= 0x107000; base += PMM_PAGE_SIZE) {
    expect(pmm_free(pmm, base), PMM_NOT_MANAGED, "exclude every reserved memory kind");
  }
  uint64_t only_free = model_physical(MODEL_PAGES - 1);
  expect(pmm_free(pmm, only_free), PMM_OK, "release high page");
  expect(pmm_free(pmm, only_free), PMM_NOT_ALLOCATED, "double release");
  expect(pmm_allocate(pmm, &sentinel), PMM_OK, "reuse only free page");
  check(sentinel == only_free, "reused physical address");
  for (size_t i = 0; i < MODEL_PAGES; ++i) {
    if (i != METADATA_INDEX) {
      expect(pmm_free(pmm, model_physical(i)), PMM_OK, "release all pages");
    }
  }
  check_stats(pmm, 0, MODEL_PAGES);
  expect(pmm_allocate(pmm, (uint64_t*)storage), PMM_INVALID_ARGUMENT, "output aliases allocator");
  check(((unsigned char*)storage)[PMM_PAGE_SIZE] == 0xa5, "storage capacity sentinel");
}

static void test_word_boundaries(void* storage) {
  static const size_t k_counts[] = {1, 2, 63, 64, 65, 127, 128, 129};
  for (size_t case_index = 0; case_index < sizeof k_counts / sizeof k_counts[0]; ++case_index) {
    size_t count = k_counts[case_index];
    MemoryRange range = {0, count * PMM_PAGE_SIZE, MEMORY_USABLE};
    Pmm* pmm = NULL;
    uint64_t metadata = (count / 2) * PMM_PAGE_SIZE;
    expect(pmm_initialize(&range, 1, storage, STORAGE_BYTES, metadata, &pmm),
           PMM_OK,
           "initialize bitmap boundary");
    if (pmm == NULL) {
      continue;
    }
    for (size_t i = 0; i < count - 1; ++i) {
      uint64_t physical = UINT64_MAX;
      expect(pmm_allocate(pmm, &physical), PMM_OK, "boundary allocation");
      check((physical < range.length && physical != metadata) != 0, "tail bit exclusion");
    }
    uint64_t sentinel = UINT64_MAX;
    expect(pmm_allocate(pmm, &sentinel), PMM_OUT_OF_MEMORY, "boundary exhaustion");
    check_stats(pmm, count - 1, count);
  }
}

static void test_model(void* storage) {
  Pmm* pmm = make_fixture(storage);
  if (pmm == NULL) {
    return;
  }
  PageModel model = {.allocated = {false}, .active = 0};
  uint32_t random = 0x51f15eU;
  for (size_t step = 0; step < 30000; ++step) {
    random = (random * 1664525U) + 1013904223U;
    if (random % 3 != 0) {
      if (!model_allocate(pmm, &model)) {
        return;
      }
    } else {
      model_release(pmm, &model, (random >> 8U) % MODEL_PAGES);
    }
    if (step % 64 == 0) {
      check_stats(pmm, model.active, MODEL_PAGES);
    }
  }
  for (size_t i = 0; i < MODEL_PAGES; ++i) {
    if (model.allocated[i]) {
      expect(pmm_free(pmm, model_physical(i)), PMM_OK, "model final release");
    }
  }
  check_stats(pmm, 0, MODEL_PAGES);
}

static void test_multiple_metadata_pages(void* storage) {
  MemoryRange range = {k_high_base, UINT64_C(300000) * PMM_PAGE_SIZE, MEMORY_USABLE};
  PmmRequirements requirements = {0};
  expect(pmm_requirements(&range, 1, &requirements), PMM_OK, "large bitmap requirements");
  check((requirements.storage_bytes > PMM_PAGE_SIZE &&
         requirements.storage_bytes <= STORAGE_BYTES) != 0,
        "multiple metadata pages fit test storage");
  Pmm* pmm = NULL;
  expect(pmm_initialize(&range,
                        1,
                        storage,
                        STORAGE_BYTES,
                        range.base + range.length - PMM_PAGE_SIZE,
                        &pmm),
         PMM_INVALID_STORAGE,
         "metadata must fit one usable range");
  uint64_t base = range.base + (UINT64_C(31) * PMM_PAGE_SIZE);
  expect(pmm_initialize(&range, 1, storage, STORAGE_BYTES, base, &pmm), PMM_OK, "large bitmap");
  if (pmm == NULL) {
    return;
  }
  for (size_t i = 0; i < requirements.storage_bytes / PMM_PAGE_SIZE; ++i) {
    expect(pmm_free(pmm, base + (i * PMM_PAGE_SIZE)),
           PMM_RESERVED_PAGE,
           "protect all metadata pages");
  }
  PmmStats stats = {0};
  expect(pmm_get_stats(pmm, &stats), PMM_OK, "large statistics");
  check(stats.free_pages == 300000 - (requirements.storage_bytes / PMM_PAGE_SIZE),
        "large accounting");
  expect(pmm_check(pmm), PMM_OK, "large audit");
}

static void fill_storage(void* storage, size_t capacity) {
  unsigned char* bytes = storage;
  for (size_t i = 0; i < capacity; ++i) {
    bytes[i] = 0xa5;
  }
}

static bool model_allocate(Pmm* pmm, PageModel* model) {
  uint64_t physical = UINT64_MAX;
  PmmStatus status = pmm_allocate(pmm, &physical);
  if (model->active == MODEL_PAGES - 1) {
    expect(status, PMM_OUT_OF_MEMORY, "model exhaustion");
    check(physical == UINT64_MAX, "model OOM sentinel");
    return status == PMM_OUT_OF_MEMORY;
  }
  expect(status, PMM_OK, "model allocation");
  size_t index = model_index(physical);
  if (index >= MODEL_PAGES || index == METADATA_INDEX || model->allocated[index]) {
    check(false, "model detected invalid/duplicate allocation");
    return false;
  }
  model->allocated[index] = true;
  ++model->active;
  return true;
}

static void model_release(Pmm* pmm, PageModel* model, size_t index) {
  PmmStatus expected = model->allocated[index] ? PMM_OK : PMM_NOT_ALLOCATED;
  if (index == METADATA_INDEX) {
    expected = PMM_RESERVED_PAGE;
  }
  expect(pmm_free(pmm, model_physical(index)), expected, "model release");
  if (model->allocated[index]) {
    model->allocated[index] = false;
    --model->active;
  }
}

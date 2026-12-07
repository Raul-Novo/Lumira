// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/diagnostic.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "startup.h"

static MemoryRange s_ranges[BOOT_MAX_MEMORY_RANGES];
static Pmm* s_physical;

static bool test_pages(Pmm* pmm, uint64_t hhdm, uint64_t metadata_physical);
static bool ranges_are_mapped(size_t count, uint64_t hhdm);

bool kernel_memory_initialize(const BootInfo* info) {
  if (info == NULL || s_physical != NULL) {
    return false;
  }
  size_t count = 0;
  if (boot_copy_memory_map(s_ranges, BOOT_MAX_MEMORY_RANGES, &count) != BOOT_OK ||
      count != info->memory_entries || !ranges_are_mapped(count, info->hhdm_offset)) {
    return false;
  }
  PmmRequirements requirements;
  if (pmm_requirements(s_ranges, count, &requirements) != PMM_OK ||
      requirements.total_pages != info->usable_bytes / PMM_PAGE_SIZE) {
    return false;
  }
  size_t chosen = count;
  for (size_t i = 0; i < count; ++i) {
    if (s_ranges[i].kind == MEMORY_USABLE && s_ranges[i].length >= requirements.storage_bytes) {
      chosen = i;
      break;
    }
  }
  if (chosen == count) {
    return false;
  }
  uint64_t metadata = s_ranges[chosen].base;
  void* storage = (void*)(uintptr_t)(info->hhdm_offset + metadata);
  PmmStatus status =
      pmm_initialize(s_ranges, count, storage, requirements.storage_bytes, metadata, &s_physical);
  if (status != PMM_OK || pmm_check(s_physical) != PMM_OK) {
    return false;
  }
  if (info->test_mode != BOOT_TEST_NONE) {
    if (!test_pages(s_physical, info->hhdm_offset, metadata)) {
      return false;
    }
    static const char k_test[] = "PMM:SELFTEST:OK\r\n";
    diag_write(k_test, sizeof k_test - 1);
  }
  PmmStats stats;
  if (pmm_get_stats(s_physical, &stats) != PMM_OK) {
    return false;
  }
  static const char k_total[] = "PMM:TOTAL=";
  static const char k_reserved[] = "PMM:RESERVED=";
  static const char k_free[] = "PMM:FREE=";
  static const char k_ready[] = "PMM:READY\r\n";
  diag_value(k_total, sizeof k_total - 1, stats.total_pages);
  diag_value(k_reserved, sizeof k_reserved - 1, stats.reserved_pages);
  diag_value(k_free, sizeof k_free - 1, stats.free_pages);
  diag_write(k_ready, sizeof k_ready - 1);
  if (!kernel_virtual_initialize(info, s_physical, s_ranges, count)) {
    static const char k_failure[] = "VMM:FAIL\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    return false;
  }
  return true;
}

static bool ranges_are_mapped(size_t count, uint64_t hhdm) {
  for (size_t i = 0; i < count; ++i) {
    if (s_ranges[i].kind == MEMORY_USABLE &&
        (s_ranges[i].base > UINTPTR_MAX - hhdm ||
         s_ranges[i].length - 1 > UINTPTR_MAX - hhdm - s_ranges[i].base)) {
      return false;
    }
  }
  return true;  // Accessibility/cacheability is the pinned Limine HHDM contract.
}

static bool test_pages(Pmm* pmm, uint64_t hhdm, uint64_t metadata_physical) {
  enum {
    TEST_PAGES = 128,
    WORDS_PER_PAGE = PMM_PAGE_SIZE / sizeof(uint64_t)
  };
  uint64_t physical[TEST_PAGES];
  PmmStats before;
  if (pmm_get_stats(pmm, &before) != PMM_OK || before.free_pages < TEST_PAGES) {
    return false;
  }
  for (size_t i = 0; i < TEST_PAGES; ++i) {
    if (pmm_allocate(pmm, &physical[i]) != PMM_OK) {
      return false;
    }
    volatile uint64_t* page = (volatile uint64_t*)(uintptr_t)(hhdm + physical[i]);
    for (size_t word = 0; word < WORDS_PER_PAGE; ++word) {
      page[word] = physical[i] ^ ((uint64_t)i << 32U) ^ (UINT64_C(0xa55a123456789abc) + word);
    }
  }
  // Read only after writing every page: an accidental duplicate aliases a pattern.
  for (size_t i = 0; i < TEST_PAGES; ++i) {
    volatile const uint64_t* page = (volatile const uint64_t*)(uintptr_t)(hhdm + physical[i]);
    for (size_t word = 0; word < WORDS_PER_PAGE; ++word) {
      if (page[word] !=
          (physical[i] ^ ((uint64_t)i << 32U) ^ (UINT64_C(0xa55a123456789abc) + word))) {
        return false;
      }
    }
    for (size_t earlier = 0; earlier < i; ++earlier) {
      if (physical[earlier] == physical[i]) {
        return false;
      }
    }
  }
  if (pmm_free(pmm, metadata_physical) != PMM_RESERVED_PAGE ||
      pmm_free(pmm, physical[0] + 1) != PMM_INVALID_ARGUMENT) {
    return false;
  }
  for (size_t i = 0; i < TEST_PAGES; ++i) {
    if (pmm_free(pmm, physical[i]) != PMM_OK) {
      return false;
    }
  }
  PmmStats after;
  return (pmm_free(pmm, physical[0]) == PMM_NOT_ALLOCATED && pmm_check(pmm) == PMM_OK &&
          pmm_get_stats(pmm, &after) == PMM_OK && after.free_pages == before.free_pages &&
          after.allocated_pages == before.allocated_pages) != 0;
}

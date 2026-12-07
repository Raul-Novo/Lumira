// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "lumira/memory_map.h"

enum {
  PMM_PAGE_SIZE = 4096
};
typedef struct Pmm Pmm;

typedef enum PmmStatus {
  PMM_OK,
  PMM_INVALID_ARGUMENT,
  PMM_INVALID_MAP,
  PMM_SIZE_OVERFLOW,
  PMM_BUFFER_TOO_SMALL,
  PMM_INVALID_STORAGE,
  PMM_OUT_OF_MEMORY,
  PMM_NOT_MANAGED,
  PMM_RESERVED_PAGE,
  PMM_NOT_ALLOCATED,
  PMM_CORRUPT,
} PmmStatus;

typedef struct PmmRequirements {
  size_t storage_bytes;  // Page rounded, includes private state/map/bitmap.
  uint64_t total_pages;
} PmmRequirements;

typedef struct PmmStats {
  uint64_t total_pages;
  uint64_t reserved_pages;
  uint64_t allocated_pages;
  uint64_t free_pages;
} PmmStats;

// Sorted disjoint ranges; usable ranges are page aligned. Only MEMORY_USABLE
// enters the allocator. Outputs remain unchanged on failure, throughout this API.
[[nodiscard]] PmmStatus
pmm_requirements(const MemoryRange* ranges, size_t count, PmmRequirements* out_requirements);

// Storage maps storage_physical, is page aligned and lies wholly in one usable
// range. Borrows exactly requirements.storage_bytes, reserves those physical
// pages, copies all needed range records. Input/output buffers must not overlap
// storage. Caller guarantees accessible mappings and exclusive lifetime ownership.
[[nodiscard]] PmmStatus pmm_initialize(const MemoryRange* ranges,
                                       size_t count,
                                       void* storage,
                                       size_t capacity,
                                       uint64_t storage_physical,
                                       Pmm** out_pmm);

// One uninitialized physical page; no mapping/zeroing. Single CPU, serialized.
// A valid opaque handle must remain live. Do not place outputs inside its storage.
[[nodiscard]] PmmStatus pmm_allocate(Pmm* pmm, uint64_t* out_physical);
[[nodiscard]] PmmStatus pmm_free(Pmm* pmm, uint64_t physical);
[[nodiscard]] PmmStatus pmm_get_stats(const Pmm* pmm, PmmStats* out_stats);

// Full range/bitmap accounting scan, intended for diagnostics and tests.
[[nodiscard]] PmmStatus pmm_check(const Pmm* pmm);

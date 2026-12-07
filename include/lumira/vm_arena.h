// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "lumira/pmm.h"
#include "lumira/vmm.h"

typedef struct VmArena VmArena;

typedef enum VmArenaStatus {
  VM_ARENA_OK,
  VM_ARENA_INVALID_ARGUMENT,
  VM_ARENA_NO_VIRTUAL_SPACE,
  VM_ARENA_OUT_OF_MEMORY,
  VM_ARENA_CONFLICT,
  VM_ARENA_INVALID_REGION,
  VM_ARENA_IN_USE,
  VM_ARENA_GENERATION_LIMIT,
  VM_ARENA_CORRUPT,
} VmArenaStatus;

typedef struct VmRegion {
  uint64_t address;
  uint64_t size;  // Accessible bytes, rounded to 4 KiB. Guards are not included.
  uint64_t generation;
  uintptr_t owner;  // Opaque identity; preserve all fields when returning a region.
} VmRegion;

typedef struct VmArenaStats {
  uint64_t total_pages;
  uint64_t reserved_pages;  // Data plus both unmapped guard pages.
  uint64_t committed_pages;
  uint64_t allocations;
  uint64_t metadata_pages;  // Handle plus dynamically allocated record slabs.
} VmArenaStats;

// BSP/IF=0, serialized. Caller grants exclusive ownership of a page-aligned,
// unmapped, upper canonical range. It must not overlap another arena, live code,
// metadata, stacks or direct mappings. PMM/VMM/direct-map lifetimes outlive arena.
// The VMM must use the same PMM and direct map. Outputs are accessible and
// disjoint from private storage; unchanged on failure.
[[nodiscard]] VmArenaStatus vm_arena_create(Pmm* physical,
                                            Vmm* virtual_memory,
                                            uint64_t direct_map,
                                            uint64_t base,
                                            uint64_t size,
                                            VmArena** out_arena);

// Zeroed RW/NX data between two unmapped guards; no implicit executable mapping.
// Returns ownership of one region. OOM/conflict leaves no partial allocation.
// CORRUPT denotes a fatal invariant failure, not a recoverable allocation error.
[[nodiscard]] VmArenaStatus vm_arena_allocate(VmArena* arena, size_t bytes, VmRegion* out_region);
// Tickets are valid only within the originating arena lifetime. The caller
// returns the exact ticket and stops using the data upon successful release.
[[nodiscard]] VmArenaStatus vm_arena_free(VmArena* arena, VmRegion region);
[[nodiscard]] VmArenaStatus vm_arena_get_stats(const VmArena* arena, VmArenaStats* out_stats);
[[nodiscard]] VmArenaStatus vm_arena_destroy(VmArena* arena);  // Only when empty.

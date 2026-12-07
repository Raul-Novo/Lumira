// SPDX-License-Identifier: MIT
#include "lumira/vm_arena.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/pmm.h"
#include "lumira/vmm.h"

typedef struct VmRecordSlab VmRecordSlab;
typedef struct VmRecord VmRecord;

struct VmRecord {
  uint64_t address;
  uint64_t pages;
  uint64_t generation;
  VmRecord* next;
  VmRecordSlab* slab;
};

enum {
  ARENA_SLAB_RECORDS = 100,
  ARENA_GUARD_PAGES = 2
};

struct VmRecordSlab {
  VmRecordSlab* next;
  uint64_t physical;
  size_t used;
  VmRecord records[ARENA_SLAB_RECORDS];
};

struct VmArena {
  uint64_t signature;
  Pmm* physical;
  Vmm* virtual_memory;
  uint64_t direct_map;
  uint64_t self;
  uint64_t base;
  uint64_t size;
  uint64_t next_generation;
  VmRecord* regions;
  VmRecordSlab* slabs;
  VmArenaStats stats;
};

typedef struct VmGap {
  uint64_t address;  // Beginning of leading guard, not the payload.
  VmRecord* previous;
} VmGap;

static const uint64_t k_signature = UINT64_C(0x4c554d4952414152);
static_assert(sizeof(VmArena) <= PMM_PAGE_SIZE, "Arena fits a page");
static_assert(sizeof(VmRecordSlab) <= PMM_PAGE_SIZE, "Record slab fits a page");

static bool valid_arena(const VmArena* arena);
static VmArenaStatus range_empty(Vmm* vmm, uint64_t base, uint64_t pages);
static VmArenaStatus allocate_page(VmArena* arena, uint64_t* out_physical);
static VmArenaStatus find_gap(const VmArena* arena, uint64_t pages, VmGap* out_gap);
static VmArenaStatus acquire_record(VmArena* arena, VmRecord** out_record);
static VmArenaStatus discard_empty_slab(VmArena* arena, VmRecordSlab* slab);
static VmArenaStatus commit_pages(VmArena* arena, uint64_t base, uint64_t pages);
static VmArenaStatus release_pages(VmArena* arena, uint64_t base, uint64_t pages);
static VmArenaStatus validate_region(const VmArena* arena, const VmRecord* record);

VmArenaStatus vm_arena_create(Pmm* physical,
                              Vmm* virtual_memory,
                              uint64_t direct_map,
                              uint64_t base,
                              uint64_t size,
                              VmArena** out_arena) {
  if (physical == NULL || virtual_memory == NULL || out_arena == NULL ||
      direct_map % PMM_PAGE_SIZE != 0 || base % PMM_PAGE_SIZE != 0 ||
      base < UINT64_C(0xffff800000000000) || size % PMM_PAGE_SIZE != 0 ||
      size < (uint64_t)(ARENA_GUARD_PAGES + 1) * PMM_PAGE_SIZE || size > UINT64_MAX - base) {
    return VM_ARENA_INVALID_ARGUMENT;
  }
  VmArenaStatus status = range_empty(virtual_memory, base, size / PMM_PAGE_SIZE);
  if (status != VM_ARENA_OK) {
    return status;
  }
  VmArena initial = {.signature = k_signature,
                     .physical = physical,
                     .virtual_memory = virtual_memory,
                     .direct_map = direct_map,
                     .base = base,
                     .size = size,
                     .next_generation = 1,
                     .stats = {.total_pages = size / PMM_PAGE_SIZE, .metadata_pages = 1}};
  status = allocate_page(&initial, &initial.self);
  if (status != VM_ARENA_OK) {
    return status;
  }
  VmArena* arena = (VmArena*)(uintptr_t)(direct_map + initial.self);
  *arena = initial;
  *out_arena = arena;
  return VM_ARENA_OK;
}

VmArenaStatus vm_arena_allocate(VmArena* arena, size_t bytes, VmRegion* out_region) {
  if (!valid_arena(arena) || bytes == 0 || out_region == NULL) {
    return VM_ARENA_INVALID_ARGUMENT;
  }
  if (arena->next_generation == UINT64_MAX) {
    return VM_ARENA_GENERATION_LIMIT;
  }
  uint64_t pages = (bytes / PMM_PAGE_SIZE) + (bytes % PMM_PAGE_SIZE != 0 ? 1U : 0U);
  VmGap gap;
  VmArenaStatus status = find_gap(arena, pages + ARENA_GUARD_PAGES, &gap);
  if (status != VM_ARENA_OK) {
    return status;
  }
  status = range_empty(arena->virtual_memory, gap.address, pages + ARENA_GUARD_PAGES);
  if (status != VM_ARENA_OK) {
    return status;
  }
  VmRecord* record;
  status = acquire_record(arena, &record);
  if (status != VM_ARENA_OK) {
    return status;
  }
  uint64_t payload = gap.address + PMM_PAGE_SIZE;
  status = commit_pages(arena, payload, pages);
  if (status != VM_ARENA_OK) {
    return discard_empty_slab(arena, record->slab) == VM_ARENA_OK ? status : VM_ARENA_CORRUPT;
  }
  uint64_t generation = arena->next_generation++;
  VmRecord* next = gap.previous == NULL ? arena->regions : gap.previous->next;
  *record = (VmRecord){payload, pages, generation, next, record->slab};
  ++record->slab->used;
  if (gap.previous == NULL) {
    arena->regions = record;
  } else {
    gap.previous->next = record;
  }
  arena->stats.reserved_pages += pages + ARENA_GUARD_PAGES;
  arena->stats.committed_pages += pages;
  ++arena->stats.allocations;
  *out_region = (VmRegion){payload, pages * PMM_PAGE_SIZE, generation, (uintptr_t)arena};
  return VM_ARENA_OK;
}

VmArenaStatus vm_arena_free(VmArena* arena, VmRegion region) {
  if (!valid_arena(arena)) {
    return VM_ARENA_INVALID_ARGUMENT;
  }
  if (region.owner != (uintptr_t)arena || region.generation == 0) {
    return VM_ARENA_INVALID_REGION;
  }
  VmRecord** link = &arena->regions;
  while (*link != NULL && (*link)->address < region.address) {
    link = &(*link)->next;
  }
  VmRecord* record = *link;
  if (record == NULL || record->address != region.address ||
      record->generation != region.generation || record->pages * PMM_PAGE_SIZE != region.size) {
    return VM_ARENA_INVALID_REGION;
  }
  VmArenaStatus status = validate_region(arena, record);
  if (status != VM_ARENA_OK) {
    return status;
  }
  status = release_pages(arena, record->address, record->pages);
  if (status != VM_ARENA_OK) {
    return status;
  }
  *link = record->next;
  arena->stats.reserved_pages -= record->pages + ARENA_GUARD_PAGES;
  arena->stats.committed_pages -= record->pages;
  --arena->stats.allocations;
  --record->slab->used;
  record->generation = 0;
  return discard_empty_slab(arena, record->slab);
}

VmArenaStatus vm_arena_get_stats(const VmArena* arena, VmArenaStats* out_stats) {
  if (!valid_arena(arena) || out_stats == NULL) {
    return VM_ARENA_INVALID_ARGUMENT;
  }
  *out_stats = arena->stats;
  return VM_ARENA_OK;
}

VmArenaStatus vm_arena_destroy(VmArena* arena) {
  if (!valid_arena(arena)) {
    return VM_ARENA_INVALID_ARGUMENT;
  }
  if (arena->regions != NULL) {
    return VM_ARENA_IN_USE;
  }
  if (arena->slabs != NULL || arena->stats.allocations != 0 || arena->stats.reserved_pages != 0 ||
      arena->stats.committed_pages != 0 || arena->stats.metadata_pages != 1) {
    return VM_ARENA_CORRUPT;
  }
  Pmm* physical = arena->physical;
  uint64_t self = arena->self;
  arena->signature = 0;
  return pmm_free(physical, self) == PMM_OK ? VM_ARENA_OK : VM_ARENA_CORRUPT;
}

static bool valid_arena(const VmArena* arena) {
  return (arena != NULL && arena->signature == k_signature) != 0;
}

static VmArenaStatus range_empty(Vmm* vmm, uint64_t base, uint64_t pages) {
  for (uint64_t i = 0; i < pages; ++i) {
    VmmMapping mapping;
    VmmStatus status = vmm_query(vmm, base + (i * PMM_PAGE_SIZE), &mapping);
    if (status != VMM_NOT_MAPPED) {
      return status == VMM_OK ? VM_ARENA_CONFLICT : VM_ARENA_CORRUPT;
    }
  }
  return VM_ARENA_OK;
}

static VmArenaStatus allocate_page(VmArena* arena, uint64_t* out_physical) {
  uint64_t physical;
  PmmStatus status = pmm_allocate(arena->physical, &physical);
  if (status != PMM_OK) {
    return status == PMM_OUT_OF_MEMORY ? VM_ARENA_OUT_OF_MEMORY : VM_ARENA_CORRUPT;
  }
  if (physical > UINT64_MAX - arena->direct_map ||
      PMM_PAGE_SIZE - 1U > UINT64_MAX - arena->direct_map - physical) {
    return pmm_free(arena->physical, physical) == PMM_OK ? VM_ARENA_INVALID_ARGUMENT
                                                         : VM_ARENA_CORRUPT;
  }
  volatile uint64_t* page = (volatile uint64_t*)(uintptr_t)(arena->direct_map + physical);
  for (size_t i = 0; i < PMM_PAGE_SIZE / sizeof *page; ++i) {
    page[i] = 0;
  }
  *out_physical = physical;
  return VM_ARENA_OK;
}

static VmArenaStatus find_gap(const VmArena* arena, uint64_t pages, VmGap* out_gap) {
  if (pages > arena->stats.total_pages) {
    return VM_ARENA_NO_VIRTUAL_SPACE;
  }
  uint64_t bytes = pages * PMM_PAGE_SIZE;
  uint64_t cursor = arena->base;
  VmRecord* previous = NULL;
  for (VmRecord* record = arena->regions; record != NULL; record = record->next) {
    if (record->address < cursor || record->address - cursor < PMM_PAGE_SIZE ||
        record->address > arena->base + arena->size || record->pages == 0 ||
        record->pages >= (arena->base + arena->size - record->address) / PMM_PAGE_SIZE) {
      return VM_ARENA_CORRUPT;
    }
    uint64_t guard = record->address - PMM_PAGE_SIZE;
    if (bytes <= guard - cursor) {
      *out_gap = (VmGap){cursor, previous};
      return VM_ARENA_OK;
    }
    cursor = record->address + ((record->pages + 1) * PMM_PAGE_SIZE);
    previous = record;
  }
  if (bytes > arena->base + arena->size - cursor) {
    return VM_ARENA_NO_VIRTUAL_SPACE;
  }
  *out_gap = (VmGap){cursor, previous};
  return VM_ARENA_OK;
}

static VmArenaStatus acquire_record(VmArena* arena, VmRecord** out_record) {
  for (VmRecordSlab* slab = arena->slabs; slab != NULL; slab = slab->next) {
    if (slab->used == ARENA_SLAB_RECORDS) {
      continue;
    }
    for (size_t i = 0; i < ARENA_SLAB_RECORDS; ++i) {
      if (slab->records[i].generation == 0) {
        slab->records[i].slab = slab;
        *out_record = &slab->records[i];
        return VM_ARENA_OK;
      }
    }
    return VM_ARENA_CORRUPT;
  }
  uint64_t physical;
  VmArenaStatus status = allocate_page(arena, &physical);
  if (status != VM_ARENA_OK) {
    return status;
  }
  VmRecordSlab* slab = (VmRecordSlab*)(uintptr_t)(arena->direct_map + physical);
  slab->next = arena->slabs;
  slab->physical = physical;
  slab->records[0].slab = slab;
  arena->slabs = slab;
  ++arena->stats.metadata_pages;
  *out_record = &slab->records[0];
  return VM_ARENA_OK;
}

static VmArenaStatus discard_empty_slab(VmArena* arena, VmRecordSlab* slab) {
  if (slab->used != 0) {
    return VM_ARENA_OK;
  }
  VmRecordSlab** link = &arena->slabs;
  while (*link != NULL && *link != slab) {
    link = &(*link)->next;
  }
  if (*link == NULL) {
    return VM_ARENA_CORRUPT;
  }
  *link = slab->next;
  uint64_t physical = slab->physical;
  --arena->stats.metadata_pages;
  return pmm_free(arena->physical, physical) == PMM_OK ? VM_ARENA_OK : VM_ARENA_CORRUPT;
}

static VmArenaStatus commit_pages(VmArena* arena, uint64_t base, uint64_t pages) {
  uint64_t committed = 0;
  VmArenaStatus status = VM_ARENA_OK;
  for (; committed < pages; ++committed) {
    uint64_t physical;
    status = allocate_page(arena, &physical);
    if (status != VM_ARENA_OK) {
      break;
    }
    VmmStatus mapped = vmm_map(arena->virtual_memory,
                               base + (committed * PMM_PAGE_SIZE),
                               physical,
                               VMM_READ_WRITE);
    if (mapped != VMM_OK) {
      status = mapped == VMM_OUT_OF_MEMORY ? VM_ARENA_OUT_OF_MEMORY : VM_ARENA_CORRUPT;
      if (pmm_free(arena->physical, physical) != PMM_OK) {
        status = VM_ARENA_CORRUPT;
      }
      break;
    }
  }
  if (status != VM_ARENA_OK && release_pages(arena, base, committed) != VM_ARENA_OK) {
    return VM_ARENA_CORRUPT;
  }
  return status;
}

static VmArenaStatus release_pages(VmArena* arena, uint64_t base, uint64_t pages) {
  for (uint64_t i = 0; i < pages; ++i) {
    uint64_t address = base + (i * PMM_PAGE_SIZE);
    VmmMapping mapping;
    if (vmm_query(arena->virtual_memory, address, &mapping) != VMM_OK ||
        vmm_unmap(arena->virtual_memory, address) != VMM_OK ||
        pmm_free(arena->physical, mapping.physical) != PMM_OK) {
      return VM_ARENA_CORRUPT;
    }
  }
  return VM_ARENA_OK;
}

static VmArenaStatus validate_region(const VmArena* arena, const VmRecord* record) {
  if (range_empty(arena->virtual_memory, record->address - PMM_PAGE_SIZE, 1) != VM_ARENA_OK ||
      range_empty(arena->virtual_memory, record->address + (record->pages * PMM_PAGE_SIZE), 1) !=
          VM_ARENA_OK) {
    return VM_ARENA_CORRUPT;
  }
  for (uint64_t i = 0; i < record->pages; ++i) {
    VmmMapping mapping;
    if (vmm_query(arena->virtual_memory, record->address + (i * PMM_PAGE_SIZE), &mapping) !=
            VMM_OK ||
        mapping.access != VMM_READ_WRITE || mapping.type != VMM_WRITE_BACK) {
      return VM_ARENA_CORRUPT;
    }
  }
  return VM_ARENA_OK;
}

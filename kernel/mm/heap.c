// SPDX-License-Identifier: MIT
#include "lumira/heap.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/pmm.h"
#include "lumira/vm_arena.h"

enum {
  HEAP_SMALL_LIMIT = PMM_PAGE_SIZE / 2,
  HEAP_BITMAP_BITS = 64,
  HEAP_BITMAP_WORDS = PMM_PAGE_SIZE / HEAP_ALIGNMENT / HEAP_BITMAP_BITS
};

typedef struct HeapSpan {
  VmRegion data;
  size_t slot_size;  // Zero for a dedicated large allocation.
  size_t live;
  uint64_t bitmap[HEAP_BITMAP_WORDS];
} HeapSpan;

typedef struct HeapRecordPage HeapRecordPage;

enum {
  HEAP_RECORDS = (PMM_PAGE_SIZE - sizeof(VmRegion) - sizeof(HeapRecordPage*) - sizeof(size_t)) /
      sizeof(HeapSpan)
};

struct HeapRecordPage {
  VmRegion region;
  HeapRecordPage* next;
  size_t active;
  HeapSpan spans[HEAP_RECORDS];
};

struct KernelHeap {
  uint64_t signature;
  VmArena* arena;
  VmRegion self;
  HeapRecordPage* records;
  HeapStats stats;
};

typedef struct HeapLocation {
  HeapRecordPage* page;
  HeapSpan* span;
} HeapLocation;

static const uint64_t k_signature = UINT64_C(0x4c554d4952414850);
static_assert(HEAP_RECORDS > 0, "Record table can hold at least one record");
static_assert(sizeof(HeapRecordPage) <= PMM_PAGE_SIZE, "Record table fits one page");
static_assert(sizeof(KernelHeap) <= PMM_PAGE_SIZE, "Handle fits one page");
static_assert(HEAP_BITMAP_WORDS * HEAP_BITMAP_BITS * HEAP_ALIGNMENT == PMM_PAGE_SIZE,
              "Bitmap covers the smallest class");

static bool valid_heap(const KernelHeap* heap);
static HeapStatus allocation_status(VmArenaStatus status);
static size_t size_class(size_t bytes);
static HeapSpan* find_partial(const KernelHeap* heap, size_t slot_size);
static HeapLocation find_block(const KernelHeap* heap, uintptr_t address);
static HeapStatus grow(KernelHeap* heap, size_t bytes, size_t slot_size, HeapSpan** out);
static HeapStatus acquire_record(KernelHeap* heap, HeapLocation* out);
static HeapStatus discard_empty_page(KernelHeap* heap, HeapRecordPage* page);
static HeapStatus allocate_slot(KernelHeap* heap, HeapSpan* span, void** out_block);
static HeapStatus locate_slot(const HeapSpan* span, uintptr_t address, size_t* out_index);
static bool slot_is_used(const HeapSpan* span, size_t index);
static uint64_t slot_mask(size_t index);

HeapStatus heap_create(VmArena* arena, KernelHeap** out_heap) {
  if (arena == NULL || out_heap == NULL) {
    return HEAP_INVALID_ARGUMENT;
  }
  VmRegion region;
  HeapStatus status = allocation_status(vm_arena_allocate(arena, PMM_PAGE_SIZE, &region));
  if (status != HEAP_OK) {
    return status;
  }
  KernelHeap* heap = (KernelHeap*)(uintptr_t)region.address;
  *heap = (KernelHeap){.signature = k_signature,
                       .arena = arena,
                       .self = region,
                       .stats = {.metadata_bytes = PMM_PAGE_SIZE}};
  *out_heap = heap;
  return HEAP_OK;
}

HeapStatus heap_allocate(KernelHeap* heap, size_t bytes, void** out_block) {
  if (!valid_heap(heap) || bytes == 0 || out_block == NULL) {
    return HEAP_INVALID_ARGUMENT;
  }
  if (bytes > SIZE_MAX - (PMM_PAGE_SIZE - 1U)) {
    return HEAP_SIZE_OVERFLOW;
  }
  size_t slot_size = size_class(bytes);
  HeapSpan* span = find_partial(heap, slot_size);
  if (span == NULL) {
    HeapStatus status = grow(heap, bytes, slot_size, &span);
    if (status != HEAP_OK) {
      return status;
    }
  }
  return allocate_slot(heap, span, out_block);
}

HeapStatus heap_free(KernelHeap* heap, void* block) {
  if (!valid_heap(heap) || block == NULL) {
    return HEAP_INVALID_ARGUMENT;
  }
  uintptr_t address = (uintptr_t)block;
  HeapLocation location = find_block(heap, address);
  if (location.span == NULL) {
    return HEAP_INVALID_BLOCK;
  }
  HeapSpan* span = location.span;
  size_t index;
  HeapStatus status = locate_slot(span, address, &index);
  if (status != HEAP_OK) {
    return status;
  }
  size_t bytes = span->slot_size == 0 ? span->data.size : span->slot_size;
  if (span->live == 1) {
    size_t backing = span->data.size;
    if (vm_arena_free(heap->arena, span->data) != VM_ARENA_OK) {
      return HEAP_CORRUPT;
    }
    span->live = 0;
    --location.page->active;
    heap->stats.backing_bytes -= backing;
  } else {
    span->bitmap[index / HEAP_BITMAP_BITS] &= ~slot_mask(index);
    --span->live;
  }
  --heap->stats.allocations;
  heap->stats.slot_bytes -= bytes;
  return discard_empty_page(heap, location.page);
}

HeapStatus heap_get_stats(const KernelHeap* heap, HeapStats* out_stats) {
  if (!valid_heap(heap) || out_stats == NULL) {
    return HEAP_INVALID_ARGUMENT;
  }
  *out_stats = heap->stats;
  return HEAP_OK;
}

HeapStatus heap_destroy(KernelHeap* heap) {
  if (!valid_heap(heap)) {
    return HEAP_INVALID_ARGUMENT;
  }
  if (heap->stats.allocations != 0) {
    return HEAP_IN_USE;
  }
  if (heap->records != NULL || heap->stats.slot_bytes != 0 || heap->stats.backing_bytes != 0 ||
      heap->stats.metadata_bytes != PMM_PAGE_SIZE) {
    return HEAP_CORRUPT;
  }
  return vm_arena_free(heap->arena, heap->self) == VM_ARENA_OK ? HEAP_OK : HEAP_CORRUPT;
}

static bool valid_heap(const KernelHeap* heap) {
  return (heap != NULL && heap->signature == k_signature) != 0;
}

static HeapStatus allocation_status(VmArenaStatus status) {
  switch (status) {
    case VM_ARENA_OK:
      return HEAP_OK;
    case VM_ARENA_OUT_OF_MEMORY:
      return HEAP_OUT_OF_MEMORY;
    case VM_ARENA_NO_VIRTUAL_SPACE:
      return HEAP_NO_VIRTUAL_SPACE;
    case VM_ARENA_GENERATION_LIMIT:
      return HEAP_GENERATION_LIMIT;
    default:
      return HEAP_CORRUPT;
  }
}

static size_t size_class(size_t bytes) {
  if (bytes > HEAP_SMALL_LIMIT) {
    return 0;
  }
  size_t slot_size = HEAP_ALIGNMENT;
  while (slot_size < bytes) {
    slot_size *= 2;
  }
  return slot_size;
}

static HeapSpan* find_partial(const KernelHeap* heap, size_t slot_size) {
  if (slot_size == 0) {
    return NULL;
  }
  size_t capacity = PMM_PAGE_SIZE / slot_size;
  for (HeapRecordPage* page = heap->records; page != NULL; page = page->next) {
    for (size_t i = 0; i < HEAP_RECORDS; ++i) {
      HeapSpan* span = &page->spans[i];
      if (span->live != 0 && span->slot_size == slot_size && span->live < capacity) {
        return span;
      }
    }
  }
  return NULL;
}

static HeapLocation find_block(const KernelHeap* heap, uintptr_t address) {
  for (HeapRecordPage* page = heap->records; page != NULL; page = page->next) {
    for (size_t i = 0; i < HEAP_RECORDS; ++i) {
      HeapSpan* span = &page->spans[i];
      if (span->live != 0 && address >= span->data.address &&
          address - span->data.address < span->data.size) {
        return (HeapLocation){page, span};
      }
    }
  }
  return (HeapLocation){0};
}

static HeapStatus grow(KernelHeap* heap, size_t bytes, size_t slot_size, HeapSpan** out) {
  HeapLocation record;
  HeapStatus status = acquire_record(heap, &record);
  if (status != HEAP_OK) {
    return status;
  }
  VmRegion data;
  status = allocation_status(
      vm_arena_allocate(heap->arena, slot_size == 0 ? bytes : PMM_PAGE_SIZE, &data));
  if (status != HEAP_OK) {
    return discard_empty_page(heap, record.page) == HEAP_OK ? status : HEAP_CORRUPT;
  }
  *record.span = (HeapSpan){.data = data, .slot_size = slot_size};
  ++record.page->active;
  heap->stats.backing_bytes += data.size;
  *out = record.span;
  return HEAP_OK;
}

static HeapStatus acquire_record(KernelHeap* heap, HeapLocation* out) {
  for (HeapRecordPage* page = heap->records; page != NULL; page = page->next) {
    if (page->active == HEAP_RECORDS) {
      continue;
    }
    for (size_t i = 0; i < HEAP_RECORDS; ++i) {
      if (page->spans[i].live == 0) {
        *out = (HeapLocation){page, &page->spans[i]};
        return HEAP_OK;
      }
    }
    return HEAP_CORRUPT;
  }
  VmRegion region;
  HeapStatus status = allocation_status(vm_arena_allocate(heap->arena, PMM_PAGE_SIZE, &region));
  if (status != HEAP_OK) {
    return status;
  }
  HeapRecordPage* page = (HeapRecordPage*)(uintptr_t)region.address;
  page->region = region;
  page->next = heap->records;
  page->active = 0;
  heap->records = page;
  heap->stats.metadata_bytes += PMM_PAGE_SIZE;
  *out = (HeapLocation){page, &page->spans[0]};
  return HEAP_OK;
}

static HeapStatus discard_empty_page(KernelHeap* heap, HeapRecordPage* page) {
  if (page->active != 0) {
    return HEAP_OK;
  }
  HeapRecordPage** link = &heap->records;
  while (*link != NULL && *link != page) {
    link = &(*link)->next;
  }
  if (*link == NULL) {
    return HEAP_CORRUPT;
  }
  HeapRecordPage* next = page->next;
  if (vm_arena_free(heap->arena, page->region) != VM_ARENA_OK) {
    return HEAP_CORRUPT;
  }
  *link = next;
  heap->stats.metadata_bytes -= PMM_PAGE_SIZE;
  return HEAP_OK;
}

static HeapStatus allocate_slot(KernelHeap* heap, HeapSpan* span, void** out_block) {
  uintptr_t address = (uintptr_t)span->data.address;
  size_t bytes = span->data.size;
  if (span->slot_size != 0) {
    bytes = span->slot_size;
    size_t capacity = PMM_PAGE_SIZE / bytes;
    size_t index = 0;
    while (index < capacity && slot_is_used(span, index)) {
      ++index;
    }
    if (index == capacity) {
      return HEAP_CORRUPT;
    }
    span->bitmap[index / HEAP_BITMAP_BITS] |= slot_mask(index);
    address += index * bytes;
    // Reset a reused slot without modifying neighboring allocations.
    volatile unsigned char* block = (volatile unsigned char*)address;
    for (size_t i = 0; i < bytes; ++i) {
      block[i] = 0;
    }
  }
  ++span->live;
  ++heap->stats.allocations;
  heap->stats.slot_bytes += bytes;
  *out_block = (void*)address;
  return HEAP_OK;
}

static HeapStatus locate_slot(const HeapSpan* span, uintptr_t address, size_t* out_index) {
  size_t offset = address - span->data.address;
  if (span->slot_size == 0) {
    if (offset != 0) {
      return HEAP_INVALID_BLOCK;
    }
    *out_index = 0;
    return HEAP_OK;
  }
  if (offset % span->slot_size != 0) {
    return HEAP_INVALID_BLOCK;
  }
  size_t index = offset / span->slot_size;
  if (!slot_is_used(span, index)) {
    return HEAP_INVALID_BLOCK;
  }
  *out_index = index;
  return HEAP_OK;
}

static bool slot_is_used(const HeapSpan* span, size_t index) {
  return (span->bitmap[index / HEAP_BITMAP_BITS] & slot_mask(index)) != 0;
}

static uint64_t slot_mask(size_t index) {
  return UINT64_C(1) << (index % HEAP_BITMAP_BITS);
}

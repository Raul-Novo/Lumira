// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>

#include "lumira/vm_arena.h"

typedef struct KernelHeap KernelHeap;

enum {
  HEAP_ALIGNMENT = 16
};

typedef enum HeapStatus {
  HEAP_OK,
  HEAP_INVALID_ARGUMENT,
  HEAP_INVALID_BLOCK,
  HEAP_SIZE_OVERFLOW,
  HEAP_NO_VIRTUAL_SPACE,
  HEAP_OUT_OF_MEMORY,
  HEAP_GENERATION_LIMIT,
  HEAP_IN_USE,
  HEAP_CORRUPT,
} HeapStatus;

typedef struct HeapStats {
  size_t allocations;
  size_t slot_bytes;  // Live blocks rounded to their slot or region size.
  size_t backing_bytes;  // Mapped data, including unused slots and region padding.
  size_t metadata_bytes;  // Heap handle and record pages, excluding the arena's own costs.
} HeapStats;

// BSP/IF=0, serialized. The arena must outlive the heap and its mappings must
// be active during all heap calls. The heap exclusively owns its arena regions.
// Output storage is accessible and disjoint from private storage. Outputs are
// unchanged on failure. CORRUPT is a fatal invariant failure.
[[nodiscard]] HeapStatus heap_create(VmArena* arena, KernelHeap** out_heap);

// Returns a zeroed, 16-byte-aligned block of at least the requested bytes.
// Allocation failures leave live blocks and heap statistics unchanged.
[[nodiscard]] HeapStatus heap_allocate(KernelHeap* heap, size_t bytes, void** out_block);

// Return the exact base of a currently owned block. Interior, foreign and
// already unallocated addresses are rejected. A freed address can be reused.
[[nodiscard]] HeapStatus heap_free(KernelHeap* heap, void* block);
[[nodiscard]] HeapStatus heap_get_stats(const KernelHeap* heap, HeapStats* out_stats);
[[nodiscard]] HeapStatus heap_destroy(KernelHeap* heap);  // Empty only; invalidates handle.

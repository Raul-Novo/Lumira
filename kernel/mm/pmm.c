// SPDX-License-Identifier: MIT
#include "lumira/pmm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/memory_map.h"

typedef struct PmmRange {
  uint64_t base;
  uint64_t pages;
  uint64_t first;
} PmmRange;

struct Pmm {
  uint64_t signature;
  size_t storage_bytes;
  size_t range_count;
  size_t word_count;
  size_t next_word;
  uint64_t total_pages;
  uint64_t reserved_pages;
  uint64_t allocated_pages;
  uint64_t metadata_first;
  uint64_t metadata_physical;
};

typedef struct PmmLayout {
  size_t bytes;
  size_t ranges;
  size_t words;
  uint64_t pages;
} PmmLayout;

static const uint64_t k_signature = UINT64_C(0x4c554d495241504d);
enum {
  PMM_WORD_BITS = 64
};

static_assert(sizeof(Pmm) % _Alignof(PmmRange) == 0, "Range alignment");
static_assert(sizeof(PmmRange) % _Alignof(uint64_t) == 0, "Bitmap alignment");

static PmmStatus layout_for(size_t ranges, uint64_t pages, PmmLayout* out_layout);
static PmmStatus scan_map(const MemoryRange* ranges, size_t count, PmmLayout* out_layout);
static bool overlaps(uintptr_t first, size_t first_size, uintptr_t second, size_t second_size);
static bool state_is_valid(const Pmm* pmm);
static const PmmRange* range_data(const Pmm* pmm);
static const uint64_t* bitmap_data(const Pmm* pmm);
static uint64_t* mutable_bitmap(Pmm* pmm);
static const PmmRange* range_for_physical(const Pmm* pmm, uint64_t physical);
static const PmmRange* range_for_index(const Pmm* pmm, uint64_t index);
static PmmStatus allocate_in_word(Pmm* pmm, size_t word, uint64_t* out_physical);

PmmStatus
pmm_requirements(const MemoryRange* ranges, size_t count, PmmRequirements* out_requirements) {
  if (out_requirements == NULL) {
    return PMM_INVALID_ARGUMENT;
  }
  PmmLayout layout;
  PmmStatus status = scan_map(ranges, count, &layout);
  if (status != PMM_OK) {
    return status;
  }
  *out_requirements = (PmmRequirements){layout.bytes, layout.pages};
  return PMM_OK;
}

PmmStatus pmm_initialize(const MemoryRange* ranges,
                         size_t count,
                         void* storage,
                         size_t capacity,
                         uint64_t storage_physical,
                         Pmm** out_pmm) {
  if (storage == NULL || out_pmm == NULL || (uintptr_t)storage % PMM_PAGE_SIZE != 0 ||
      storage_physical % PMM_PAGE_SIZE != 0) {
    return PMM_INVALID_ARGUMENT;
  }
  PmmLayout layout;
  PmmStatus status = scan_map(ranges, count, &layout);
  if (status != PMM_OK) {
    return status;
  }
  if (capacity < layout.bytes) {
    return PMM_BUFFER_TOO_SMALL;
  }
  if (layout.bytes > UINTPTR_MAX - (uintptr_t)storage ||
      overlaps((uintptr_t)storage, layout.bytes, (uintptr_t)ranges, count * sizeof *ranges) ||
      overlaps((uintptr_t)storage, layout.bytes, (uintptr_t)out_pmm, sizeof *out_pmm) ||
      overlaps((uintptr_t)ranges, count * sizeof *ranges, (uintptr_t)out_pmm, sizeof *out_pmm)) {
    return PMM_INVALID_ARGUMENT;
  }
  uint64_t first = 0;
  uint64_t metadata_first = UINT64_MAX;
  for (size_t i = 0; i < count; ++i) {
    if (ranges[i].kind != MEMORY_USABLE) {
      continue;
    }
    if (storage_physical >= ranges[i].base && layout.bytes <= ranges[i].length &&
        storage_physical - ranges[i].base <= ranges[i].length - layout.bytes) {
      metadata_first = first + ((storage_physical - ranges[i].base) / PMM_PAGE_SIZE);
    }
    first += ranges[i].length / PMM_PAGE_SIZE;
  }
  if (metadata_first == UINT64_MAX) {
    return PMM_INVALID_STORAGE;
  }
  // No failure paths beyond this point: commit the privately owned storage.
  Pmm* pmm = storage;
  *pmm = (Pmm){.storage_bytes = layout.bytes,
               .range_count = layout.ranges,
               .word_count = layout.words,
               .total_pages = layout.pages,
               .reserved_pages = layout.bytes / PMM_PAGE_SIZE,
               .metadata_first = metadata_first,
               .metadata_physical = storage_physical};
  PmmRange* copied = (PmmRange*)((unsigned char*)storage + sizeof *pmm);
  uint64_t* bitmap = (uint64_t*)(copied + layout.ranges);
  size_t destination = 0;
  first = 0;
  for (size_t i = 0; i < count; ++i) {
    if (ranges[i].kind == MEMORY_USABLE) {
      uint64_t pages = ranges[i].length / PMM_PAGE_SIZE;
      copied[destination++] = (PmmRange){ranges[i].base, pages, first};
      first += pages;
    }
  }
  for (size_t i = 0; i < layout.words; ++i) {
    bitmap[i] = 0;
  }
  unsigned int tail = (unsigned int)(layout.pages % PMM_WORD_BITS);
  if (tail != 0) {
    bitmap[layout.words - 1] = UINT64_MAX << tail;
  }
  for (uint64_t i = metadata_first; i < metadata_first + pmm->reserved_pages; ++i) {
    bitmap[i / PMM_WORD_BITS] |= UINT64_C(1) << (i % PMM_WORD_BITS);
  }
  pmm->signature = k_signature;
  *out_pmm = pmm;
  return PMM_OK;
}

PmmStatus pmm_allocate(Pmm* pmm, uint64_t* out_physical) {
  if (pmm == NULL || out_physical == NULL) {
    return PMM_INVALID_ARGUMENT;
  }
  if (!state_is_valid(pmm)) {
    return PMM_CORRUPT;
  }
  if (overlaps((uintptr_t)pmm, pmm->storage_bytes, (uintptr_t)out_physical, sizeof *out_physical)) {
    return PMM_INVALID_ARGUMENT;
  }
  if (pmm->allocated_pages == pmm->total_pages - pmm->reserved_pages) {
    return PMM_OUT_OF_MEMORY;
  }
  const uint64_t* bitmap = bitmap_data(pmm);
  size_t word = pmm->next_word;
  for (size_t scanned = 0; scanned < pmm->word_count; ++scanned) {
    if (bitmap[word] != UINT64_MAX) {
      return allocate_in_word(pmm, word, out_physical);
    }
    word = word + 1 == pmm->word_count ? 0 : word + 1;
  }
  return PMM_CORRUPT;  // Counters claimed free pages but no free bit exists.
}

PmmStatus pmm_free(Pmm* pmm, uint64_t physical) {
  if (pmm == NULL || physical % PMM_PAGE_SIZE != 0) {
    return PMM_INVALID_ARGUMENT;
  }
  if (!state_is_valid(pmm)) {
    return PMM_CORRUPT;
  }
  const PmmRange* range = range_for_physical(pmm, physical);
  if (range == NULL) {
    return PMM_NOT_MANAGED;
  }
  uint64_t offset = (physical - range->base) / PMM_PAGE_SIZE;
  if (range->first >= pmm->total_pages || offset >= pmm->total_pages - range->first) {
    return PMM_CORRUPT;
  }
  uint64_t index = range->first + offset;
  if (index >= pmm->metadata_first && index - pmm->metadata_first < pmm->reserved_pages) {
    return PMM_RESERVED_PAGE;
  }
  uint64_t* bitmap = mutable_bitmap(pmm);
  uint64_t mask = UINT64_C(1) << (index % PMM_WORD_BITS);
  if ((bitmap[index / PMM_WORD_BITS] & mask) == 0) {
    return PMM_NOT_ALLOCATED;
  }
  if (pmm->allocated_pages == 0) {
    return PMM_CORRUPT;
  }
  bitmap[index / PMM_WORD_BITS] &= ~mask;
  --pmm->allocated_pages;
  pmm->next_word = (size_t)(index / PMM_WORD_BITS);
  return PMM_OK;
}

PmmStatus pmm_get_stats(const Pmm* pmm, PmmStats* out_stats) {
  if (pmm == NULL || out_stats == NULL) {
    return PMM_INVALID_ARGUMENT;
  }
  if (!state_is_valid(pmm)) {
    return PMM_CORRUPT;
  }
  if (overlaps((uintptr_t)pmm, pmm->storage_bytes, (uintptr_t)out_stats, sizeof *out_stats)) {
    return PMM_INVALID_ARGUMENT;
  }
  *out_stats = (PmmStats){pmm->total_pages,
                          pmm->reserved_pages,
                          pmm->allocated_pages,
                          pmm->total_pages - pmm->reserved_pages - pmm->allocated_pages};
  return PMM_OK;
}

PmmStatus pmm_check(const Pmm* pmm) {
  if (pmm == NULL) {
    return PMM_INVALID_ARGUMENT;
  }
  if (!state_is_valid(pmm)) {
    return PMM_CORRUPT;
  }
  const PmmRange* ranges = range_data(pmm);
  uint64_t first = 0;
  uint64_t previous_end = 0;
  for (size_t i = 0; i < pmm->range_count; ++i) {
    const PmmRange* range = &ranges[i];
    if (range->base % PMM_PAGE_SIZE != 0 || range->base < previous_end || range->pages == 0 ||
        range->pages > (UINT64_MAX - range->base) / PMM_PAGE_SIZE || range->first != first ||
        range->pages > pmm->total_pages - first) {
      return PMM_CORRUPT;
    }
    first += range->pages;
    previous_end = range->base + (range->pages * PMM_PAGE_SIZE);
  }
  const PmmRange* metadata = range_for_physical(pmm, pmm->metadata_physical);
  if (first != pmm->total_pages || metadata == NULL ||
      pmm->metadata_first !=
          metadata->first + ((pmm->metadata_physical - metadata->base) / PMM_PAGE_SIZE) ||
      pmm->reserved_pages > metadata->pages - (pmm->metadata_first - metadata->first)) {
    return PMM_CORRUPT;
  }
  const uint64_t* bitmap = bitmap_data(pmm);
  uint64_t free_pages = 0;
  unsigned int tail = (unsigned int)(pmm->total_pages % PMM_WORD_BITS);
  if (tail != 0 &&
      (bitmap[pmm->word_count - 1] | (UINT64_MAX >> (PMM_WORD_BITS - tail))) != UINT64_MAX) {
    return PMM_CORRUPT;
  }
  for (size_t i = 0; i < pmm->word_count; ++i) {
    uint64_t bits = ~bitmap[i];
    while (bits != 0) {
      bits &= bits - 1U;
      ++free_pages;
    }
  }
  for (uint64_t i = pmm->metadata_first; i < pmm->metadata_first + pmm->reserved_pages; ++i) {
    if ((bitmap[i / PMM_WORD_BITS] & (UINT64_C(1) << (i % PMM_WORD_BITS))) == 0) {
      return PMM_CORRUPT;
    }
  }
  if (free_pages != pmm->total_pages - pmm->reserved_pages - pmm->allocated_pages) {
    return PMM_CORRUPT;
  }
  return PMM_OK;
}

static PmmStatus layout_for(size_t ranges, uint64_t pages, PmmLayout* out_layout) {
  if (ranges == 0 || pages == 0) {
    return PMM_INVALID_MAP;
  }
  uint64_t words = (pages / PMM_WORD_BITS) + (pages % PMM_WORD_BITS != 0 ? 1U : 0U);
  if (ranges > (SIZE_MAX - sizeof(Pmm)) / sizeof(PmmRange)) {
    return PMM_SIZE_OVERFLOW;
  }
  size_t bytes = sizeof(Pmm) + (ranges * sizeof(PmmRange));
  if (words > (SIZE_MAX - bytes) / sizeof(uint64_t)) {
    return PMM_SIZE_OVERFLOW;
  }
  bytes += (size_t)words * sizeof(uint64_t);
  if (bytes > SIZE_MAX - (PMM_PAGE_SIZE - 1U)) {
    return PMM_SIZE_OVERFLOW;
  }
  bytes = (bytes + PMM_PAGE_SIZE - 1U) & ~(size_t)(PMM_PAGE_SIZE - 1U);
  *out_layout = (PmmLayout){bytes, ranges, (size_t)words, pages};
  return PMM_OK;
}

static PmmStatus scan_map(const MemoryRange* ranges, size_t count, PmmLayout* out_layout) {
  if (ranges == NULL || count == 0 || count > SIZE_MAX / sizeof *ranges) {
    return PMM_INVALID_ARGUMENT;
  }
  uint64_t previous_end = 0;
  uint64_t pages = 0;
  size_t usable_ranges = 0;
  for (size_t i = 0; i < count; ++i) {
    const MemoryRange* range = &ranges[i];
    if (range->length == 0 || range->length > UINT64_MAX - range->base ||
        range->base < previous_end) {
      return PMM_INVALID_MAP;
    }
    previous_end = range->base + range->length;
    if (range->kind == MEMORY_USABLE) {
      if (range->base % PMM_PAGE_SIZE != 0 || range->length % PMM_PAGE_SIZE != 0) {
        return PMM_INVALID_MAP;
      }
      // Disjoint, non-overflowing byte ranges also bound the sum of page counts.
      pages += range->length / PMM_PAGE_SIZE;
      ++usable_ranges;
    }
  }
  return layout_for(usable_ranges, pages, out_layout);
}

static bool overlaps(uintptr_t first, size_t first_size, uintptr_t second, size_t second_size) {
  if (first <= second) {
    return second - first < first_size;
  }
  return first - second < second_size;
}

static bool state_is_valid(const Pmm* pmm) {
  if (pmm->signature != k_signature) {
    return false;
  }
  PmmLayout layout;
  return (layout_for(pmm->range_count, pmm->total_pages, &layout) == PMM_OK &&
          layout.bytes == pmm->storage_bytes && layout.words == pmm->word_count &&
          pmm->next_word < pmm->word_count && pmm->reserved_pages == layout.bytes / PMM_PAGE_SIZE &&
          pmm->reserved_pages <= pmm->total_pages &&
          pmm->metadata_first <= pmm->total_pages - pmm->reserved_pages &&
          pmm->allocated_pages <= pmm->total_pages - pmm->reserved_pages &&
          pmm->metadata_physical % PMM_PAGE_SIZE == 0) != 0;
}

static const PmmRange* range_data(const Pmm* pmm) {
  return (const PmmRange*)((const unsigned char*)pmm + sizeof *pmm);
}

static const uint64_t* bitmap_data(const Pmm* pmm) {
  return (const uint64_t*)(range_data(pmm) + pmm->range_count);
}

static uint64_t* mutable_bitmap(Pmm* pmm) {
  return (uint64_t*)((unsigned char*)pmm + sizeof *pmm + (pmm->range_count * sizeof(PmmRange)));
}

static const PmmRange* range_for_physical(const Pmm* pmm, uint64_t physical) {
  const PmmRange* ranges = range_data(pmm);
  size_t low = 0;
  size_t high = pmm->range_count;
  while (low < high) {
    size_t middle = low + ((high - low) / 2);
    if (physical < ranges[middle].base) {
      high = middle;
    } else if ((physical - ranges[middle].base) / PMM_PAGE_SIZE >= ranges[middle].pages) {
      low = middle + 1;
    } else {
      return &ranges[middle];
    }
  }
  return NULL;
}

static const PmmRange* range_for_index(const Pmm* pmm, uint64_t index) {
  const PmmRange* ranges = range_data(pmm);
  size_t low = 0;
  size_t high = pmm->range_count;
  while (low < high) {
    size_t middle = low + ((high - low) / 2);
    if (index < ranges[middle].first) {
      high = middle;
    } else if (index - ranges[middle].first >= ranges[middle].pages) {
      low = middle + 1;
    } else {
      return &ranges[middle];
    }
  }
  return NULL;
}

static PmmStatus allocate_in_word(Pmm* pmm, size_t word, uint64_t* out_physical) {
  uint64_t* bitmap = mutable_bitmap(pmm);
  unsigned int bit = 0;
  while ((bitmap[word] & (UINT64_C(1) << bit)) != 0) {
    ++bit;
  }
  uint64_t index = ((uint64_t)word * PMM_WORD_BITS) + bit;
  const PmmRange* range = range_for_index(pmm, index);
  if (index >= pmm->total_pages || range == NULL ||
      (index >= pmm->metadata_first && index - pmm->metadata_first < pmm->reserved_pages)) {
    return PMM_CORRUPT;
  }
  uint64_t offset = index - range->first;
  if (range->base % PMM_PAGE_SIZE != 0 || offset > (UINT64_MAX - range->base) / PMM_PAGE_SIZE) {
    return PMM_CORRUPT;
  }
  uint64_t physical = range->base + (offset * PMM_PAGE_SIZE);
  bitmap[word] |= UINT64_C(1) << bit;
  ++pmm->allocated_pages;
  pmm->next_word = word;
  *out_physical = physical;
  return PMM_OK;
}

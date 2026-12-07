// SPDX-License-Identifier: MIT
#include "user_pe.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/bytes.h"
#include "lumira/pmm.h"
#include "lumira/user_image.h"
#include "lumira/vmm.h"
#include "pe64.h"

enum {
  NATIVE_SUBSYSTEM = 1,
  EXCEPTION_DIRECTORY = 3,
  DEBUG_DIRECTORY = 6,
  MAX_STACK_BYTES = 1024 * 1024
};
static const uint64_t k_stack_top = UINT64_C(0x00007ffffffe0000);
static const uint64_t k_file_required = UINT64_C(0x0003);  // Executable, relocations stripped.
static const uint64_t k_file_dll = UINT64_C(0x2000);
static const uint64_t k_dynamic_features = UINT64_C(0x4060);  // High entropy, ASLR, CFG.

static uint64_t page_span(uint64_t bytes);
static bool read_sections(const Pe64Headers* pe,
                          size_t size,
                          uint64_t alignment,
                          uint64_t image_bytes,
                          UserPeLayout* layout);
static bool check_directories(const Pe64Headers* pe, const UserPeLayout* layout);

bool user_pe_layout(const unsigned char* file, size_t size, UserPeLayout* out) {
  Pe64Headers pe;
  if (out == NULL || size > USER_IMAGE_MAX_BYTES || !pe64_headers(file, size, &pe) ||
      pe.section_count > USER_PE_MAX_SECTIONS ||
      (pe.characteristics & k_file_required) != k_file_required ||
      (pe.characteristics & k_file_dll) != 0) {
    return false;
  }
  const unsigned char* opt = pe.optional;
  uint64_t alignment = bytes_read_le(opt + 36, 4);
  uint64_t base = bytes_read_le(opt + 24, 8);
  uint64_t image_bytes = bytes_read_le(opt + 56, 4);
  uint64_t header_bytes = bytes_read_le(opt + 60, 4);
  uint64_t stack_bytes = bytes_read_le(opt + 72, 8);
  uint64_t entry_offset = bytes_read_le(opt + 16, 4);
  if (bytes_read_le(opt + 32, 4) != PMM_PAGE_SIZE || alignment < 512 || alignment > PMM_PAGE_SIZE ||
      (alignment & (alignment - 1U)) != 0 || bytes_read_le(opt + 68, 2) != NATIVE_SUBSYSTEM ||
      (bytes_read_le(opt + 70, 2) & k_dynamic_features) != 0 || base < 65536 || base % 65536 != 0 ||
      image_bytes <= PMM_PAGE_SIZE || image_bytes > USER_IMAGE_MAX_BYTES ||
      image_bytes % PMM_PAGE_SIZE != 0 || header_bytes < pe.table_end ||
      header_bytes > PMM_PAGE_SIZE || header_bytes > size || header_bytes % alignment != 0 ||
      stack_bytes < PMM_PAGE_SIZE || stack_bytes > MAX_STACK_BYTES ||
      bytes_read_le(opt + 80, 8) > stack_bytes || entry_offset >= image_bytes) {
    return false;
  }
  uint64_t stack_span = page_span(stack_bytes);
  uint64_t guard = k_stack_top - stack_span - PMM_PAGE_SIZE;
  if (base >= guard || image_bytes > guard - base) {
    return false;
  }
  UserPeLayout layout = {.base = base,
                         .entry = base + entry_offset,
                         .stack_top = k_stack_top,
                         .stack_span = stack_span,
                         .count = 1};
  layout.regions[0] = (UserPeRegion){0, PMM_PAGE_SIZE, 0, (size_t)header_bytes, VMM_READ_ONLY};
  if (!read_sections(&pe, size, alignment, image_bytes, &layout) ||
      !check_directories(&pe, &layout)) {
    return false;
  }
  *out = layout;
  return true;
}

static uint64_t page_span(uint64_t bytes) {
  return ((bytes + PMM_PAGE_SIZE - 1U) / PMM_PAGE_SIZE) * PMM_PAGE_SIZE;
}

static bool read_sections(const Pe64Headers* pe,
                          size_t size,
                          uint64_t alignment,
                          uint64_t image_bytes,
                          UserPeLayout* layout) {
  uint64_t end = PMM_PAGE_SIZE;
  uint64_t raw_end = layout->regions[0].bytes;
  uint64_t entry = layout->entry - layout->base;
  bool entry_valid = false;
  for (size_t i = 0; i < pe->section_count; ++i) {
    Pe64Section section = pe64_section(pe, i);
    uint64_t span = page_span(section.size);
    const uint64_t execute_write = PE_SECTION_EXECUTE | PE_SECTION_WRITE;
    if (section.size == 0 || section.offset < end || section.offset % PMM_PAGE_SIZE != 0 ||
        section.offset > image_bytes || span > image_bytes - section.offset ||
        (section.flags & PE_SECTION_READ) == 0 ||
        (section.flags & execute_write) == execute_write ||
        (section.raw_size == 0 && section.raw_offset != 0)) {
      return false;
    }
    if (section.raw_size != 0) {
      if (section.raw_offset < raw_end || section.raw_offset > size ||
          section.raw_size > size - section.raw_offset || section.raw_offset % alignment != 0 ||
          section.raw_size % alignment != 0) {
        return false;
      }
      raw_end = section.raw_offset + section.raw_size;
    }
    uint64_t initialized = section.raw_size < section.size ? section.raw_size : section.size;
    VmmAccess access = VMM_READ_ONLY;
    if ((section.flags & PE_SECTION_EXECUTE) != 0) {
      access = VMM_READ_EXECUTE;
      if (entry >= section.offset && entry - section.offset < initialized) {
        entry_valid = true;
      }
    } else if ((section.flags & PE_SECTION_WRITE) != 0) {
      access = VMM_READ_WRITE;
    }
    layout->regions[layout->count++] = (UserPeRegion){section.offset,
                                                      span,
                                                      (size_t)section.raw_offset,
                                                      (size_t)initialized,
                                                      access};
    end = section.offset + span;
  }
  return (entry_valid && end == image_bytes) != 0;
}

static bool check_directories(const Pe64Headers* pe, const UserPeLayout* layout) {
  uint64_t count = bytes_read_le(pe->optional + 108, 4);
  if (count > PE64_STANDARD_DIRECTORIES ||
      count > (pe->optional_size - PE64_OPTIONAL_PREFIX) / PE64_DIRECTORY_BYTES) {
    return false;
  }
  for (size_t i = 0; i < count; ++i) {
    const unsigned char* directory =
        pe->optional + PE64_OPTIONAL_PREFIX + (i * PE64_DIRECTORY_BYTES);
    uint64_t offset = bytes_read_le(directory, 4);
    uint64_t bytes = bytes_read_le(directory + 4, 4);
    if (offset == 0 && bytes == 0) {
      continue;
    }
    if (offset == 0 || bytes == 0 || (i != EXCEPTION_DIRECTORY && i != DEBUG_DIRECTORY)) {
      return false;
    }
    bool found = false;
    for (size_t j = 1; j < layout->count; ++j) {
      const UserPeRegion* region = &layout->regions[j];
      if (region->access == VMM_READ_ONLY && offset >= region->offset &&
          offset - region->offset < region->bytes &&
          bytes <= region->bytes - (offset - region->offset)) {
        found = true;
        break;
      }
    }
    if (!found) {
      return false;
    }
  }
  return true;
}

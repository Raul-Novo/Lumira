// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../loader/pe64.h"
#include "lumira/bytes.h"
#include "lumira/kernel_image.h"
#include "lumira/vmm.h"

static bool read_regions(const Pe64Headers* headers, uint64_t entry, KernelImage* image);

bool kernel_image_layout(const unsigned char* headers, size_t bytes, KernelImage* out_image) {
  Pe64Headers pe;
  if (out_image == NULL || bytes > KERNEL_IMAGE_HEADER_BYTES ||
      !pe64_headers(headers, bytes, &pe) || pe.section_count > KERNEL_IMAGE_MAX_SECTIONS ||
      pe.optional_size <
          PE64_OPTIONAL_PREFIX + (PE64_STANDARD_DIRECTORIES * PE64_DIRECTORY_BYTES)) {
    return false;
  }
  const unsigned char* opt = pe.optional;
  uint64_t base = bytes_read_le(opt + 24, 8);
  uint64_t image_size = bytes_read_le(opt + 56, 4);
  uint64_t header_size = bytes_read_le(opt + 60, 4);
  if (bytes_read_le(opt + 32, 4) != 4096 || bytes_read_le(opt + 68, 2) != 1 ||
      base != UINT64_C(0xffffffff80000000) || image_size == 0 || image_size % 4096 != 0 ||
      image_size > UINT64_MAX - base || header_size > bytes || header_size < pe.table_end ||
      header_size > image_size) {
    return false;
  }
  KernelImage image = {.base = base, .size = image_size, .region_count = 1};
  image.regions[0] = (KernelImageRegion){0, 4096, VMM_READ_ONLY};
  if (!read_regions(&pe, bytes_read_le(opt + 16, 4), &image)) {
    return false;
  }
  *out_image = image;
  return true;
}

static bool read_regions(const Pe64Headers* headers, uint64_t entry, KernelImage* image) {
  uint64_t end = 4096;
  bool executable_entry = false;
  for (size_t i = 0; i < headers->section_count; ++i) {
    Pe64Section section = pe64_section(headers, i);
    uint64_t rounded = (section.size + 4095U) & ~UINT64_C(4095);
    if (section.size == 0 || section.offset < end || section.offset % 4096 != 0 ||
        section.offset > image->size || rounded > image->size - section.offset ||
        (section.flags & PE_SECTION_READ) == 0 ||
        (section.flags & (PE_SECTION_EXECUTE | PE_SECTION_WRITE)) ==
            (PE_SECTION_EXECUTE | PE_SECTION_WRITE)) {
      return false;
    }
    VmmAccess access = VMM_READ_ONLY;
    if ((section.flags & PE_SECTION_EXECUTE) != 0) {
      access = VMM_READ_EXECUTE;
      if (entry >= section.offset && entry - section.offset < section.size) {
        executable_entry = true;
      }
    } else if ((section.flags & PE_SECTION_WRITE) != 0) {
      access = VMM_READ_WRITE;
    }
    image->regions[image->region_count++] = (KernelImageRegion){section.offset, rounded, access};
    end = section.offset + rounded;
  }
  return executable_entry;
}

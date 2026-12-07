// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
  PE64_OPTIONAL_PREFIX = 112,
  PE64_DIRECTORY_BYTES = 8,
  PE64_STANDARD_DIRECTORIES = 16,
};

#define PE_SECTION_EXECUTE UINT64_C(0x20000000)
#define PE_SECTION_READ UINT64_C(0x40000000)
#define PE_SECTION_WRITE UINT64_C(0x80000000)

typedef struct Pe64Headers {
  const unsigned char* optional;
  const unsigned char* sections;
  size_t optional_size;
  size_t section_count;
  size_t table_end;
  uint64_t characteristics;
} Pe64Headers;

typedef struct Pe64Section {
  uint64_t offset;
  uint64_t size;
  uint64_t raw_offset;
  uint64_t raw_size;
  uint64_t flags;
} Pe64Section;

// The caller retains the input while using the decoded view.
[[nodiscard]] bool pe64_headers(const unsigned char* bytes, size_t size, Pe64Headers* out);
// Index must be within the validated section table.
[[nodiscard]] Pe64Section pe64_section(const Pe64Headers* headers, size_t index);

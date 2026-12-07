// SPDX-License-Identifier: MIT
#include "pe64.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/bytes.h"

enum {
  DOS_HEADER_BYTES = 64,
  COFF_PREFIX_BYTES = 24,
  SECTION_BYTES = 40
};

bool pe64_headers(const unsigned char* bytes, size_t size, Pe64Headers* out) {
  if (bytes == NULL || out == NULL || size < DOS_HEADER_BYTES ||
      bytes_read_le(bytes, 2) != 0x5a4d) {
    return false;
  }
  uint64_t pe = bytes_read_le(bytes + 0x3c, 4);
  if (pe < DOS_HEADER_BYTES || pe > size - COFF_PREFIX_BYTES ||
      bytes_read_le(bytes + pe, 4) != 0x4550 || bytes_read_le(bytes + pe + 4, 2) != 0x8664) {
    return false;
  }
  size_t count = (size_t)bytes_read_le(bytes + pe + 6, 2);
  size_t optional_size = (size_t)bytes_read_le(bytes + pe + 20, 2);
  size_t optional = (size_t)pe + COFF_PREFIX_BYTES;
  if (count == 0 || optional_size < PE64_OPTIONAL_PREFIX || optional_size > size - optional ||
      count > (size - optional - optional_size) / SECTION_BYTES ||
      bytes_read_le(bytes + optional, 2) != 0x20b) {
    return false;
  }
  size_t sections = optional + optional_size;
  *out = (Pe64Headers){bytes + optional,
                       bytes + sections,
                       optional_size,
                       count,
                       sections + (count * SECTION_BYTES),
                       bytes_read_le(bytes + pe + 22, 2)};
  return true;
}

Pe64Section pe64_section(const Pe64Headers* headers, size_t index) {
  const unsigned char* section = headers->sections + (index * SECTION_BYTES);
  uint64_t size = bytes_read_le(section + 8, 4);
  uint64_t raw = bytes_read_le(section + 16, 4);
  return (Pe64Section){bytes_read_le(section + 12, 4),
                       size != 0 ? size : raw,
                       bytes_read_le(section + 20, 4),
                       raw,
                       bytes_read_le(section + 36, 4)};
}

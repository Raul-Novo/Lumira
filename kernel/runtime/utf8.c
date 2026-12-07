// SPDX-License-Identifier: MIT
#include "lumira/utf8.h"

#include <stddef.h>
#include <stdint.h>

typedef struct Utf8Lead {
  uint32_t payload;
  uint8_t length;
  uint8_t lower;
  uint8_t upper;
} Utf8Lead;

static Utf8Lead decode_lead(uint8_t first);

size_t utf8_next(const char* bytes, size_t available, uint32_t* out_scalar) {
  if (bytes == NULL || available == 0 || out_scalar == NULL) {
    return 0;
  }
  Utf8Lead lead = decode_lead((uint8_t)bytes[0]);
  uint32_t scalar = lead.payload;
  for (size_t i = 1; i < lead.length; ++i) {
    if (i == available) {
      *out_scalar = UTF8_REPLACEMENT;
      return i;
    }
    uint8_t next = (uint8_t)bytes[i];
    if (next < lead.lower || next > lead.upper) {
      *out_scalar = UTF8_REPLACEMENT;
      return i;
    }
    scalar = (scalar << 6U) | (next & 0x3fU);
    lead.lower = 0x80;
    lead.upper = 0xbf;
  }
  *out_scalar = scalar;
  return lead.length;
}

static Utf8Lead decode_lead(uint8_t first) {
  if (first < 0x80U) {
    return (Utf8Lead){first, 1, 0, 0};
  }
  if (first >= 0xc2U && first <= 0xdfU) {
    return (Utf8Lead){first & 0x1fU, 2, 0x80, 0xbf};
  }
  if (first >= 0xe0U && first <= 0xefU) {
    // Restrict the second byte to reject overlong encodings and surrogates.
    return (Utf8Lead){first & 0x0fU, 3, first == 0xe0U ? 0xa0 : 0x80, first == 0xedU ? 0x9f : 0xbf};
  }
  if (first >= 0xf0U && first <= 0xf4U) {
    // The last valid scalar is U+10FFFF.
    return (Utf8Lead){first & 0x07U, 4, first == 0xf0U ? 0x90 : 0x80, first == 0xf4U ? 0x8f : 0xbf};
  }
  return (Utf8Lead){UTF8_REPLACEMENT, 1, 0, 0};
}

// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
  UTF8_REPLACEMENT = 0xfffd
};

// Decode the first scalar from a bounded byte span. Ill-formed input emits
// U+FFFD and consumes the maximal valid prefix of the malformed sequence,
// or one byte if it has no valid prefix. Empty/invalid arguments return zero
// and leave the output unchanged.
[[nodiscard]] size_t utf8_next(const char* bytes, size_t available, uint32_t* out_scalar);

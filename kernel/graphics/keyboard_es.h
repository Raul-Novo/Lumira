// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/input.h"

typedef struct KeyboardEsText {
  uint32_t scalars[2];
  size_t count;
} KeyboardEsText;

// Subset sufficient for native search. The caller owns pending composition
// and supplies modifier state. Nonprintable keys produce an empty result.
[[nodiscard]] KeyboardEsText
keyboard_es_text(InputKey key, bool shifted, bool caps_lock, uint32_t* pending);

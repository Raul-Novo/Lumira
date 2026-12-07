// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/input.h"

typedef struct Ps2Decoder {
  uint8_t mouse[2];
  uint8_t mouse_used;
  uint8_t pause_remaining;
  bool key_extended;
  bool key_released;
} Ps2Decoder;

// Zero state starts both streams at a packet boundary. Feed one valid byte,
// tagged by the controller source. Unknown keys and partial packets emit nothing.
[[nodiscard]] bool
ps2_decode_byte(Ps2Decoder* decoder, bool auxiliary, uint8_t byte, InputEvent* out_event);

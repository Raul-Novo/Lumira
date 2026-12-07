// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>

#include "lumira/input.h"

typedef enum Ps2Status {
  PS2_OK,
  PS2_UNAVAILABLE,
  PS2_TIMEOUT,
  PS2_PROTOCOL_ERROR,
  PS2_CLOCK_ERROR,
} Ps2Status;

typedef enum Ps2ReadResult {
  PS2_EMPTY,
  PS2_PARTIAL,
  PS2_EVENT,
} Ps2ReadResult;

// BSP, IF=0, after HPET is ready. Invoke once and only with an ACPI-advertised
// 8042. Owns both ports for their full kernel lifetime on success.
[[nodiscard]] Ps2Status ps2_initialize(void);
// BSP, IF=0. Enable controller delivery after both IRQ routes are armed.
[[nodiscard]] Ps2Status ps2_enable_interrupts(void);
// Matching keyboard/mouse IRQ on the BSP with IF=0, before EOI. Read at most
// one byte. True means a decoded event or loss notification is now pending.
[[nodiscard]] bool ps2_interrupt(bool auxiliary);
// BSP, IF=0. Read a queued event, or poll one byte in fallback mode. Only
// PS2_EVENT changes the output. INPUT_RESET clears the consumer's held state.
[[nodiscard]] Ps2ReadResult ps2_read(InputEvent* out_event);

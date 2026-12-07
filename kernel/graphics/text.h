// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/framebuffer.h"

typedef enum UiFontSize {
  UI_FONT_LABEL,
  UI_FONT_DISPLAY,
  UI_FONT_HEADING,
  UI_FONT_CAPTION,
} UiFontSize;

typedef struct UiText {
  const char* utf8;
  size_t bytes;
  int32_t x;
  int32_t baseline;
  uint32_t rgb;
  UiFontSize size;
  uint16_t scale;
} UiText;

// A single left-to-right run in the native face, with a bounded UTF-8 span.
// Measurement returns the rounded advance in pixels. Invalid/unsupported
// scalars use the replacement glyph. No allocations or changes to outputs
// occur on invalid arguments.
[[nodiscard]] bool
text_measure(UiFontSize size, uint16_t scale, const char* utf8, size_t bytes, uint32_t* out_width);

// Blend the glyphs inside the supplied clip. The caller owns the surface.
[[nodiscard]] bool text_draw(const Framebuffer* frame, FrameRect clip, const UiText* text);

// SPDX-License-Identifier: MIT
#include "text.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "lumira/utf8.h"

typedef struct FontGlyph {
  uint32_t scalar;
  uint32_t offset;
  uint16_t advance_q6;
  int8_t left;
  int8_t top;
  uint8_t width;
  uint8_t height;
} FontGlyph;

typedef struct LatinComposition {
  uint32_t base;
  uint32_t mark;
  uint32_t composed;
} LatinComposition;

typedef struct FontFace {
  const FontGlyph* glyphs;
  const uint8_t* pixels;
  size_t count;
} FontFace;

#include "ui_font_data.inc"

typedef struct TextCursor {
  const char* utf8;
  size_t remaining;
  uint32_t advance;
} TextCursor;

enum {
  UI_SCALE_COUNT = 1 + ((DISPLAY_SCALE_MAX - DISPLAY_SCALE_DEFAULT) / DISPLAY_SCALE_STEP)
};
static_assert(sizeof k_ui_faces / sizeof k_ui_faces[0] == UI_SCALE_COUNT, "label scale atlas");
static_assert(sizeof k_heading_faces / sizeof k_heading_faces[0] == UI_SCALE_COUNT,
              "heading scale atlas");
static_assert(sizeof k_caption_faces / sizeof k_caption_faces[0] == UI_SCALE_COUNT,
              "caption scale atlas");
static_assert(sizeof k_display_faces / sizeof k_display_faces[0] == UI_SCALE_COUNT,
              "display scale atlas");

static bool valid_span(const char* utf8, size_t bytes);
static bool valid_clip(const FrameLayout* layout, FrameRect clip);
static const FontFace* select_face(UiFontSize size, uint16_t scale);
static const FontGlyph* next_glyph(const FontFace* face, TextCursor* cursor);
static uint32_t compose_latin(uint32_t base, uint32_t mark);
static uint32_t width_pixels(uint32_t advance);
static bool draw_glyph(const Framebuffer* frame,
                       FrameRect clip,
                       const UiText* text,
                       const FontFace* face,
                       const FontGlyph* glyph,
                       uint32_t next_x);

bool text_measure(UiFontSize size,
                  uint16_t scale,
                  const char* utf8,
                  size_t bytes,
                  uint32_t* out_width) {
  const FontFace* face = select_face(size, scale);
  if (face == NULL || out_width == NULL || !valid_span(utf8, bytes)) {
    return false;
  }
  TextCursor cursor = {utf8, bytes, 0};
  while (cursor.remaining != 0) {
    cursor.advance += next_glyph(face, &cursor)->advance_q6;
  }
  *out_width = width_pixels(cursor.advance);
  return true;
}

bool text_draw(const Framebuffer* frame, FrameRect clip, const UiText* text) {
  if (frame == NULL || text == NULL || !valid_clip(&frame->layout, clip) || text->rgb > 0xffffffU ||
      !valid_span(text->utf8, text->bytes)) {
    return false;
  }
  const FontFace* face = select_face(text->size, text->scale);
  if (face == NULL) {
    return false;
  }
  TextCursor cursor = {text->utf8, text->bytes, 0};
  while (cursor.remaining != 0) {
    const FontGlyph* glyph = next_glyph(face, &cursor);
    if (!draw_glyph(frame, clip, text, face, glyph, width_pixels(cursor.advance))) {
      return false;
    }
    cursor.advance += glyph->advance_q6;
  }
  return true;
}

static bool valid_span(const char* utf8, size_t bytes) {
  // Each byte can advance by at most UINT16_MAX in Q26.6. The bound keeps
  // the sum and its final rounding representable in uint32_t.
  return (bytes <= UINT16_MAX &&
          (bytes == 0 || (utf8 != NULL && bytes - 1U <= UINTPTR_MAX - (uintptr_t)utf8))) != 0;
}

static bool valid_clip(const FrameLayout* layout, FrameRect clip) {
  return (clip.x <= layout->width && clip.y <= layout->height &&
          clip.width <= layout->width - clip.x && clip.height <= layout->height - clip.y) != 0;
}

static const FontFace* select_face(UiFontSize size, uint16_t scale) {
  if (!display_scale_valid(scale)) {
    return NULL;
  }
  size_t index = (size_t)(scale - DISPLAY_SCALE_DEFAULT) / DISPLAY_SCALE_STEP;
  switch (size) {
    case UI_FONT_LABEL:
      return &k_ui_faces[index];
    case UI_FONT_DISPLAY:
      return &k_display_faces[index];
    case UI_FONT_HEADING:
      return &k_heading_faces[index];
    case UI_FONT_CAPTION:
      return &k_caption_faces[index];
    default:
      return NULL;
  }
}

static const FontGlyph* next_glyph(const FontFace* face, TextCursor* cursor) {
  uint32_t scalar;
  size_t bytes = utf8_next(cursor->utf8, cursor->remaining, &scalar);
  cursor->utf8 += bytes;
  cursor->remaining -= bytes;
  if (cursor->remaining != 0 && scalar >= 'A' && scalar <= 'z') {
    uint32_t mark;
    size_t next = utf8_next(cursor->utf8, cursor->remaining, &mark);
    uint32_t composed = compose_latin(scalar, mark);
    if (composed != 0) {
      scalar = composed;
      cursor->utf8 += next;
      cursor->remaining -= next;
    }
  }

  size_t low = 0;
  size_t high = face->count;
  while (low < high) {
    size_t middle = low + ((high - low) / 2U);
    uint32_t code = face->glyphs[middle].scalar;
    if (code == scalar) {
      return &face->glyphs[middle];
    }
    if (code < scalar) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return &face->glyphs[face->count - 1];  // The generated table ends in U+FFFD.
}

static uint32_t compose_latin(uint32_t base, uint32_t mark) {
  if (mark < 0x300U || mark > 0x36fU) {
    return 0;
  }
  for (size_t i = 0; i < sizeof k_latin / sizeof k_latin[0]; ++i) {
    if (k_latin[i].base == base && k_latin[i].mark == mark) {
      return k_latin[i].composed;
    }
  }
  return 0;
}

static uint32_t width_pixels(uint32_t advance) {
  return (advance + 32U) / 64U;
}

static bool draw_glyph(const Framebuffer* frame,
                       FrameRect clip,
                       const UiText* text,
                       const FontFace* face,
                       const FontGlyph* glyph,
                       uint32_t next_x) {
  int64_t left = (int64_t)text->x + next_x + glyph->left;
  int64_t top = (int64_t)text->baseline + glyph->top;
  int64_t x = left > clip.x ? left : clip.x;
  int64_t y = top > clip.y ? top : clip.y;
  int64_t edge_x = (int64_t)clip.x + clip.width;
  int64_t edge_y = (int64_t)clip.y + clip.height;
  int64_t right = left + glyph->width < edge_x ? left + glyph->width : edge_x;
  int64_t bottom = top + glyph->height < edge_y ? top + glyph->height : edge_y;
  if (x >= right || y >= bottom) {
    return true;
  }

  size_t start = ((size_t)(y - top) * glyph->width) + (size_t)(x - left);
  size_t available = ((size_t)glyph->width * glyph->height) - start;
  FrameRect rect = {(uint32_t)x, (uint32_t)y, (uint32_t)(right - x), (uint32_t)(bottom - y)};
  FrameMask alpha = {face->pixels + glyph->offset + start, available, glyph->width};
  return framebuffer_blend_mask(frame, rect, alpha, text->rgb);
}

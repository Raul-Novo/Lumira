// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct FrameChannel {
  uint8_t width;
  uint8_t shift;
} FrameChannel;

typedef struct FrameLayout {
  uint32_t width;
  uint32_t height;
  uint32_t pitch;
  uint16_t bpp;
  FrameChannel red;
  FrameChannel green;
  FrameChannel blue;
} FrameLayout;

typedef struct Framebuffer {
  volatile uint8_t* pixels;
  size_t capacity;
  FrameLayout layout;
} Framebuffer;

typedef struct FrameBgrImage {
  const uint8_t* pixels;
  size_t bytes;
  uint32_t width;
  uint32_t height;
} FrameBgrImage;

typedef struct FrameMask {
  const uint8_t* coverage;
  size_t bytes;
  size_t pitch;
} FrameMask;

typedef struct FrameRect {
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
} FrameRect;

// Validate packed little-endian RGB and compute its full stride footprint.
// Output remains unchanged on failure. Each channel is nonempty, contiguous,
// in bounds and disjoint from the others. Unspecified pixel bits are zero.
[[nodiscard]] bool framebuffer_footprint(const FrameLayout* layout, size_t* out_size);

// RGB input is 0xRRGGBB. Requires an exclusive, writable, live mapping.
// Rejects invalid geometry without touching scanout. Row padding is preserved.
[[nodiscard]] bool framebuffer_fill(const Framebuffer* frame, FrameRect rect, uint32_t rgb);

// Blend one RGB color over an in-bounds rectangle of an exclusive surface.
[[nodiscard]] bool
framebuffer_shade(const Framebuffer* target, FrameRect rect, uint32_t rgb, uint8_t opacity);

// Blend RGB through an 8-bit coverage mask, one byte per destination pixel.
// The mask begins at rect's upper-left pixel. Zero coverage leaves it intact.
// Source and target ranges must be disjoint.
[[nodiscard]] bool
framebuffer_blend_mask(const Framebuffer* target, FrameRect rect, FrameMask alpha, uint32_t rgb);

// Sample from into the scaled destination rect, blending only the supplied
// nonempty subrectangle. Surfaces must be disjoint with the same RGB format.
[[nodiscard]] bool framebuffer_composite(const Framebuffer* target,
                                         const Framebuffer* source,
                                         FrameRect from,
                                         FrameRect destination,
                                         FrameRect area,
                                         uint8_t opacity);

// Paint the specified part of a centered, cover-scaled BGR24 image across
// the target. Apply the desktop's 10% dark tint. Source and target are disjoint.
[[nodiscard]] bool
framebuffer_cover(const Framebuffer* target, const FrameBgrImage* source, FrameRect rect);

// Validate both backing ranges and ensure that they are disjoint.
[[nodiscard]] bool framebuffer_disjoint(const Framebuffer* first, const Framebuffer* second);

// Check compatibility and backing ranges before rendering into the source.
[[nodiscard]] bool
framebuffer_can_present(const Framebuffer* target, const Framebuffer* source, FrameRect rect);

// Copy the rectangle at the same coordinates between distinct packed surfaces.
// Layouts must match, including stride and channel encoding. Padding is untouched.
[[nodiscard]] bool
framebuffer_present(const Framebuffer* target, const Framebuffer* source, FrameRect rect);

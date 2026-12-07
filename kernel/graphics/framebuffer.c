// SPDX-License-Identifier: MIT
#include "lumira/framebuffer.h"

#include <stddef.h>
#include <stdint.h>

static uint32_t mask(FrameChannel channel, uint16_t bpp);
static uint32_t load_pixel(const volatile uint8_t* source, size_t stride);
static uint32_t
blend_pixel(const FrameLayout* layout, uint32_t background, uint32_t foreground, uint32_t alpha);
static uint32_t blend_channel(FrameChannel channel, uint32_t back, uint32_t front, uint32_t alpha);
static bool ranges_disjoint(uintptr_t left, size_t left_bytes, uintptr_t right, size_t right_bytes);
static uint32_t component(uint32_t value, FrameChannel channel);
static uint32_t pack_rgb(const FrameLayout* layout, uint32_t red, uint32_t green, uint32_t blue);
static void store_pixel(volatile uint8_t* dest, uint32_t pixel, size_t stride);
static bool valid_source(const FrameBgrImage* source);
static FrameRect cover_crop(const FrameLayout* layout, const FrameBgrImage* source);
static uint32_t tint(uint32_t value, uint32_t shade);
static bool checked_buffer(const Framebuffer* frame, size_t* out_size);
static bool checked_surface(const Framebuffer* frame, FrameRect rect, size_t* out_size);
static bool same_layout(const FrameLayout* left, const FrameLayout* right);
static bool same_format(const FrameLayout* left, const FrameLayout* right);

bool framebuffer_footprint(const FrameLayout* layout, size_t* out_size) {
  if (layout == NULL || out_size == NULL || layout->width == 0 || layout->height == 0 ||
      (layout->bpp != 24 && layout->bpp != 32)) {
    return false;
  }
  size_t pixel_bytes = layout->bpp / 8U;
  if (layout->width > layout->pitch / pixel_bytes || layout->height > SIZE_MAX / layout->pitch) {
    return false;
  }
  uint32_t red = mask(layout->red, layout->bpp);
  uint32_t green = mask(layout->green, layout->bpp);
  uint32_t blue = mask(layout->blue, layout->bpp);
  if (red == 0 || green == 0 || blue == 0 || (red & (green | blue)) != 0 || (green & blue) != 0) {
    return false;
  }
  *out_size = (size_t)layout->pitch * layout->height;
  return true;
}

bool framebuffer_fill(const Framebuffer* frame, FrameRect rect, uint32_t rgb) {
  size_t size;
  if (rgb > 0xffffffU || !checked_surface(frame, rect, &size)) {
    return false;
  }
  const FrameLayout* layout = &frame->layout;
  uint32_t pixel = pack_rgb(layout, rgb >> 16U, (rgb >> 8U) & 0xffU, rgb & 0xffU);
  const size_t stride = layout->bpp / 8U;
  for (uint32_t y = rect.y; y < rect.y + rect.height; ++y) {
    volatile uint8_t* row = frame->pixels + ((size_t)y * layout->pitch) + (rect.x * stride);
    for (uint32_t x = 0; x < rect.width; ++x) {
      store_pixel(row, pixel, stride);
      row += stride;
    }
  }
  return true;
}

bool framebuffer_shade(const Framebuffer* target, FrameRect rect, uint32_t rgb, uint8_t opacity) {
  if (opacity == UINT8_MAX) {
    return framebuffer_fill(target, rect, rgb);
  }
  size_t size;
  if (rgb > 0xffffffU || !checked_surface(target, rect, &size)) {
    return false;
  }
  if (opacity == 0) {
    return true;
  }
  const FrameLayout* layout = &target->layout;
  const size_t stride = layout->bpp / 8U;
  uint32_t color = pack_rgb(layout, rgb >> 16U, (rgb >> 8U) & 0xffU, rgb & 0xffU);
  for (uint32_t y = rect.y; y < rect.y + rect.height; ++y) {
    volatile uint8_t* pixel = target->pixels + (y * (size_t)layout->pitch) + (rect.x * stride);
    for (uint32_t x = 0; x < rect.width; ++x) {
      uint32_t shaded = blend_pixel(layout, load_pixel(pixel, stride), color, opacity);
      store_pixel(pixel, shaded, stride);
      pixel += stride;
    }
  }
  return true;
}

bool framebuffer_blend_mask(const Framebuffer* target,
                            FrameRect rect,
                            FrameMask alpha,
                            uint32_t rgb) {
  size_t target_bytes;
  if (!checked_surface(target, rect, &target_bytes) || rgb > 0xffffffU || alpha.coverage == NULL ||
      alpha.pitch < rect.width || rect.height - 1U > (SIZE_MAX - rect.width) / alpha.pitch) {
    return false;
  }
  size_t span = ((rect.height - 1U) * alpha.pitch) + rect.width;
  uintptr_t source_address = (uintptr_t)alpha.coverage;
  if (span > alpha.bytes || span - 1U > UINTPTR_MAX - source_address ||
      !ranges_disjoint((uintptr_t)target->pixels, target_bytes, source_address, span)) {
    return false;
  }
  const FrameLayout* layout = &target->layout;
  size_t stride = layout->bpp / 8U;
  uint32_t foreground = pack_rgb(layout, rgb >> 16U, (rgb >> 8U) & 0xffU, rgb & 0xffU);
  for (uint32_t y = 0; y < rect.height; ++y) {
    const uint8_t* coverage = alpha.coverage + (y * alpha.pitch);
    volatile uint8_t* dest =
        target->pixels + (((size_t)rect.y + y) * layout->pitch) + (rect.x * stride);
    for (uint32_t x = 0; x < rect.width; ++x) {
      uint8_t value = coverage[x];
      if (value != 0) {
        uint32_t pixel = value == 255
                             ? foreground
                             : blend_pixel(layout, load_pixel(dest, stride), foreground, value);
        store_pixel(dest, pixel, stride);
      }
      dest += stride;
    }
  }
  return true;
}

bool framebuffer_composite(const Framebuffer* target,
                           const Framebuffer* source,
                           FrameRect from,
                           FrameRect destination,
                           FrameRect area,
                           uint8_t opacity) {
  size_t target_bytes;
  size_t source_bytes;
  if (!checked_surface(target, area, &target_bytes) ||
      !checked_surface(source, from, &source_bytes) ||
      !same_format(&target->layout, &source->layout) || area.x < destination.x ||
      area.y < destination.y ||
      (uint64_t)(area.x - destination.x) + area.width > destination.width ||
      (uint64_t)(area.y - destination.y) + area.height > destination.height ||
      !ranges_disjoint((uintptr_t)target->pixels,
                       target_bytes,
                       (uintptr_t)source->pixels,
                       source_bytes)) {
    return false;
  }
  if (opacity == 0) {
    return true;
  }
  size_t stride = target->layout.bpp / 8U;
  for (uint32_t y = area.y; y < area.y + area.height; ++y) {
    uint32_t sy =
        from.y + (uint32_t)(((uint64_t)(y - destination.y) * from.height) / destination.height);
    const volatile uint8_t* row = source->pixels + ((size_t)sy * source->layout.pitch);
    volatile uint8_t* dest =
        target->pixels + ((size_t)y * target->layout.pitch) + (area.x * stride);
    for (uint32_t x = area.x; x < area.x + area.width; ++x) {
      uint32_t sx =
          from.x + (uint32_t)(((uint64_t)(x - destination.x) * from.width) / destination.width);
      uint32_t pixel = load_pixel(row + (sx * stride), stride);
      if (opacity != UINT8_MAX) {
        pixel = blend_pixel(&target->layout, load_pixel(dest, stride), pixel, opacity);
      }
      store_pixel(dest, pixel, stride);
      dest += stride;
    }
  }
  return true;
}

bool framebuffer_cover(const Framebuffer* target, const FrameBgrImage* source, FrameRect rect) {
  size_t target_bytes;
  if (!checked_surface(target, rect, &target_bytes) || !valid_source(source)) {
    return false;
  }
  if (!ranges_disjoint((uintptr_t)target->pixels,
                       target_bytes,
                       (uintptr_t)source->pixels,
                       source->bytes)) {
    return false;
  }
  const FrameLayout* layout = &target->layout;
  FrameRect crop = cover_crop(layout, source);
  size_t stride = layout->bpp / 8U;
  uint64_t first = (uint64_t)rect.x * crop.width;
  size_t first_x = crop.x + (first / layout->width);
  uint64_t first_fraction = first % layout->width;
  size_t step = crop.width / layout->width;
  uint32_t remainder = crop.width % layout->width;
  for (uint32_t y = rect.y; y < rect.y + rect.height; ++y) {
    size_t sy = crop.y + (((uint64_t)y * crop.height) / layout->height);
    const uint8_t* row = source->pixels + (sy * source->width * 3U);
    volatile uint8_t* dest = target->pixels + ((size_t)y * layout->pitch) + (rect.x * stride);
    size_t sx = first_x;
    uint64_t fraction = first_fraction;
    for (uint32_t x = 0; x < rect.width; ++x) {
      const uint8_t* bgr = row + (sx * 3U);
      uint32_t pixel = pack_rgb(layout, tint(bgr[2], 5), tint(bgr[1], 8), tint(bgr[0], 24));
      store_pixel(dest, pixel, stride);
      dest += stride;
      // Advance the same quotient as floor(x * crop.width / layout->width).
      sx += step;
      fraction += remainder;
      if (fraction >= layout->width) {
        fraction -= layout->width;
        ++sx;
      }
    }
  }
  return true;
}

static bool valid_source(const FrameBgrImage* source) {
  if (source == NULL || source->pixels == NULL || source->width == 0 || source->height == 0) {
    return false;
  }
  uint64_t row_bytes = (uint64_t)source->width * 3U;
  if (source->height > SIZE_MAX / row_bytes) {
    return false;
  }
  size_t bytes = (size_t)row_bytes * source->height;
  return (source->bytes == bytes && bytes - 1 <= UINTPTR_MAX - (uintptr_t)source->pixels) != 0;
}

static FrameRect cover_crop(const FrameLayout* layout, const FrameBgrImage* source) {
  uint64_t scaled_width = (uint64_t)source->width * layout->height;
  uint64_t scaled_height = (uint64_t)source->height * layout->width;
  uint32_t width = source->width;
  uint32_t height = source->height;
  if (scaled_width > scaled_height) {
    width = (uint32_t)(scaled_height / layout->height);
    width = width != 0 ? width : 1;
  } else if (scaled_height > scaled_width) {
    height = (uint32_t)(scaled_width / layout->width);
    height = height != 0 ? height : 1;
  }
  return (FrameRect){(source->width - width) / 2U, (source->height - height) / 2U, width, height};
}

static uint32_t tint(uint32_t value, uint32_t shade) {
  return ((9U * value) + shade + 5U) / 10U;
}

bool framebuffer_disjoint(const Framebuffer* first, const Framebuffer* second) {
  size_t first_bytes;
  size_t second_bytes;
  return (checked_buffer(first, &first_bytes) && checked_buffer(second, &second_bytes) &&
          ranges_disjoint((uintptr_t)first->pixels,
                          first_bytes,
                          (uintptr_t)second->pixels,
                          second_bytes)) != 0;
}

bool framebuffer_can_present(const Framebuffer* target, const Framebuffer* source, FrameRect rect) {
  size_t target_bytes;
  size_t source_bytes;
  if (!checked_surface(target, rect, &target_bytes) ||
      !checked_surface(source, rect, &source_bytes) ||
      !same_layout(&target->layout, &source->layout)) {
    return false;
  }
  return ranges_disjoint((uintptr_t)target->pixels,
                         target_bytes,
                         (uintptr_t)source->pixels,
                         source_bytes);
}

bool framebuffer_present(const Framebuffer* target, const Framebuffer* source, FrameRect rect) {
  if (!framebuffer_can_present(target, source, rect)) {
    return false;
  }
  size_t pixel_size = target->layout.bpp / 8U;
  size_t row_bytes = rect.width * pixel_size;
  size_t pitch = target->layout.pitch;
  for (uint32_t y = rect.y; y < rect.y + rect.height; ++y) {
    size_t offset = (y * pitch) + (rect.x * pixel_size);
    volatile uint8_t* row = target->pixels + offset;
    const volatile uint8_t* pixels = source->pixels + offset;
    for (size_t i = 0; i < row_bytes; ++i) {
      row[i] = pixels[i];
    }
  }
  return true;
}

static bool checked_buffer(const Framebuffer* frame, size_t* out_size) {
  return (frame != NULL && frame->pixels != NULL &&
          framebuffer_footprint(&frame->layout, out_size) && *out_size <= frame->capacity &&
          *out_size - 1 <= UINTPTR_MAX - (uintptr_t)frame->pixels) != 0;
}

static bool checked_surface(const Framebuffer* frame, FrameRect rect, size_t* out_size) {
  return (frame != NULL && rect.width != 0 && rect.height != 0 && rect.x < frame->layout.width &&
          rect.y < frame->layout.height && rect.width <= frame->layout.width - rect.x &&
          rect.height <= frame->layout.height - rect.y && checked_buffer(frame, out_size)) != 0;
}

static bool same_layout(const FrameLayout* left, const FrameLayout* right) {
  return (left->width == right->width && left->height == right->height &&
          left->pitch == right->pitch && same_format(left, right)) != 0;
}

static bool same_format(const FrameLayout* left, const FrameLayout* right) {
  return (left->bpp == right->bpp && left->red.width == right->red.width &&
          left->red.shift == right->red.shift && left->green.width == right->green.width &&
          left->green.shift == right->green.shift && left->blue.width == right->blue.width &&
          left->blue.shift == right->blue.shift) != 0;
}

static uint32_t pack_rgb(const FrameLayout* layout, uint32_t red, uint32_t green, uint32_t blue) {
  return component(red, layout->red) | component(green, layout->green) |
         component(blue, layout->blue);
}

static void store_pixel(volatile uint8_t* dest, uint32_t pixel, size_t stride) {
  for (size_t byte = 0; byte < stride; ++byte) {
    dest[byte] = (uint8_t)(pixel >> (8U * byte));
  }
}

static uint32_t load_pixel(const volatile uint8_t* source, size_t stride) {
  uint32_t value = 0;
  for (size_t i = 0; i < stride; ++i) {
    value |= (uint32_t)source[i] << (8U * i);
  }
  return value;
}

static uint32_t
blend_pixel(const FrameLayout* layout, uint32_t background, uint32_t foreground, uint32_t alpha) {
  return blend_channel(layout->red, background, foreground, alpha) |
         blend_channel(layout->green, background, foreground, alpha) |
         blend_channel(layout->blue, background, foreground, alpha);
}

static uint32_t blend_channel(FrameChannel channel, uint32_t back, uint32_t front, uint32_t alpha) {
  uint64_t maximum = (UINT64_C(1) << channel.width) - 1U;
  uint64_t b = (back >> channel.shift) & maximum;
  uint64_t f = (front >> channel.shift) & maximum;
  return (uint32_t)((((b * (255U - alpha)) + (f * alpha) + 127U) / 255U) << channel.shift);
}

static bool
ranges_disjoint(uintptr_t left, size_t left_bytes, uintptr_t right, size_t right_bytes) {
  return ((left <= right && right - left >= left_bytes) ||
          (left > right && left - right >= right_bytes)) != 0;
}

static uint32_t mask(FrameChannel channel, uint16_t bpp) {
  if (channel.width == 0 || channel.shift >= bpp || channel.width > bpp - channel.shift) {
    return 0;
  }
  return (uint32_t)(((UINT64_C(1) << channel.width) - 1U) << channel.shift);
}

static uint32_t component(uint32_t value, FrameChannel channel) {
  // Scale 8-bit components to the field width with integer rounding.
  if (channel.width == 8) {
    return value << channel.shift;
  }
  uint64_t maximum = (UINT64_C(1) << channel.width) - 1U;
  return (uint32_t)((((value * maximum) + 127U) / 255U) << channel.shift);
}

// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../kernel/graphics/wallpaper.h"
#include "lumira/framebuffer.h"

enum {
  TEST_BYTES = 40
};
static int s_failures;

static void check(bool condition, const char* name);
static void reset(uint8_t* bytes);
static void expect_pixel(const uint8_t* bytes, uint32_t pixel, unsigned int count);
static void test_bgr24(void);
static void test_rgb32(void);
static void test_present(void);
static void test_alpha(void);
static void test_wallpaper(void);
static void test_wallpaper_partial_scale(void);

int main(void) {
  test_bgr24();
  test_rgb32();
  test_present();
  test_alpha();
  test_wallpaper();
  test_wallpaper_partial_scale();
  printf("framebuffer: %s (channel masks, footprint, bounds, stride, presentation and wallpaper)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void test_bgr24(void) {
  uint8_t bytes[TEST_BYTES];
  reset(bytes);
  Framebuffer frame = {bytes, sizeof bytes, {3, 2, 12, 24, {8, 16}, {8, 8}, {8, 0}}};
  size_t size;
  check((framebuffer_footprint(&frame.layout, &size) && size == 24) != 0, "24-bit footprint");
  FrameRect rect = {1, 0, 2, 2};
  check(framebuffer_fill(&frame, rect, 0x123456), "BGR pixels");
  for (size_t row = 0; row < 2; ++row) {
    size_t offset = row * 12;
    expect_pixel(bytes + offset, 0xa5a5a5, 3);
    expect_pixel(bytes + offset + 3, 0x123456, 3);
    expect_pixel(bytes + offset + 6, 0x123456, 3);
    expect_pixel(bytes + offset + 9, 0xa5a5a5, 3);
  }
  reset(bytes);
  check((!framebuffer_fill(&frame, (FrameRect){UINT32_MAX, 0, 2, 1}, 0)) != 0, "wrapped rectangle");
  check((!framebuffer_fill(&frame, (FrameRect){2, 1, 2, 1}, 0)) != 0, "right edge");
  check((!framebuffer_fill(&frame, (FrameRect){1, 1, 1, 2}, 0)) != 0, "bottom edge");
  frame.capacity = 23;
  check((!framebuffer_fill(&frame, rect, 0)) != 0, "reject short backing");
  for (size_t i = 0; i < sizeof bytes; ++i) {
    check(bytes[i] == 0xa5, "failed fill preserves backing");
  }
}

static void test_rgb32(void) {
  uint8_t bytes[TEST_BYTES];
  reset(bytes);
  Framebuffer frame = {bytes, sizeof bytes, {2, 2, 12, 32, {10, 0}, {10, 10}, {10, 20}}};
  FrameRect rect = {1, 1, 1, 1};
  check(framebuffer_fill(&frame, rect, 0xff8000), "RGB10 encoding");
  expect_pixel(bytes + 16, 0x00080bff, 4);
  expect_pixel(bytes + 20, 0xa5a5a5a5, 4);
  size_t size = 19;
  frame.layout.blue.shift = 12;
  check((!framebuffer_footprint(&frame.layout, &size) && size == 19) != 0, "overlapping masks");
  frame.layout.blue.shift = 31;
  check((!framebuffer_footprint(&frame.layout, &size)) != 0, "field exceeds pixel");
  frame.layout.blue = (FrameChannel){0, 20};
  check((!framebuffer_footprint(&frame.layout, &size)) != 0, "empty channel");
  frame.layout.blue = (FrameChannel){10, 20};
  frame.layout.pitch = 7;
  check((!framebuffer_footprint(&frame.layout, &size)) != 0, "short stride");
}

static void test_present(void) {
  uint8_t source[TEST_BYTES];
  uint8_t target[TEST_BYTES];
  reset(source);
  reset(target);
  FrameLayout layout = {3, 2, 12, 24, {8, 16}, {8, 8}, {8, 0}};
  Framebuffer back = {source, sizeof source, layout};
  Framebuffer scanout = {target, sizeof target, layout};
  FrameRect rectangle = {1, 0, 1, 2};
  check(framebuffer_fill(&back, (FrameRect){0, 0, 3, 2}, 0x2d3e4f), "source rectangle");
  check(framebuffer_present(&scanout, &back, rectangle), "copy only the damaged pixels");
  for (size_t row = 0; row < 2; ++row) {
    size_t start = row * 12;
    expect_pixel(target + start, 0xa5a5a5, 3);
    expect_pixel(target + start + 3, 0x2d3e4f, 3);
    expect_pixel(target + start + 6, 0xa5a5a5, 3);
    expect_pixel(target + start + 9, 0xa5a5a5, 3);
  }
  Framebuffer alias = {source + 3, sizeof source - 3, layout};
  check((!framebuffer_present(&alias, &back, rectangle)) != 0, "reject overlapping storage");
  scanout.layout.red.shift = 0;
  scanout.layout.blue.shift = 16;
  reset(target);
  check((!framebuffer_present(&scanout, &back, rectangle)) != 0, "reject format mismatch");
  for (size_t i = 0; i < sizeof target; ++i) {
    check(target[i] == 0xa5, "failed present preserves target");
  }
}

static void test_alpha(void) {
  uint8_t bytes[TEST_BYTES];
  reset(bytes);
  Framebuffer frame = {bytes, sizeof bytes, {3, 2, 12, 24, {8, 16}, {8, 8}, {8, 0}}};
  check(framebuffer_fill(&frame, (FrameRect){0, 0, 3, 2}, 0x112233), "prime alpha target");
  const uint8_t coverage[] = {0, 128, 255, 255, 255, 0, 128};
  FrameRect rect = {0, 0, 3, 2};
  FrameMask alpha = {coverage, sizeof coverage, 4};
  check(framebuffer_blend_mask(&frame, rect, alpha, 0xab6825), "blend a strided mask");
  expect_pixel(bytes, 0x112233, 3);
  expect_pixel(bytes + 3, 0x5e452c, 3);
  expect_pixel(bytes + 6, 0xab6825, 3);
  expect_pixel(bytes + 9, 0xa5a5a5, 3);
  expect_pixel(bytes + 12, 0xab6825, 3);
  expect_pixel(bytes + 15, 0x112233, 3);
  expect_pixel(bytes + 18, 0x5e452c, 3);
  alpha.bytes -= 1;
  check((!framebuffer_blend_mask(&frame, rect, alpha, 0)) != 0, "reject a short mask");
  check((!framebuffer_blend_mask(&frame, rect, (FrameMask){bytes, 7, 4}, 0)) != 0,
        "reject an aliased mask");
  expect_pixel(bytes + 3, 0x5e452c, 3);

  FrameRect strip = {1, 0, 1, 2};
  check(framebuffer_fill(&frame, strip, 0x112233), "prime shaded stripe");
  check(framebuffer_shade(&frame, strip, 0xab6825, 0), "zero opacity");
  expect_pixel(bytes + 3, 0x112233, 3);
  check(framebuffer_shade(&frame, strip, 0xab6825, 128), "shade a solid stripe");
  expect_pixel(bytes + 3, 0x5e452c, 3);
  expect_pixel(bytes + 15, 0x5e452c, 3);
  check((!framebuffer_shade(&frame, (FrameRect){1, 1, 1, 2}, 0, 128)) != 0,
        "reject shading out of bounds");
  expect_pixel(bytes + 9, 0xa5a5a5, 3);
  expect_pixel(bytes + 12, 0xab6825, 3);
  expect_pixel(bytes + 15, 0x5e452c, 3);
}

static void test_wallpaper(void) {
  uint8_t resource[] = {
      'L', 'W', 'R', '1', 4, 0, 0, 0, 2, 0,   0,   0,   0, 0, 0, 10, 40, 100,
      0,   0,   0,   0,   0, 0, 0, 0, 0, 100, 150, 200, 0, 0, 0, 0,  0,  0,
  };
  FrameBgrImage wallpaper = {0};
  if (!wallpaper_open(resource, sizeof resource, &wallpaper)) {
    check(false, "open BGR wallpaper");
    return;
  }
  check((wallpaper.width == 4 && wallpaper.height == 2 && wallpaper.bytes == 24) != 0,
        "read versioned wallpaper dimensions");
  check((!wallpaper_open(resource, sizeof resource - 1, &wallpaper) && wallpaper.bytes == 24) != 0,
        "truncated payload preserves the previous view");
  resource[4] = 0;
  check((!wallpaper_open(resource, sizeof resource, &wallpaper)) != 0, "reject zero width");
  resource[4] = 4;

  uint8_t bytes[TEST_BYTES];
  reset(bytes);
  Framebuffer frame = {bytes, sizeof bytes, {2, 2, 12, 32, {8, 16}, {8, 8}, {8, 0}}};
  check(framebuffer_cover(&frame, &wallpaper, (FrameRect){0, 0, 1, 2}), "copy the centered crop");
  expect_pixel(bytes, 0x005b250b, 4);
  expect_pixel(bytes + 4, 0xa5a5a5a5, 4);
  expect_pixel(bytes + 8, 0xa5a5a5a5, 4);
  expect_pixel(bytes + 12, 0x00b5885c, 4);
}

static void test_wallpaper_partial_scale(void) {
  uint8_t bytes[TEST_BYTES];
  uint8_t columns[9U * 3U * 3U] = {0};
  for (size_t i = 0; i < 9U; ++i) {
    columns[i * 3U] = (uint8_t)(i * 10U);
  }
  Framebuffer frame = {bytes, sizeof bytes, {6, 2, 18, 24, {8, 16}, {8, 8}, {8, 0}}};
  FrameRect damage = {1, 0, 4, 1};
  FrameBgrImage larger = {columns, sizeof columns, 9, 3};
  reset(bytes);
  check(framebuffer_cover(&frame, &larger, damage), "downscale from inside the destination");
  expect_pixel(bytes, 0xa5a5a5, 3);
  expect_pixel(bytes + 3, 0x01010b, 3);
  expect_pixel(bytes + 6, 0x01011d, 3);
  expect_pixel(bytes + 9, 0x010126, 3);
  expect_pixel(bytes + 12, 0x010138, 3);
  expect_pixel(bytes + 15, 0xa5a5a5, 3);
  expect_pixel(bytes + 18, 0xa5a5a5, 3);

  FrameBgrImage smaller = {columns, 9, 3, 1};
  check(framebuffer_cover(&frame, &smaller, damage), "upscale from inside the destination");
  expect_pixel(bytes + 3, 0x010102, 3);
  expect_pixel(bytes + 6, 0x01010b, 3);
  expect_pixel(bytes + 9, 0x01010b, 3);
  expect_pixel(bytes + 12, 0x010114, 3);
  expect_pixel(bytes + 15, 0xa5a5a5, 3);
}

static void reset(uint8_t* bytes) {
  for (size_t i = 0; i < TEST_BYTES; ++i) {
    bytes[i] = 0xa5;
  }
}

static void expect_pixel(const uint8_t* bytes, uint32_t pixel, unsigned int count) {
  for (unsigned int i = 0; i < count; ++i) {
    check(bytes[i] == (uint8_t)(pixel >> (8U * i)), "packed byte order");
  }
}

static void check(bool condition, const char* name) {
  if (!condition) {
    fputs(name, stderr);
    fputc('\n', stderr);
    ++s_failures;
  }
}

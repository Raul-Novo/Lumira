// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../kernel/graphics/text.h"
#include "lumira/framebuffer.h"
#include "lumira/utf8.h"

enum {
  TEST_WIDTH = 144,
  TEST_HEIGHT = 32,
  TEST_PITCH = (TEST_WIDTH * 4) + 8,
  TEST_BYTES = TEST_PITCH * TEST_HEIGHT,
};

typedef struct Utf8Case {
  const char* bytes;
  size_t length;
  size_t consumed;
  uint32_t scalar;
} Utf8Case;

static const char k_nfc[] = "L\u00famira, Tama\u00f1o, ping\u00fcino";
static const char k_nfd[] = "Lu\u0301mira, Taman\u0303o, pingu\u0308ino";
static int s_failures;

static void check(bool condition, const char* test);
static void test_utf8(void);
static void test_measure(void);
static void test_draw(void);
static void check_clip(const uint8_t* pixels, const uint8_t* reference, FrameRect clip);

int main(void) {
  test_utf8();
  test_measure();
  test_draw();
  printf("text: %s (UTF-8 limits, Latin composition, metrics and clipping)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void test_utf8(void) {
  static const Utf8Case k_cases[] = {
      {"L", 1, 1, 'L'},
      {"\xc3\xba", 2, 2, 0xfa},
      {"\xcc\x88", 2, 2, 0x308},
      {"\xef\xbf\xbd", 3, 3, UTF8_REPLACEMENT},
      {"\xf4\x8f\xbf\xbf", 4, 4, 0x10ffff},
      {"\xf4\x90\x80\x80", 4, 1, UTF8_REPLACEMENT},
      {"\xed\xa0\x80", 3, 1, UTF8_REPLACEMENT},
      {"\xc0\xaf", 2, 1, UTF8_REPLACEMENT},
      {"\xe0\x80\xaf", 3, 1, UTF8_REPLACEMENT},
      {"\x80", 1, 1, UTF8_REPLACEMENT},
      {"\xe2\x82", 2, 2, UTF8_REPLACEMENT},
      {"\xe2\x82Z", 3, 2, UTF8_REPLACEMENT},
  };
  for (size_t i = 0; i < sizeof k_cases / sizeof k_cases[0]; ++i) {
    const Utf8Case* test = &k_cases[i];
    uint32_t scalar = 0;
    check((utf8_next(test->bytes, test->length, &scalar) == test->consumed &&
           scalar == test->scalar) != 0,
          "UTF-8 decoding and bounded recovery");
  }
  uint32_t scalar = 12;
  check((utf8_next("", 0, &scalar) == 0 && scalar == 12) != 0,
        "empty byte span leaves output intact");
}

static void test_measure(void) {
  uint32_t composed = 0;
  uint32_t decomposed = 0;
  uint32_t replacement = 0;
  uint32_t unsupported = 0;
  check(text_measure(UI_FONT_LABEL, 100, k_nfc, sizeof k_nfc - 1, &composed), "measure NFC");
  check(text_measure(UI_FONT_LABEL, 100, k_nfd, sizeof k_nfd - 1, &decomposed), "measure NFD");
  check((composed != 0 && composed == decomposed) != 0, "equivalent Latin advances");
  uint32_t large = 0;
  check((text_measure(UI_FONT_LABEL, 150, k_nfd, sizeof k_nfd - 1, &large) && large > composed) !=
            0,
        "high-DPI face has a larger advance");
  check((!text_measure(UI_FONT_LABEL, 140, k_nfc, sizeof k_nfc - 1, &large) && large > composed) !=
            0,
        "unsupported face leaves output intact");
  check(text_measure(UI_FONT_DISPLAY, 100, "\xef\xbf\xbd", 3, &replacement), "replacement advance");
  check(text_measure(UI_FONT_DISPLAY, 100, "\xf0\x9f\x99\x82", 4, &unsupported),
        "unsupported scalar");
  check((replacement != 0 && replacement == unsupported) != 0,
        "unavailable glyph uses the replacement");
  check((!text_measure(UI_FONT_LABEL, 100, "A", (size_t)UINT16_MAX + 1, &composed) &&
         composed == decomposed) != 0,
        "oversized span leaves measured width unchanged");
}

static void test_draw(void) {
  uint8_t composed[TEST_BYTES];
  uint8_t decomposed[TEST_BYTES];
  for (size_t i = 0; i < TEST_BYTES; ++i) {
    composed[i] = 0x51;
    decomposed[i] = 0x51;
  }
  FrameLayout layout = {TEST_WIDTH, TEST_HEIGHT, TEST_PITCH, 32, {8, 16}, {8, 8}, {8, 0}};
  Framebuffer a = {composed, sizeof composed, layout};
  Framebuffer b = {decomposed, sizeof decomposed, layout};
  FrameRect clip = {3, 5, 89, 19};
  UiText text = {k_nfc, sizeof k_nfc - 1, -3, 19, 0xfafafa, UI_FONT_LABEL, 100};
  check(text_draw(&a, clip, &text), "paint a left-clipped NFC run");
  text.utf8 = k_nfd;
  text.bytes = sizeof k_nfd - 1;
  check(text_draw(&b, clip, &text), "paint a left-clipped NFD run");
  check_clip(composed, decomposed, clip);
}

static void check_clip(const uint8_t* pixels, const uint8_t* reference, FrameRect clip) {
  bool antialias = false;
  for (size_t i = 0; i < TEST_BYTES; ++i) {
    uint32_t x = (uint32_t)((i % TEST_PITCH) / 4U);
    uint32_t y = (uint32_t)(i / TEST_PITCH);
    check(pixels[i] == reference[i], "NFC and NFD produce the same pixels");
    if (x < clip.x || x - clip.x >= clip.width || y < clip.y || y - clip.y >= clip.height) {
      check(pixels[i] == 0x51, "clip and stride padding stay intact");
    } else if (pixels[i] > 0x51 && pixels[i] < 0xfa) {
      antialias = true;
    }
  }
  check(antialias, "at least one pixel uses fractional coverage");
}

static void check(bool condition, const char* test) {
  if (!condition) {
    fputs(test, stderr);
    fputc('\n', stderr);
    ++s_failures;
  }
}

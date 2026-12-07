// SPDX-License-Identifier: MIT
#include "keyboard_es.h"

#include <stdbool.h>
#include <stdint.h>

#include "lumira/input.h"

enum {
  KEYBOARD_ACUTE = 0xb4,
  KEYBOARD_DIAERESIS = 0xa8,
};

static uint32_t printable(InputKey key, bool shifted, bool caps_lock);
static uint32_t compose(uint32_t accent, uint32_t scalar);

KeyboardEsText keyboard_es_text(InputKey key, bool shifted, bool caps_lock, uint32_t* pending) {
  if (key == INPUT_KEY_DEAD_ACCENT) {
    uint32_t previous = *pending;
    *pending = shifted ? KEYBOARD_DIAERESIS : KEYBOARD_ACUTE;
    return (KeyboardEsText){{previous}, previous != 0 ? 1U : 0U};
  }
  uint32_t scalar = printable(key, shifted, caps_lock);
  if (scalar == 0) {
    return (KeyboardEsText){0};
  }
  uint32_t accent = *pending;
  *pending = 0;
  if (accent == 0) {
    return (KeyboardEsText){{scalar}, 1};
  }
  uint32_t combined = compose(accent, scalar);
  return combined != 0 ? (KeyboardEsText){{combined}, 1} : (KeyboardEsText){{accent, scalar}, 2};
}

static uint32_t printable(InputKey key, bool shifted, bool caps_lock) {
  bool upper = (shifted != caps_lock) != 0;
  if (key >= INPUT_KEY_A && key <= INPUT_KEY_Z) {
    uint32_t base = upper ? 'A' : 'a';
    return base + (uint32_t)(key - INPUT_KEY_A);
  }
  if (key >= INPUT_KEY_DIGIT_0 && key <= INPUT_KEY_DIGIT_9) {
    static const uint32_t k_shifted[] = {'=', '!', '"', 0xb7, '$', '%', '&', '/', '(', ')'};
    unsigned int digit = (unsigned int)(key - INPUT_KEY_DIGIT_0);
    return shifted ? k_shifted[digit] : (uint32_t)'0' + digit;
  }
  if (key == INPUT_KEY_N_TILDE) {
    return upper ? 0xd1U : 0xf1U;
  }
  return key == INPUT_KEY_SPACE ? ' ' : 0;
}

static uint32_t compose(uint32_t accent, uint32_t scalar) {
  if (scalar == ' ') {
    return accent;
  }
  bool upper = (scalar >= 'A' && scalar <= 'Z') != 0;
  uint32_t base = upper ? scalar + 0x20U : scalar;
  uint32_t combined = 0;
  if (accent == KEYBOARD_ACUTE) {
    switch (base) {
      case 'a':
        combined = 0xe1;
        break;
      case 'e':
        combined = 0xe9;
        break;
      case 'i':
        combined = 0xed;
        break;
      case 'o':
        combined = 0xf3;
        break;
      case 'u':
        combined = 0xfa;
        break;
      default:
        break;
    }
  } else if (accent == KEYBOARD_DIAERESIS && base == 'u') {
    combined = 0xfc;
  }
  return combined != 0 && upper ? combined - 0x20U : combined;
}

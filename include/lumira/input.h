// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum InputKey {
  INPUT_KEY_NONE,
  INPUT_KEY_CONTROL_LEFT,
  INPUT_KEY_CONTROL_RIGHT,
  INPUT_KEY_SPACE,
  INPUT_KEY_ENTER,
  INPUT_KEY_ESCAPE,
  INPUT_KEY_TAB,
  INPUT_KEY_BACKSPACE,
  INPUT_KEY_UP,
  INPUT_KEY_DOWN,
  INPUT_KEY_LEFT,
  INPUT_KEY_RIGHT,
  INPUT_KEY_SHIFT_LEFT,
  INPUT_KEY_SHIFT_RIGHT,
  INPUT_KEY_CAPS_LOCK,
  INPUT_KEY_A,
  INPUT_KEY_B,
  INPUT_KEY_C,
  INPUT_KEY_D,
  INPUT_KEY_E,
  INPUT_KEY_F,
  INPUT_KEY_G,
  INPUT_KEY_H,
  INPUT_KEY_I,
  INPUT_KEY_J,
  INPUT_KEY_K,
  INPUT_KEY_L,
  INPUT_KEY_M,
  INPUT_KEY_N,
  INPUT_KEY_O,
  INPUT_KEY_P,
  INPUT_KEY_Q,
  INPUT_KEY_R,
  INPUT_KEY_S,
  INPUT_KEY_T,
  INPUT_KEY_U,
  INPUT_KEY_V,
  INPUT_KEY_W,
  INPUT_KEY_X,
  INPUT_KEY_Y,
  INPUT_KEY_Z,
  INPUT_KEY_DIGIT_0,
  INPUT_KEY_DIGIT_1,
  INPUT_KEY_DIGIT_2,
  INPUT_KEY_DIGIT_3,
  INPUT_KEY_DIGIT_4,
  INPUT_KEY_DIGIT_5,
  INPUT_KEY_DIGIT_6,
  INPUT_KEY_DIGIT_7,
  INPUT_KEY_DIGIT_8,
  INPUT_KEY_DIGIT_9,
  INPUT_KEY_N_TILDE,  // The key at the Spanish Ñ position.
  INPUT_KEY_DEAD_ACCENT,  // The physical position of the Spanish acute key.
  INPUT_KEY_ALT_LEFT,
  INPUT_KEY_ALT_RIGHT,
  INPUT_KEY_COUNT,
} InputKey;

typedef enum InputKind {
  INPUT_KEY,
  INPUT_POINTER,
  INPUT_RESET,
} InputKind;

typedef struct InputEvent {
  InputKind kind;
  union {
    struct {
      InputKey code;
      bool pressed;
    } key;
    struct {
      int16_t dx;
      int16_t dy;
      bool left;
    } pointer;
  };
} InputEvent;

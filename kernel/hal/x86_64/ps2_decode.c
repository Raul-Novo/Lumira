// SPDX-License-Identifier: MIT
#include "ps2_decode.h"

#include <stdbool.h>
#include <stdint.h>

#include "lumira/input.h"

enum {
  PS2_KEY_EXTENDED = 0xe0,
  PS2_KEY_PAUSE = 0xe1,
  PS2_KEY_BREAK = 0xf0,
  PS2_KEY_PAUSE_REMAINDER = 7,
};

static const unsigned int k_mouse_left = 1U << 0U;
static const unsigned int k_mouse_sync = 1U << 3U;
static const unsigned int k_mouse_x_negative = 1U << 4U;
static const unsigned int k_mouse_y_negative = 1U << 5U;
static const unsigned int k_mouse_overflow = 3U << 6U;

// Set 2 physical key positions. Layout and composition live above transport.
static const InputKey k_plain_keys[0x80] = {
    [0x0d] = INPUT_KEY_TAB,         [0x12] = INPUT_KEY_SHIFT_LEFT,  [0x15] = INPUT_KEY_Q,
    [0x16] = INPUT_KEY_DIGIT_1,     [0x1a] = INPUT_KEY_Z,           [0x1b] = INPUT_KEY_S,
    [0x1c] = INPUT_KEY_A,           [0x1d] = INPUT_KEY_W,           [0x1e] = INPUT_KEY_DIGIT_2,
    [0x21] = INPUT_KEY_C,           [0x22] = INPUT_KEY_X,           [0x23] = INPUT_KEY_D,
    [0x24] = INPUT_KEY_E,           [0x25] = INPUT_KEY_DIGIT_4,     [0x26] = INPUT_KEY_DIGIT_3,
    [0x29] = INPUT_KEY_SPACE,       [0x2a] = INPUT_KEY_V,           [0x2b] = INPUT_KEY_F,
    [0x2c] = INPUT_KEY_T,           [0x2d] = INPUT_KEY_R,           [0x2e] = INPUT_KEY_DIGIT_5,
    [0x31] = INPUT_KEY_N,           [0x32] = INPUT_KEY_B,           [0x33] = INPUT_KEY_H,
    [0x34] = INPUT_KEY_G,           [0x35] = INPUT_KEY_Y,           [0x36] = INPUT_KEY_DIGIT_6,
    [0x3a] = INPUT_KEY_M,           [0x3b] = INPUT_KEY_J,           [0x3c] = INPUT_KEY_U,
    [0x3d] = INPUT_KEY_DIGIT_7,     [0x3e] = INPUT_KEY_DIGIT_8,     [0x42] = INPUT_KEY_K,
    [0x43] = INPUT_KEY_I,           [0x44] = INPUT_KEY_O,           [0x45] = INPUT_KEY_DIGIT_0,
    [0x46] = INPUT_KEY_DIGIT_9,     [0x4b] = INPUT_KEY_L,           [0x4c] = INPUT_KEY_N_TILDE,
    [0x4d] = INPUT_KEY_P,           [0x52] = INPUT_KEY_DEAD_ACCENT, [0x58] = INPUT_KEY_CAPS_LOCK,
    [0x59] = INPUT_KEY_SHIFT_RIGHT, [0x5a] = INPUT_KEY_ENTER,       [0x66] = INPUT_KEY_BACKSPACE,
    [0x76] = INPUT_KEY_ESCAPE,
};

static bool decode_keyboard(Ps2Decoder* decoder, uint8_t byte, InputEvent* out_event);
static InputKey key_for_scan(uint8_t byte, bool extended);
static bool decode_mouse(Ps2Decoder* decoder, uint8_t byte, InputEvent* out_event);

bool ps2_decode_byte(Ps2Decoder* decoder, bool auxiliary, uint8_t byte, InputEvent* out_event) {
  if (auxiliary) {
    return decode_mouse(decoder, byte, out_event);
  }
  return decode_keyboard(decoder, byte, out_event);
}

static bool decode_keyboard(Ps2Decoder* decoder, uint8_t byte, InputEvent* out_event) {
  // Pause is the one set-2 key with an eight-byte make sequence. Its
  // embedded Control make/break bytes must never become Control events.
  if (decoder->pause_remaining != 0) {
    --decoder->pause_remaining;
    return false;
  }
  switch (byte) {
    case PS2_KEY_PAUSE:
      decoder->pause_remaining = PS2_KEY_PAUSE_REMAINDER;
      decoder->key_extended = false;
      decoder->key_released = false;
      return false;
    case PS2_KEY_EXTENDED:
      decoder->key_extended = true;
      return false;
    case PS2_KEY_BREAK:
      decoder->key_released = true;
      return false;
    default:
      break;
  }
  bool extended = decoder->key_extended;
  bool pressed = (!decoder->key_released) != 0;
  decoder->key_extended = false;
  decoder->key_released = false;
  InputKey key = key_for_scan(byte, extended);
  if (key == INPUT_KEY_NONE) {
    return false;
  }
  *out_event = (InputEvent){.kind = INPUT_KEY, .key = {key, pressed}};
  return true;
}

static InputKey key_for_scan(uint8_t byte, bool extended) {
  if (byte == 0x14) {
    return extended ? INPUT_KEY_CONTROL_RIGHT : INPUT_KEY_CONTROL_LEFT;
  }
  if (byte == 0x11) {
    return extended ? INPUT_KEY_ALT_RIGHT : INPUT_KEY_ALT_LEFT;
  }
  if (!extended) {
    return byte < sizeof k_plain_keys / sizeof *k_plain_keys ? k_plain_keys[byte] : INPUT_KEY_NONE;
  }
  switch (byte) {
    case 0x75:
      return INPUT_KEY_UP;
    case 0x72:
      return INPUT_KEY_DOWN;
    case 0x6b:
      return INPUT_KEY_LEFT;
    case 0x74:
      return INPUT_KEY_RIGHT;
    case 0x5a:
      return INPUT_KEY_ENTER;
    default:
      return INPUT_KEY_NONE;
  }
}

static bool decode_mouse(Ps2Decoder* decoder, uint8_t byte, InputEvent* out_event) {
  if (decoder->mouse_used == 0 && (byte & k_mouse_sync) == 0) {
    return false;
  }
  if (decoder->mouse_used < sizeof decoder->mouse) {
    decoder->mouse[decoder->mouse_used++] = byte;
    return false;
  }
  decoder->mouse_used = 0;
  uint8_t flags = decoder->mouse[0];
  int16_t dx = 0;
  int16_t dy = 0;
  if ((flags & k_mouse_overflow) == 0) {
    // PS/2 coordinates are signed nine-bit values. Positive Y means up.
    dx = (int16_t)(decoder->mouse[1] - ((flags & k_mouse_x_negative) != 0 ? 256 : 0));
    dy = (int16_t)(((flags & k_mouse_y_negative) != 0 ? 256 : 0) - byte);
  }
  *out_event =
      (InputEvent){.kind = INPUT_POINTER, .pointer = {dx, dy, (flags & k_mouse_left) != 0}};
  return true;
}

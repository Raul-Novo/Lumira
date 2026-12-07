// SPDX-License-Identifier: MIT
#include "lumira/ps2.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/clock.h"
#include "lumira/hal.h"
#include "lumira/input.h"
#include "lumira/irq_state.h"
#include "ps2_decode.h"

enum {
  PS2_DATA = 0x60,
  PS2_STATUS = 0x64,
  PS2_COMMAND = 0x64,
  PS2_DISABLE_KEYBOARD = 0xad,
  PS2_ENABLE_KEYBOARD = 0xae,
  PS2_DISABLE_MOUSE = 0xa7,
  PS2_ENABLE_MOUSE = 0xa8,
  PS2_READ_CONFIG = 0x20,
  PS2_WRITE_CONFIG = 0x60,
  PS2_ROUTE_MOUSE = 0xd4,
  PS2_DEVICE_RESET = 0xff,
  PS2_DEVICE_ENABLE = 0xf4,
  PS2_KEYBOARD_DISABLE_SCAN = 0xf5,
  PS2_KEYBOARD_SET_SCAN = 0xf0,
  PS2_SCAN_SET = 2,
  PS2_ACK = 0xfa,
  PS2_RESEND = 0xfe,
  PS2_SELFTEST_OK = 0xaa,
  PS2_STANDARD_MOUSE = 0x00,
  PS2_MAX_DISCARDS = 32,
  PS2_QUEUE_SIZE = 128,
  PS2_MAX_POLLS = 2000000,
};

static const unsigned int k_output_full = 1U << 0U;
static const unsigned int k_input_full = 1U << 1U;
static const unsigned int k_auxiliary = 1U << 5U;
static const unsigned int k_receive_error = 3U << 6U;
static const unsigned int k_irq_bits = 3U;
static const unsigned int k_translate = 1U << 6U;
static const unsigned int k_clock_disabled = 3U << 4U;

static const uint64_t k_wait_ns = UINT64_C(1000000000);
static Ps2Decoder s_decoder;
static bool s_ready;
static bool s_interrupts;
static uint8_t s_config;
static InputEvent s_queue[PS2_QUEUE_SIZE];
static unsigned int s_head;
static unsigned int s_count;
static bool s_lost;

static Ps2Status configure_controller(void);
static Ps2Status write_config(uint8_t config);
static Ps2ReadResult decode(uint8_t flags, InputEvent* out_event);
static Ps2Status configure_keyboard(void);
static Ps2Status configure_mouse(void);
static Ps2Status send_port(uint16_t port, uint8_t value);
static Ps2Status send_device(bool auxiliary, uint8_t byte);
static Ps2Status expect_reply(bool auxiliary, uint8_t expected);
static Ps2Status read_reply(bool auxiliary, uint8_t* out_byte);
static Ps2Status wait_status(unsigned int mask, unsigned int expected, uint8_t* out_status);

Ps2Status ps2_initialize(void) {
  if (s_ready || cpu_irq_enabled() || hal_port_read8(PS2_STATUS) == 0xff) {
    return PS2_UNAVAILABLE;
  }
  Ps2Status status = configure_controller();
  if (status == PS2_OK) {
    status = configure_keyboard();
  }
  if (status == PS2_OK) {
    status = configure_mouse();
  }
  if (status == PS2_OK) {
    s_ready = true;
  } else {
    // Best effort: stop reporting bytes from either partially configured port.
    (void)send_port(PS2_COMMAND, PS2_DISABLE_KEYBOARD);
    (void)send_port(PS2_COMMAND, PS2_DISABLE_MOUSE);
  }
  return status;
}

Ps2Status ps2_enable_interrupts(void) {
  if (!s_ready || s_interrupts || cpu_irq_enabled()) {
    return PS2_UNAVAILABLE;
  }
  // Both clock-enable commands succeeded. Preserve the other configuration
  // bits and arm IRQs without taking a controller reply from the data stream.
  uint8_t config = (uint8_t)((s_config & ~k_clock_disabled) | k_irq_bits);
  Ps2Status status = write_config(config);
  if (status == PS2_OK) {
    s_interrupts = true;
  }
  return status;
}

bool ps2_interrupt(bool auxiliary) {
  if (!s_interrupts) {
    return false;
  }
  uint8_t flags = hal_port_read8(PS2_STATUS);
  bool from_mouse = (flags & k_auxiliary) != 0;
  if ((flags & k_output_full) == 0 || from_mouse != auxiliary) {
    return false;  // A stale vector must not steal the other port's byte.
  }
  InputEvent event;
  if (decode(flags, &event) != PS2_EVENT) {
    return false;
  }
  if (s_count == PS2_QUEUE_SIZE) {
    // Drop complete queued events and clear held consumer state before the
    // newest event. Keep the device decoder at its current byte boundary.
    s_count = 0;
    s_lost = true;
  }
  s_queue[(s_head + s_count) % PS2_QUEUE_SIZE] = event;
  ++s_count;
  return true;
}

Ps2ReadResult ps2_read(InputEvent* out_event) {
  if (!s_ready || out_event == NULL || cpu_irq_enabled()) {
    return PS2_EMPTY;
  }
  if (!s_interrupts) {
    uint8_t flags = hal_port_read8(PS2_STATUS);
    return (flags & k_output_full) != 0 ? decode(flags, out_event) : PS2_EMPTY;
  }
  if (s_lost) {
    s_lost = false;
    *out_event = (InputEvent){.kind = INPUT_RESET};
    return PS2_EVENT;
  }
  if (s_count == 0) {
    return PS2_EMPTY;
  }
  *out_event = s_queue[s_head];
  s_head = (s_head + 1U) % PS2_QUEUE_SIZE;
  --s_count;
  return PS2_EVENT;
}

static Ps2ReadResult decode(uint8_t flags, InputEvent* out_event) {
  uint8_t byte = hal_port_read8(PS2_DATA);
  if ((flags & k_receive_error) != 0) {
    s_decoder = (Ps2Decoder){0};
    *out_event = (InputEvent){.kind = INPUT_RESET};
    return PS2_EVENT;
  }
  bool auxiliary = (flags & k_auxiliary) != 0;
  return ps2_decode_byte(&s_decoder, auxiliary, byte, out_event) ? PS2_EVENT : PS2_PARTIAL;
}

static Ps2Status configure_controller(void) {
  Ps2Status status = send_port(PS2_COMMAND, PS2_DISABLE_KEYBOARD);
  if (status == PS2_OK) {
    status = send_port(PS2_COMMAND, PS2_DISABLE_MOUSE);
  }
  if (status != PS2_OK) {
    return status;
  }
  // Flush bytes left by firmware after disabling both device clocks.
  for (unsigned int i = 0; i < PS2_MAX_DISCARDS; ++i) {
    if ((hal_port_read8(PS2_STATUS) & k_output_full) == 0) {
      uint8_t config = 0;
      status = send_port(PS2_COMMAND, PS2_READ_CONFIG);
      if (status == PS2_OK) {
        status = read_reply(false, &config);
      }
      if (status == PS2_OK) {
        // Device commands use synchronous replies before IRQ delivery is armed.
        s_config = (uint8_t)(config & ~(k_irq_bits | k_translate));
        status = write_config(s_config);
      }
      return status;
    }
    (void)hal_port_read8(PS2_DATA);
  }
  return PS2_PROTOCOL_ERROR;
}

static Ps2Status write_config(uint8_t config) {
  Ps2Status status = send_port(PS2_COMMAND, PS2_WRITE_CONFIG);
  return status == PS2_OK ? send_port(PS2_DATA, config) : status;
}

static Ps2Status configure_keyboard(void) {
  Ps2Status status = send_port(PS2_COMMAND, PS2_ENABLE_KEYBOARD);
  if (status == PS2_OK) {
    status = send_device(false, PS2_DEVICE_RESET);
  }
  if (status == PS2_OK) {
    status = expect_reply(false, PS2_SELFTEST_OK);
  }
  static const uint8_t k_setup[] = {PS2_KEYBOARD_DISABLE_SCAN,
                                    PS2_KEYBOARD_SET_SCAN,
                                    PS2_SCAN_SET,
                                    PS2_DEVICE_ENABLE};
  for (size_t i = 0; status == PS2_OK && i < sizeof k_setup; ++i) {
    status = send_device(false, k_setup[i]);
  }
  return status;
}

static Ps2Status configure_mouse(void) {
  Ps2Status status = send_port(PS2_COMMAND, PS2_ENABLE_MOUSE);
  if (status == PS2_OK) {
    status = send_device(true, PS2_DEVICE_RESET);
  }
  if (status == PS2_OK) {
    status = expect_reply(true, PS2_SELFTEST_OK);
  }
  if (status == PS2_OK) {
    status = expect_reply(true, PS2_STANDARD_MOUSE);
  }
  if (status == PS2_OK) {
    status = send_device(true, PS2_DEVICE_ENABLE);
  }
  return status;
}

static Ps2Status send_port(uint16_t port, uint8_t value) {
  uint8_t flags;
  Ps2Status status = wait_status(k_input_full, 0, &flags);
  if (status == PS2_OK) {
    hal_port_write8(port, value);
  }
  return status;
}

static Ps2Status send_device(bool auxiliary, uint8_t byte) {
  for (unsigned int attempt = 0; attempt < 2; ++attempt) {
    Ps2Status status = auxiliary ? send_port(PS2_COMMAND, PS2_ROUTE_MOUSE) : PS2_OK;
    if (status == PS2_OK) {
      status = send_port(PS2_DATA, byte);
    }
    uint8_t reply = 0;
    if (status == PS2_OK) {
      status = read_reply(auxiliary, &reply);
    }
    if (status != PS2_OK || reply == PS2_ACK) {
      return status;
    }
    if (reply != PS2_RESEND) {
      break;
    }
  }
  return PS2_PROTOCOL_ERROR;
}

static Ps2Status expect_reply(bool auxiliary, uint8_t expected) {
  uint8_t byte = 0;
  Ps2Status status = read_reply(auxiliary, &byte);
  if (status == PS2_OK && byte != expected) {
    return PS2_PROTOCOL_ERROR;
  }
  return status;
}

static Ps2Status read_reply(bool auxiliary, uint8_t* out_byte) {
  for (unsigned int i = 0; i < PS2_MAX_DISCARDS; ++i) {
    uint8_t flags;
    Ps2Status status = wait_status(k_output_full, k_output_full, &flags);
    if (status != PS2_OK) {
      return status;
    }
    uint8_t byte = hal_port_read8(PS2_DATA);
    if ((flags & k_receive_error) != 0) {
      return PS2_PROTOCOL_ERROR;
    }
    bool from_mouse = (flags & k_auxiliary) != 0;
    if (from_mouse == auxiliary) {
      *out_byte = byte;
      return PS2_OK;
    }
  }
  return PS2_PROTOCOL_ERROR;
}

static Ps2Status wait_status(unsigned int mask, unsigned int expected, uint8_t* out_status) {
  uint8_t flags = hal_port_read8(PS2_STATUS);
  if ((flags & mask) == expected) {
    *out_status = flags;
    return PS2_OK;
  }
  uint64_t start;
  if (clock_sample_ns(&start) != CLOCK_OK) {
    return PS2_CLOCK_ERROR;
  }
  for (unsigned int i = 0; i < PS2_MAX_POLLS; ++i) {
    flags = hal_port_read8(PS2_STATUS);
    if ((flags & mask) == expected) {
      *out_status = flags;
      return PS2_OK;
    }
    uint64_t now;
    if (clock_sample_ns(&now) != CLOCK_OK || now < start) {
      return PS2_CLOCK_ERROR;
    }
    if (now - start >= k_wait_ns) {
      break;
    }
  }
  return PS2_TIMEOUT;
}

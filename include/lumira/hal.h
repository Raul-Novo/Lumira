// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

// Microsoft x64 ABI. Ring 0 only; no allocation, no ownership transfer.
uint8_t hal_port_read8(uint16_t port);
void hal_port_write8(uint16_t port, uint8_t value);
void hal_port_write32(uint16_t port, uint32_t value);
[[noreturn]] void hal_halt(void);

// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

enum {
  APIC_ID = 0x020,
  APIC_VERSION = 0x030,
  APIC_TASK_PRIORITY = 0x080,
  APIC_EOI = 0x0b0,
  APIC_SPURIOUS = 0x0f0,
  APIC_LVT_CMCI = 0x2f0,
  APIC_ICR_LOW = 0x300,
  APIC_ICR_HIGH = 0x310,
  APIC_LVT_TIMER = 0x320,
  APIC_LVT_THERMAL = 0x330,
  APIC_LVT_PERF = 0x340,
  APIC_LVT_LINT0 = 0x350,
  APIC_LVT_LINT1 = 0x360,
  APIC_LVT_ERROR = 0x370,
  APIC_INITIAL_COUNT = 0x380,
  APIC_CURRENT_COUNT = 0x390,
  APIC_DIVIDE = 0x3e0,
};

static const uint32_t k_apic_lvt_mask = 0x10000;

// Private to the xAPIC HAL. The caller runs on the CPU owning these registers.
[[nodiscard]] uint32_t x64_apic_read(unsigned int reg);
void x64_apic_write(unsigned int reg, uint32_t value);

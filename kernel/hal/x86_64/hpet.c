// SPDX-License-Identifier: MIT
#include "lumira/hpet.h"

#include <stddef.h>
#include <stdint.h>

#include "../../time/clock_math.h"
#include "lumira/pmm.h"

enum {
  HPET_ID = 0x000,
  HPET_PERIOD = 0x004,
  HPET_CONFIG = 0x010,
  HPET_INTERRUPT_STATUS = 0x020,
  HPET_COUNTER_LOW = 0x0f0,
  HPET_COUNTER_HIGH = 0x0f4,
  HPET_TIMER_CONFIG = 0x100,
  HPET_TIMER_STRIDE = 0x020,
  HPET_READ_ATTEMPTS = 8,
};

static const uint32_t k_enable = 1U;
static const uint32_t k_legacy_route = 2U;
static const uint32_t k_counter_64 = 1U << 13U;
static const uint32_t k_id_reserved = 1U << 14U;
static const uint32_t k_timer_level = 1U << 1U;
static const uint32_t k_timer_interrupts = (1U << 2U) | (1U << 14U);
static volatile uint32_t* s_registers;

static void disable_comparators(volatile uint32_t* registers, unsigned int count);

bool hal_hpet_initialize(uintptr_t mapping, uint32_t block_id, uint32_t* out_period) {
  if (mapping == 0 || mapping % PMM_PAGE_SIZE != 0 || out_period == NULL || s_registers != NULL) {
    return false;
  }
  volatile uint32_t* registers = (volatile uint32_t*)mapping;
  uint32_t id = registers[HPET_ID / sizeof *registers];
  uint32_t period = registers[HPET_PERIOD / sizeof *registers];
  if (((id ^ block_id) & ~k_id_reserved) != 0 || (id & 0xffU) == 0 || (id & k_counter_64) == 0 ||
      period == 0 || period > CLOCK_HPET_MAX_PERIOD_FS) {
    return false;
  }
  uint32_t config = registers[HPET_CONFIG / sizeof *registers] & ~(k_enable | k_legacy_route);
  // Program the main counter only while stopped, with no legacy IRQ routing.
  registers[HPET_CONFIG / sizeof *registers] = config;
  disable_comparators(registers, ((id >> 8U) & 0x1fU) + 1U);
  registers[HPET_COUNTER_LOW / sizeof *registers] = 0;
  registers[HPET_COUNTER_HIGH / sizeof *registers] = 0;
  registers[HPET_CONFIG / sizeof *registers] = config | k_enable;
  if ((registers[HPET_CONFIG / sizeof *registers] & (k_enable | k_legacy_route)) != k_enable) {
    return false;
  }
  s_registers = registers;
  *out_period = period;
  return true;
}

bool hal_hpet_read(uint64_t* out_ticks) {
  if (s_registers == NULL || out_ticks == NULL) {
    return false;
  }
  for (unsigned int attempt = 0; attempt < HPET_READ_ATTEMPTS; ++attempt) {
    uint32_t high = s_registers[HPET_COUNTER_HIGH / sizeof *s_registers];
    uint32_t low = s_registers[HPET_COUNTER_LOW / sizeof *s_registers];
    // A carry during the read invalidates the low/high pair. Retry boundedly.
    if (high == s_registers[HPET_COUNTER_HIGH / sizeof *s_registers]) {
      *out_ticks = ((uint64_t)high << 32U) | low;
      return true;
    }
  }
  return false;
}

static void disable_comparators(volatile uint32_t* registers, unsigned int count) {
  uint32_t level_mask = 0;
  for (unsigned int i = 0; i < count; ++i) {
    size_t offset = HPET_TIMER_CONFIG + (i * HPET_TIMER_STRIDE);
    uint32_t config = registers[offset / sizeof *registers];
    if ((config & k_timer_level) != 0) {
      level_mask |= 1U << i;
    }
    registers[offset / sizeof *registers] = config & ~k_timer_interrupts;
  }
  // Each set status bit is cleared by writing one after dropping its route.
  uint32_t pending = registers[HPET_INTERRUPT_STATUS / sizeof *registers] & level_mask;
  registers[HPET_INTERRUPT_STATUS / sizeof *registers] = pending;
}

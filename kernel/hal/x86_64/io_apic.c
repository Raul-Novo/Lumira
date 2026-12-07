// SPDX-License-Identifier: MIT
#include "lumira/io_apic.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/irq_state.h"
#include "lumira/pmm.h"

enum {
  IO_APIC_LIMIT = 16,
  IO_APIC_SELECT = 0,
  IO_APIC_WINDOW = 0x10 / sizeof(uint32_t),
  IO_APIC_ID = 0,
  IO_APIC_VERSION = 1,
  IO_APIC_REDIRECTION_BASE = 0x10,
  IO_APIC_MAX_INPUTS = 120,
  IO_APIC_DEST_SHIFT = 24,
};

typedef struct IoApic {
  volatile uint32_t* mmio;
  uint32_t first;
  uint32_t last;
} IoApic;

static const uint32_t k_mask = 1U << 16U;
static const uint32_t k_active_low = 1U << 13U;
static const uint32_t k_level = 1U << 15U;
static const uint32_t k_writable_low = 0x0001afffU;
static IoApic s_units[IO_APIC_LIMIT];
static size_t s_count;

static uint32_t read_register(const IoApic* unit, uint32_t reg);
static void write_register(const IoApic* unit, uint32_t reg, uint32_t value);
static bool validate_unit(const HalIoApicMapping* mapping, IoApic* unit);
static bool overlaps(const IoApic* unit, size_t preceding);
static bool set_mask(const IoApic* unit, uint32_t reg, bool masked);
static const IoApic* find_unit(uint32_t gsi);

bool hal_io_apic_initialize(const HalIoApicMapping* mappings, size_t count) {
  if (mappings == NULL || count == 0 || count > IO_APIC_LIMIT || s_count != 0 ||
      cpu_irq_enabled()) {
    return false;
  }
  for (size_t i = 0; i < count; ++i) {
    if (!validate_unit(&mappings[i], &s_units[i]) || overlaps(&s_units[i], i)) {
      return false;
    }
  }
  for (size_t i = 0; i < count; ++i) {
    const IoApic* unit = &s_units[i];
    uint32_t inputs = unit->last - unit->first + 1;
    for (uint32_t pin = 0; pin < inputs; ++pin) {
      if (!set_mask(unit, IO_APIC_REDIRECTION_BASE + (2U * pin), true)) {
        return false;
      }
    }
  }
  s_count = count;
  return true;
}

bool hal_io_apic_route(HalIoApicRoute route) {
  const IoApic* unit = find_unit(route.gsi);
  if (unit == NULL || route.destination >= UINT8_MAX || route.vector < 32 ||
      route.vector == UINT8_MAX) {
    return false;
  }
  uint32_t reg = IO_APIC_REDIRECTION_BASE + (2U * (route.gsi - unit->first));
  if (!set_mask(unit, reg, true)) {
    return false;
  }
  uint32_t high = route.destination << (unsigned int)IO_APIC_DEST_SHIFT;
  uint32_t low = k_mask | (uint32_t)route.vector;
  if (route.active_low) {
    low |= k_active_low;
  }
  if (route.level) {
    low |= k_level;
  }
  write_register(unit, reg + 1, high);
  write_register(unit, reg, low);
  return ((read_register(unit, reg + 1) >> (unsigned int)IO_APIC_DEST_SHIFT) == route.destination &&
          (read_register(unit, reg) & k_writable_low) == low) != 0;
}

bool hal_io_apic_mask(uint32_t gsi, bool masked) {
  const IoApic* unit = find_unit(gsi);
  return (unit != NULL &&
          set_mask(unit, IO_APIC_REDIRECTION_BASE + (2U * (gsi - unit->first)), masked)) != 0;
}

static bool validate_unit(const HalIoApicMapping* mapping, IoApic* unit) {
  if (mapping->address == 0 || mapping->address % PMM_PAGE_SIZE != 0) {
    return false;
  }
  *unit = (IoApic){(volatile uint32_t*)mapping->address, mapping->gsi_base, 0};
  uint32_t version = read_register(unit, IO_APIC_VERSION);
  uint32_t last_pin = (version >> 16U) & 0xffU;
  uint8_t id = (uint8_t)(read_register(unit, IO_APIC_ID) >> (unsigned int)IO_APIC_DEST_SHIFT);
  if ((version & 0xffU) == 0 || (version & 0xffU) == 0xffU || id != mapping->id ||
      last_pin >= IO_APIC_MAX_INPUTS || last_pin > UINT32_MAX - unit->first) {
    return false;
  }
  unit->last = unit->first + last_pin;
  return true;
}

static bool overlaps(const IoApic* unit, size_t preceding) {
  for (size_t i = 0; i < preceding; ++i) {
    if (s_units[i].mmio == unit->mmio ||
        (s_units[i].first <= unit->last && unit->first <= s_units[i].last)) {
      return true;
    }
  }
  return false;
}

static bool set_mask(const IoApic* unit, uint32_t reg, bool masked) {
  uint32_t low = read_register(unit, reg) & k_writable_low;
  write_register(unit, reg, masked ? low | k_mask : low & ~k_mask);
  bool observed = (read_register(unit, reg) & k_mask) != 0;
  return (observed == masked) != 0;
}

static const IoApic* find_unit(uint32_t gsi) {
  if (cpu_irq_enabled()) {
    return NULL;
  }
  for (size_t i = 0; i < s_count; ++i) {
    const IoApic* unit = &s_units[i];
    if (unit->first <= gsi && gsi <= unit->last) {
      return unit;
    }
  }
  return NULL;
}

static uint32_t read_register(const IoApic* unit, uint32_t reg) {
  unit->mmio[IO_APIC_SELECT] = reg;
  return unit->mmio[IO_APIC_WINDOW];
}

static void write_register(const IoApic* unit, uint32_t reg, uint32_t value) {
  unit->mmio[IO_APIC_SELECT] = reg;
  unit->mmio[IO_APIC_WINDOW] = value;
}

// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct HalIoApicMapping {
  uintptr_t address;
  uint32_t gsi_base;
  uint8_t id;
} HalIoApicMapping;

typedef struct HalIoApicRoute {
  uint32_t gsi;
  uint32_t destination;
  uint8_t vector;
  bool active_low;
  bool level;
} HalIoApicRoute;

// BSP-only, IF=0. Mappings stay resident, RW/NX and strong UC. Discovers the
// GSI extents and masks each input before publishing the controller set.
[[nodiscard]] bool hal_io_apic_initialize(const HalIoApicMapping* mappings, size_t count);

// BSP-only, IF=0. Program a fixed unicast route and leave the input masked.
// Unmask only after the destination handler and device are ready.
[[nodiscard]] bool hal_io_apic_route(HalIoApicRoute route);
[[nodiscard]] bool hal_io_apic_mask(uint32_t gsi, bool masked);

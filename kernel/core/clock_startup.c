// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "address_windows.h"
#include "lumira/acpi.h"
#include "lumira/clock.h"
#include "lumira/diagnostic.h"
#include "lumira/memory_map.h"
#include "lumira/vmm.h"
#include "startup.h"

static const uint64_t k_hpet_window = KERNEL_WINDOW_HPET;

bool kernel_clock_initialize(Vmm* virtual_memory,
                             const AcpiHpet* hpet,
                             const MemoryRange* ranges,
                             size_t count) {
  if (!kernel_map_device(virtual_memory, k_hpet_window, hpet->physical, ranges, count)) {
    return false;
  }
  ClockStatus status = clock_initialize((uintptr_t)k_hpet_window, hpet->block_id);
  if (status != CLOCK_OK) {
    static const char k_failure[] = "CLOCK:HPET:FAIL=";
    diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
    return false;
  }
  uint32_t period;
  if (clock_period_fs(&period) != CLOCK_OK) {
    return false;
  }
  static const char k_address[] = "CLOCK:HPET:PHYS=";
  static const char k_period[] = "CLOCK:HPET:PERIOD_FS=";
  diag_value(k_address, sizeof k_address - 1, hpet->physical);
  diag_value(k_period, sizeof k_period - 1, period);
  return true;
}

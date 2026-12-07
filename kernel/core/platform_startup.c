// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/acpi.h"
#include "lumira/boot.h"
#include "lumira/diagnostic.h"
#include "lumira/memory_map.h"
#include "startup.h"

typedef struct FirmwareView {
  uint64_t hhdm;
  const MemoryRange* ranges;
  size_t count;
} FirmwareView;

static const unsigned char* firmware_view(const void* context, uint64_t physical, size_t size);
static bool firmware_span(const FirmwareView* memory, uint64_t physical, size_t size);

bool kernel_platform_discover(const BootInfo* info,
                              const MemoryRange* ranges,
                              size_t count,
                              PlatformBootInfo* out_platform) {
  FirmwareView memory = {info->hhdm_offset, ranges, count};
  AcpiReader reader = {firmware_view, &memory};
  PlatformBootInfo platform = {0};
  AcpiStatus status = acpi_find_hpet(&reader, info->rsdp_physical, &platform.hpet);
  if (status != ACPI_OK) {
    static const char k_failure[] = "CLOCK:ACPI:FAIL=";
    diag_value(k_failure, sizeof k_failure - 1, (uint64_t)status);
    return false;
  }
  // Legacy input is optional. Do not probe I/O ports if firmware is silent.
  status = acpi_find_i8042(&reader, info->rsdp_physical, &platform.i8042);
  if (status != ACPI_OK) {
    static const char k_unavailable[] = "INPUT:ACPI:UNAVAILABLE=";
    diag_value(k_unavailable, sizeof k_unavailable - 1, (uint64_t)status);
  }
  if (platform.i8042) {
    status = acpi_find_interrupts(&reader, info->rsdp_physical, &platform.interrupts);
    if (status != ACPI_OK) {
      static const char k_irq_unavailable[] = "INPUT:MADT:UNAVAILABLE=";
      diag_value(k_irq_unavailable, sizeof k_irq_unavailable - 1, (uint64_t)status);
    }
  }
  *out_platform = platform;
  return true;
}

static const unsigned char* firmware_view(const void* context, uint64_t physical, size_t size) {
  const FirmwareView* memory = context;
  // The reader borrows the Limine HHDM only before boot_retire and CR3 switch.
  if (physical > UINT64_MAX - memory->hhdm || size > UINT64_MAX - memory->hhdm - physical ||
      !firmware_span(memory, physical, size)) {
    return NULL;
  }
  return (const unsigned char*)(uintptr_t)(memory->hhdm + physical);
}

static bool firmware_span(const FirmwareView* memory, uint64_t physical, size_t size) {
  uint64_t cursor = physical;
  uint64_t end = physical + size;
  for (size_t i = 0; i < memory->count && cursor < end; ++i) {
    const MemoryRange* range = &memory->ranges[i];
    uint64_t limit = range->base + range->length;
    if (cursor >= limit) {
      continue;
    }
    // A gap or any unrelated memory type blocks the entire requested view.
    if (cursor < range->base ||
        (range->kind != MEMORY_ACPI_RECLAIMABLE && range->kind != MEMORY_ACPI_NVS &&
         range->kind != MEMORY_RESERVED_MAPPED)) {
      return false;
    }
    cursor = limit;
  }
  return cursor >= end;
}

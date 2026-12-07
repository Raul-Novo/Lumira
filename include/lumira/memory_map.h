// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

// Value records, independent of firmware/bootloader encodings. Unknown = reserved.
typedef enum MemoryKind {
  MEMORY_RESERVED,
  MEMORY_USABLE,
  MEMORY_BOOT_RECLAIMABLE,
  MEMORY_ACPI_RECLAIMABLE,
  MEMORY_ACPI_NVS,
  MEMORY_BAD,
  MEMORY_KERNEL_MODULES,
  MEMORY_FRAMEBUFFER,
  MEMORY_RESERVED_MAPPED,
} MemoryKind;

typedef struct MemoryRange {
  uint64_t base;
  uint64_t length;
  MemoryKind kind;
} MemoryRange;

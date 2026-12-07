// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Return a stable readable view of precisely the requested physical span, or
// NULL if unsupported/unmapped. Keep every view stable until the ACPI query returns.
typedef const unsigned char* (*AcpiReadView)(const void* context, uint64_t physical, size_t size);
typedef struct AcpiReader {
  AcpiReadView view;
  const void* context;
} AcpiReader;

typedef struct AcpiHpet {
  uint64_t physical;
  uint32_t block_id;
} AcpiHpet;

enum {
  ACPI_MAX_IO_APICS = 8,
  ACPI_ISA_IRQS = 16,
};

typedef struct AcpiIoApic {
  uint32_t physical;
  uint32_t gsi_base;
  uint8_t id;
} AcpiIoApic;

typedef struct AcpiIsaRoute {
  uint32_t gsi;
  bool active_low;
  bool level;
} AcpiIsaRoute;

typedef struct AcpiInterrupts {
  AcpiIoApic io_apics[ACPI_MAX_IO_APICS];
  size_t count;
  AcpiIsaRoute isa[ACPI_ISA_IRQS];
} AcpiInterrupts;

typedef enum AcpiStatus {
  ACPI_OK,
  ACPI_INVALID_ARGUMENT,
  ACPI_NOT_READABLE,
  ACPI_INVALID_TABLE,
  ACPI_UNSUPPORTED,
  ACPI_NOT_FOUND,
} AcpiStatus;

// Validates ACPI 2+ RSDP/XSDT and the primary HPET description. The caller
// supplies a bounded reader for immutable firmware bytes. Outputs are values,
// never borrowed pointers, and are unchanged on failure.
[[nodiscard]] AcpiStatus
acpi_find_hpet(const AcpiReader* reader, uint64_t rsdp, AcpiHpet* out_hpet);

// Read the IA-PC 8042 capability from a unique, checksum-valid FADT.
// Leaves the output unchanged on failure.
[[nodiscard]] AcpiStatus
acpi_find_i8042(const AcpiReader* reader, uint64_t rsdp, bool* out_present);

// Read IOAPICs and ISA overrides from a unique, checksum-valid MADT.
// ISA lines without an override use high-active edge-triggered identity
// routes. The value snapshot is committed only after full validation.
[[nodiscard]] AcpiStatus
acpi_find_interrupts(const AcpiReader* reader, uint64_t rsdp, AcpiInterrupts* out_interrupts);

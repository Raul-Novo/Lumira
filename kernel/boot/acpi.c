// SPDX-License-Identifier: MIT
#include "lumira/acpi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/bytes.h"
#include "lumira/pmm.h"

enum {
  ACPI_RSDP_V1_SIZE = 20,
  ACPI_RSDP_SIZE = 36,
  ACPI_SDT_SIZE = 36,
  ACPI_HPET_SIZE = 56,
  ACPI_MAX_RSDP = 4096,
  ACPI_MAX_XSDT_ENTRIES = 1024,
  ACPI_MAX_HPET = 4096,
  ACPI_FADT_BOOT_ARCH = 109,
  ACPI_FADT_BOOT_8042 = 1U << 1U,
  ACPI_MAX_FADT = 4096,
  ACPI_MADT_HEADER = 44,
  ACPI_MAX_MADT = 32768,
  ACPI_MADT_IO_APIC = 1,
  ACPI_MADT_OVERRIDE = 2,
  ACPI_MADT_IO_APIC_SIZE = 12,
  ACPI_MADT_OVERRIDE_SIZE = 10,
};

static AcpiStatus read_xsdt_address(const AcpiReader* reader, uint64_t rsdp, uint64_t* out_xsdt);
static AcpiStatus read_xsdt(const AcpiReader* reader,
                            uint64_t rsdp,
                            const unsigned char** out_data,
                            size_t* out_size);
static AcpiStatus
scan_hpet(const AcpiReader* reader, const unsigned char* xsdt, size_t size, AcpiHpet* out_hpet);
static AcpiStatus
scan_fadt(const AcpiReader* reader, const unsigned char* xsdt, size_t size, bool* out_present);
static AcpiStatus
read_boot_flags(const AcpiReader* reader, uint64_t physical, size_t size, bool* out_present);
static AcpiStatus
read_hpet(const AcpiReader* reader, uint64_t physical, size_t size, AcpiHpet* out_hpet);
static AcpiStatus find_madt(const AcpiReader* reader,
                            const unsigned char* xsdt,
                            size_t size,
                            uint64_t* out_address,
                            size_t* out_size);
static AcpiStatus parse_madt(const unsigned char* data, size_t size, AcpiInterrupts* result);
static AcpiStatus add_io_apic(AcpiInterrupts* result, const unsigned char* entry);
static AcpiStatus add_isa_route(AcpiInterrupts* result, const unsigned char* entry, uint32_t* seen);
static const unsigned char* view(const AcpiReader* reader, uint64_t physical, size_t size);
static bool signature(const unsigned char* data, const char* expected, size_t size);
static bool checksum(const unsigned char* data, size_t size);

AcpiStatus acpi_find_hpet(const AcpiReader* reader, uint64_t rsdp, AcpiHpet* out_hpet) {
  if (reader == NULL || reader->view == NULL || rsdp == 0 || out_hpet == NULL) {
    return ACPI_INVALID_ARGUMENT;
  }
  const unsigned char* xsdt;
  size_t size;
  AcpiStatus status = read_xsdt(reader, rsdp, &xsdt, &size);
  return status == ACPI_OK ? scan_hpet(reader, xsdt, size, out_hpet) : status;
}

AcpiStatus acpi_find_i8042(const AcpiReader* reader, uint64_t rsdp, bool* out_present) {
  if (reader == NULL || reader->view == NULL || rsdp == 0 || out_present == NULL) {
    return ACPI_INVALID_ARGUMENT;
  }
  const unsigned char* xsdt;
  size_t size;
  AcpiStatus status = read_xsdt(reader, rsdp, &xsdt, &size);
  return status == ACPI_OK ? scan_fadt(reader, xsdt, size, out_present) : status;
}

AcpiStatus
acpi_find_interrupts(const AcpiReader* reader, uint64_t rsdp, AcpiInterrupts* out_interrupts) {
  if (reader == NULL || reader->view == NULL || rsdp == 0 || out_interrupts == NULL) {
    return ACPI_INVALID_ARGUMENT;
  }
  const unsigned char* xsdt;
  size_t size;
  AcpiStatus status = read_xsdt(reader, rsdp, &xsdt, &size);
  if (status != ACPI_OK) {
    return status;
  }
  uint64_t address = 0;
  status = find_madt(reader, xsdt, size, &address, &size);
  if (status != ACPI_OK) {
    return status;
  }
  if (size < ACPI_MADT_HEADER || size > ACPI_MAX_MADT) {
    return ACPI_INVALID_TABLE;
  }
  const unsigned char* data = view(reader, address, size);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  if (!checksum(data, size)) {
    return ACPI_INVALID_TABLE;
  }
  AcpiInterrupts interrupts = {0};
  status = parse_madt(data, size, &interrupts);
  if (status == ACPI_OK) {
    *out_interrupts = interrupts;
  }
  return status;
}

static AcpiStatus read_xsdt_address(const AcpiReader* reader, uint64_t rsdp, uint64_t* out_xsdt) {
  const unsigned char* data = view(reader, rsdp, ACPI_RSDP_V1_SIZE);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  if (!signature(data, "RSD PTR ", 8) || !checksum(data, ACPI_RSDP_V1_SIZE)) {
    return ACPI_INVALID_TABLE;
  }
  if (data[15] < 2) {
    return ACPI_UNSUPPORTED;
  }
  data = view(reader, rsdp, ACPI_RSDP_SIZE);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  size_t size = (size_t)bytes_read_le(data + 20, 4);
  if (size < ACPI_RSDP_SIZE || size > ACPI_MAX_RSDP) {
    return ACPI_INVALID_TABLE;
  }
  data = view(reader, rsdp, size);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  uint64_t xsdt = bytes_read_le(data + 24, 8);
  if (!checksum(data, size) || xsdt == 0) {
    return ACPI_INVALID_TABLE;
  }
  *out_xsdt = xsdt;
  return ACPI_OK;
}

static AcpiStatus read_xsdt(const AcpiReader* reader,
                            uint64_t rsdp,
                            const unsigned char** out_data,
                            size_t* out_size) {
  uint64_t xsdt;
  AcpiStatus status = read_xsdt_address(reader, rsdp, &xsdt);
  if (status != ACPI_OK) {
    return status;
  }
  const unsigned char* data = view(reader, xsdt, ACPI_SDT_SIZE);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  size_t size = (size_t)bytes_read_le(data + 4, 4);
  if (!signature(data, "XSDT", 4) || size < ACPI_SDT_SIZE ||
      size > ACPI_SDT_SIZE + (ACPI_MAX_XSDT_ENTRIES * sizeof(uint64_t)) ||
      (size - ACPI_SDT_SIZE) % sizeof(uint64_t) != 0) {
    return ACPI_INVALID_TABLE;
  }
  data = view(reader, xsdt, size);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  if (!checksum(data, size)) {
    return ACPI_INVALID_TABLE;
  }
  *out_data = data;
  *out_size = size;
  return ACPI_OK;
}

static AcpiStatus
scan_hpet(const AcpiReader* reader, const unsigned char* xsdt, size_t size, AcpiHpet* out_hpet) {
  AcpiHpet found = {0};
  for (size_t offset = ACPI_SDT_SIZE; offset < size; offset += sizeof(uint64_t)) {
    uint64_t physical = bytes_read_le(xsdt + offset, sizeof(uint64_t));
    const unsigned char* header = view(reader, physical, ACPI_SDT_SIZE);
    if (header == NULL) {
      return ACPI_NOT_READABLE;
    }
    if (!signature(header, "HPET", 4)) {
      continue;
    }
    AcpiHpet hpet;
    AcpiStatus status = read_hpet(reader, physical, (size_t)bytes_read_le(header + 4, 4), &hpet);
    if (status == ACPI_NOT_FOUND) {
      continue;  // A secondary HPET block is not the requested reference.
    }
    if (status != ACPI_OK) {
      return status;
    }
    if (found.physical != 0) {
      return ACPI_INVALID_TABLE;  // The primary block must be unique.
    }
    found = hpet;
  }
  if (found.physical == 0) {
    return ACPI_NOT_FOUND;
  }
  *out_hpet = found;
  return ACPI_OK;
}

static AcpiStatus
scan_fadt(const AcpiReader* reader, const unsigned char* xsdt, size_t size, bool* out_present) {
  bool found = false;
  bool present = false;
  for (size_t offset = ACPI_SDT_SIZE; offset < size; offset += sizeof(uint64_t)) {
    uint64_t physical = bytes_read_le(xsdt + offset, sizeof(uint64_t));
    const unsigned char* header = view(reader, physical, ACPI_SDT_SIZE);
    if (header == NULL) {
      return ACPI_NOT_READABLE;
    }
    if (!signature(header, "FACP", 4)) {
      continue;
    }
    if (found) {
      return ACPI_INVALID_TABLE;
    }
    AcpiStatus status =
        read_boot_flags(reader, physical, (size_t)bytes_read_le(header + 4, 4), &present);
    if (status != ACPI_OK) {
      return status;
    }
    found = true;
  }
  if (!found) {
    return ACPI_NOT_FOUND;
  }
  *out_present = present;
  return ACPI_OK;
}

static AcpiStatus
read_boot_flags(const AcpiReader* reader, uint64_t physical, size_t size, bool* out_present) {
  if (size < ACPI_FADT_BOOT_ARCH + sizeof(uint16_t) || size > ACPI_MAX_FADT) {
    return ACPI_INVALID_TABLE;
  }
  const unsigned char* data = view(reader, physical, size);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  if (!checksum(data, size)) {
    return ACPI_INVALID_TABLE;
  }
  if (data[8] < 3) {
    return ACPI_UNSUPPORTED;  // Earlier FADT layouts do not define these flags.
  }
  *out_present = (bytes_read_le(data + ACPI_FADT_BOOT_ARCH, sizeof(uint16_t)) &
                  (uint64_t)ACPI_FADT_BOOT_8042) != 0;
  return ACPI_OK;
}

static AcpiStatus
read_hpet(const AcpiReader* reader, uint64_t physical, size_t size, AcpiHpet* out_hpet) {
  if (size < ACPI_HPET_SIZE || size > ACPI_MAX_HPET) {
    return ACPI_INVALID_TABLE;
  }
  const unsigned char* data = view(reader, physical, size);
  if (data == NULL) {
    return ACPI_NOT_READABLE;
  }
  if (!checksum(data, size)) {
    return ACPI_INVALID_TABLE;
  }
  if (data[52] != 0) {
    return ACPI_NOT_FOUND;
  }
  if (data[8] != 1) {
    return ACPI_UNSUPPORTED;
  }
  // Platform subset: system memory at a page-aligned address. This driver
  // uses DWORD accesses. GAS width/access size may be unspecified by firmware.
  uint64_t address = bytes_read_le(data + 44, 8);
  if (data[40] != 0 || (data[41] != 0 && data[41] != 64) || data[42] != 0 ||
      (data[43] != 0 && data[43] != 3 && data[43] != 4) || address == 0 ||
      address % PMM_PAGE_SIZE != 0) {
    return ACPI_UNSUPPORTED;
  }
  *out_hpet = (AcpiHpet){address, (uint32_t)bytes_read_le(data + 36, 4)};
  return ACPI_OK;
}

static AcpiStatus find_madt(const AcpiReader* reader,
                            const unsigned char* xsdt,
                            size_t size,
                            uint64_t* out_address,
                            size_t* out_size) {
  uint64_t address = 0;
  size_t table_size = 0;
  for (size_t offset = ACPI_SDT_SIZE; offset < size; offset += sizeof(uint64_t)) {
    uint64_t physical = bytes_read_le(xsdt + offset, sizeof(uint64_t));
    const unsigned char* header = view(reader, physical, ACPI_SDT_SIZE);
    if (header == NULL) {
      return ACPI_NOT_READABLE;
    }
    if (signature(header, "APIC", 4)) {
      if (address != 0) {
        return ACPI_INVALID_TABLE;
      }
      address = physical;
      table_size = (size_t)bytes_read_le(header + 4, 4);
    }
  }
  if (address == 0) {
    return ACPI_NOT_FOUND;
  }
  *out_address = address;
  *out_size = table_size;
  return ACPI_OK;
}

static AcpiStatus parse_madt(const unsigned char* data, size_t size, AcpiInterrupts* result) {
  for (uint32_t i = 0; i < ACPI_ISA_IRQS; ++i) {
    result->isa[i].gsi = i;
  }
  uint32_t overrides = 0;
  for (size_t offset = ACPI_MADT_HEADER; offset < size;) {
    if (size - offset < 2) {
      return ACPI_INVALID_TABLE;
    }
    const unsigned char* entry = data + offset;
    size_t length = entry[1];
    if (length < 2 || length > size - offset) {
      return ACPI_INVALID_TABLE;
    }
    AcpiStatus status = ACPI_OK;
    switch (entry[0]) {
      case ACPI_MADT_IO_APIC:
        status = length == ACPI_MADT_IO_APIC_SIZE ? add_io_apic(result, entry) : ACPI_INVALID_TABLE;
        break;
      case ACPI_MADT_OVERRIDE:
        status = length == ACPI_MADT_OVERRIDE_SIZE ? add_isa_route(result, entry, &overrides)
                                                   : ACPI_INVALID_TABLE;
        break;
      default:
        break;
    }
    if (status != ACPI_OK) {
      return status;
    }
    offset += length;
  }
  return result->count != 0 ? ACPI_OK : ACPI_NOT_FOUND;
}

static AcpiStatus add_io_apic(AcpiInterrupts* result, const unsigned char* entry) {
  uint32_t address = (uint32_t)bytes_read_le(entry + 4, 4);
  uint32_t base = (uint32_t)bytes_read_le(entry + 8, 4);
  if (entry[3] != 0 || address == 0 || address % PMM_PAGE_SIZE != 0) {
    return ACPI_INVALID_TABLE;
  }
  for (size_t i = 0; i < result->count; ++i) {
    const AcpiIoApic* previous = &result->io_apics[i];
    if (previous->id == entry[2] || previous->physical == address || previous->gsi_base == base) {
      return ACPI_INVALID_TABLE;
    }
  }
  if (result->count == ACPI_MAX_IO_APICS) {
    return ACPI_UNSUPPORTED;
  }
  result->io_apics[result->count] = (AcpiIoApic){address, base, entry[2]};
  ++result->count;
  return ACPI_OK;
}

static AcpiStatus
add_isa_route(AcpiInterrupts* result, const unsigned char* entry, uint32_t* seen) {
  unsigned int irq = entry[3];
  uint32_t flags = (uint32_t)bytes_read_le(entry + 8, 2);
  unsigned int polarity = flags & 3U;
  unsigned int trigger = (flags >> 2U) & 3U;
  if (entry[2] != 0 || irq >= ACPI_ISA_IRQS || flags > 15U || polarity == 2 || trigger == 2 ||
      (*seen & (1U << irq)) != 0) {
    return ACPI_INVALID_TABLE;
  }
  *seen |= 1U << irq;
  result->isa[irq] =
      (AcpiIsaRoute){(uint32_t)bytes_read_le(entry + 4, 4), polarity == 3, trigger == 3};
  return ACPI_OK;
}

static const unsigned char* view(const AcpiReader* reader, uint64_t physical, size_t size) {
  if (physical == 0 || size == 0 || size - 1 > UINT64_MAX - physical) {
    return NULL;
  }
  return reader->view(reader->context, physical, size);
}

static bool signature(const unsigned char* data, const char* expected, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    if (data[i] != (unsigned char)expected[i]) {
      return false;
    }
  }
  return true;
}

static bool checksum(const unsigned char* data, size_t size) {
  uint32_t sum = 0;
  for (size_t i = 0; i < size; ++i) {
    sum += data[i];
  }
  return (sum & 0xffU) == 0;
}

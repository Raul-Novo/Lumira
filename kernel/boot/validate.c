// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <limine.h>

#include "boot_internal.h"
#include "lumira/boot.h"
#include "lumira/civil_time.h"
#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"

static bool memory_is_valid(const struct limine_memmap_response* memory, uint64_t* out_usable);
static bool snapshot_framebuffer(const struct limine_framebuffer* source,
                                 uint64_t hhdm,
                                 BootFramebuffer* out_framebuffer);
typedef struct DesktopOptions {
  uint16_t scale;
  bool reduced_motion;
} DesktopOptions;

static DisplaySize monitor_size(const unsigned char* edid, uint64_t size);
static DesktopOptions desktop_options(const char* command);
static uint16_t scale_token(const char* token, size_t bytes);
static bool command_space(char byte);
static BootTestMode command_test_mode(const char* command);
static bool command_matches(const char* command, const char* expected, size_t size);
static MemoryKind memory_kind(uint64_t type);

BootStatus boot_validate(const BootResponses* responses, BootInfo* out_info) {
  if (responses == NULL || out_info == NULL) {
    return BOOT_INVALID_ARGUMENT;
  }
  if (responses->loader == NULL || responses->firmware == NULL || responses->memory == NULL ||
      responses->hhdm == NULL || responses->framebuffer == NULL || responses->executable == NULL ||
      responses->command == NULL || responses->rsdp == NULL) {
    return BOOT_MISSING_RESPONSE;
  }
  uint64_t rsdp = (uintptr_t)responses->rsdp->address;
  // Limine base revision 6 provides the RSDP as an HHDM address.
  if (responses->firmware->firmware_type != LIMINE_FIRMWARE_TYPE_EFI64 ||
      responses->loader->name == NULL || responses->loader->version == NULL ||
      responses->command->cmdline == NULL || rsdp <= responses->hhdm->offset ||
      responses->hhdm->offset < UINT64_C(0xffff800000000000) ||
      (responses->hhdm->offset & 0xfffU) != 0 ||
      responses->executable->virtual_base < UINT64_C(0xffffffff80000000)) {
    return BOOT_INVALID_ENVIRONMENT;
  }
  uint64_t usable_bytes = 0;
  if (!memory_is_valid(responses->memory, &usable_bytes)) {
    return BOOT_INVALID_MEMORY_MAP;
  }
  BootFramebuffer framebuffer;
  if (responses->framebuffer->framebuffer_count == 0 ||
      responses->framebuffer->framebuffers == NULL ||
      !snapshot_framebuffer(responses->framebuffer->framebuffers[0],
                            responses->hhdm->offset,
                            &framebuffer)) {
    return BOOT_INVALID_FRAMEBUFFER;
  }
  DesktopOptions options = desktop_options(responses->command->cmdline);
  BootInfo info = {
      .memory_entries = responses->memory->entry_count,
      .usable_bytes = usable_bytes,
      .hhdm_offset = responses->hhdm->offset,
      .kernel_physical = responses->executable->physical_base,
      .kernel_virtual = responses->executable->virtual_base,
      .rsdp_physical = rsdp - responses->hhdm->offset,
      .framebuffer = framebuffer,
      .test_mode = command_test_mode(responses->command->cmdline),
      .reduced_motion = options.reduced_motion,
      .desktop_scale = options.scale,
  };
  if (responses->date != NULL && responses->date->timestamp >= 0 &&
      (uint64_t)responses->date->timestamp <= CIVIL_LAST_SECOND) {
    info.utc_seconds = (uint64_t)responses->date->timestamp;
    info.utc_available = true;
  }
  *out_info = info;
  return BOOT_OK;
}

BootStatus boot_normalize_memory(const struct limine_memmap_response* memory,
                                 MemoryRange* out_ranges,
                                 size_t capacity,
                                 size_t* out_count) {
  if (out_ranges == NULL || out_count == NULL) {
    return BOOT_INVALID_ARGUMENT;
  }
  uint64_t usable = 0;
  if (!memory_is_valid(memory, &usable)) {
    return BOOT_INVALID_MEMORY_MAP;
  }
  if (memory->entry_count > capacity) {
    return BOOT_BUFFER_TOO_SMALL;
  }
  for (size_t i = 0; i < (size_t)memory->entry_count; ++i) {
    const struct limine_memmap_entry* source = memory->entries[i];
    out_ranges[i] = (MemoryRange){source->base, source->length, memory_kind(source->type)};
  }
  *out_count = (size_t)memory->entry_count;
  return BOOT_OK;
}

static bool memory_is_valid(const struct limine_memmap_response* memory, uint64_t* out_usable) {
  if (memory == NULL || memory->entry_count == 0 || memory->entry_count > BOOT_MAX_MEMORY_RANGES ||
      memory->entries == NULL) {
    return false;
  }
  uint64_t usable = 0;
  uint64_t previous_end = 0;
  for (uint64_t i = 0; i < memory->entry_count; ++i) {
    const struct limine_memmap_entry* entry = memory->entries[i];
    if (entry == NULL || entry->length == 0 || entry->length > UINT64_MAX - entry->base ||
        entry->base < previous_end) {
      return false;
    }
    previous_end = entry->base + entry->length;
    if (entry->type == LIMINE_MEMMAP_USABLE) {
      if ((entry->base & 0xfffU) != 0 || (entry->length & 0xfffU) != 0 ||
          entry->length > UINT64_MAX - usable) {
        return false;
      }
      usable += entry->length;
    }
  }
  if (usable == 0) {
    return false;
  }
  *out_usable = usable;
  return true;
}

static MemoryKind memory_kind(uint64_t type) {
  switch (type) {
    case LIMINE_MEMMAP_USABLE:
      return MEMORY_USABLE;
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
      return MEMORY_BOOT_RECLAIMABLE;
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
      return MEMORY_ACPI_RECLAIMABLE;
    case LIMINE_MEMMAP_ACPI_NVS:
      return MEMORY_ACPI_NVS;
    case LIMINE_MEMMAP_BAD_MEMORY:
      return MEMORY_BAD;
    case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
      return MEMORY_KERNEL_MODULES;
    case LIMINE_MEMMAP_FRAMEBUFFER:
      return MEMORY_FRAMEBUFFER;
    case LIMINE_MEMMAP_RESERVED_MAPPED:
      return MEMORY_RESERVED_MAPPED;
    default:
      return MEMORY_RESERVED;
  }
}

static bool snapshot_framebuffer(const struct limine_framebuffer* source,
                                 uint64_t hhdm,
                                 BootFramebuffer* out_framebuffer) {
  if (source == NULL || source->memory_model != LIMINE_FRAMEBUFFER_RGB ||
      source->width > UINT32_MAX || source->height > UINT32_MAX || source->pitch > UINT32_MAX ||
      (uintptr_t)source->address <= hhdm) {
    return false;
  }
  BootFramebuffer framebuffer = {
      .physical = (uintptr_t)source->address - hhdm,
      .layout = {.width = (uint32_t)source->width,
                 .height = (uint32_t)source->height,
                 .pitch = (uint32_t)source->pitch,
                 .bpp = source->bpp,
                 .red = {source->red_mask_size, source->red_mask_shift},
                 .green = {source->green_mask_size, source->green_mask_shift},
                 .blue = {source->blue_mask_size, source->blue_mask_shift}},
  };
  size_t bytes;
  if (!framebuffer_footprint(&framebuffer.layout, &bytes) ||
      bytes - 1 > UINTPTR_MAX - (uintptr_t)source->address) {
    return false;
  }
  framebuffer.monitor = monitor_size(source->edid, source->edid_size);
  *out_framebuffer = framebuffer;
  return true;
}

static DisplaySize monitor_size(const unsigned char* edid, uint64_t size) {
  enum {
    EDID_BASE_BYTES = 128,
    EDID_VERSION = 18,
    EDID_REVISION = 19,
    EDID_WIDTH_CM = 21,
    EDID_HEIGHT_CM = 22,
  };
  static const unsigned char k_header[] = {0, 255, 255, 255, 255, 255, 255, 0};
  if (edid == NULL || size < EDID_BASE_BYTES ||
      EDID_BASE_BYTES - 1U > UINTPTR_MAX - (uintptr_t)edid) {
    return (DisplaySize){0};
  }
  for (size_t i = 0; i < sizeof k_header; ++i) {
    if (edid[i] != k_header[i]) {
      return (DisplaySize){0};
    }
  }
  uint32_t sum = 0;
  for (size_t i = 0; i < EDID_BASE_BYTES; ++i) {
    sum += edid[i];
  }
  // A zero dimension can encode an aspect ratio in EDID 1.4.
  if ((sum & 255U) != 0 || edid[EDID_VERSION] != 1 || edid[EDID_REVISION] > 4 ||
      edid[EDID_WIDTH_CM] == 0 || edid[EDID_HEIGHT_CM] == 0) {
    return (DisplaySize){0};
  }
  return (DisplaySize){(uint16_t)(edid[EDID_WIDTH_CM] * 10U),
                       (uint16_t)(edid[EDID_HEIGHT_CM] * 10U)};
}

BootStatus boot_framebuffer_aperture(const MemoryRange* ranges,
                                     size_t count,
                                     uint64_t physical,
                                     size_t bytes,
                                     BootFramebufferAperture* out_aperture) {
  if (ranges == NULL || count == 0 || bytes == 0 || out_aperture == NULL) {
    return BOOT_INVALID_ARGUMENT;
  }
  if (bytes > UINT64_MAX - physical || physical + bytes > UINT64_MAX - (PMM_PAGE_SIZE - 1U)) {
    return BOOT_INVALID_FRAMEBUFFER;
  }
  uint64_t first = physical - (physical % PMM_PAGE_SIZE);
  uint64_t data_end = physical + bytes;
  uint64_t page_end = ((data_end + PMM_PAGE_SIZE - 1U) / PMM_PAGE_SIZE) * PMM_PAGE_SIZE;
  uint64_t covered = physical;
  for (size_t i = 0; i < count; ++i) {
    const MemoryRange* range = &ranges[i];
    uint64_t end = range->base + range->length;
    if (end <= first) {
      continue;
    }
    if (range->base >= page_end) {
      break;
    }
    if (range->kind != MEMORY_FRAMEBUFFER || (covered < data_end && range->base > covered)) {
      return BOOT_INVALID_FRAMEBUFFER;
    }
    if (end > covered) {
      covered = end;
    }
  }
  if (covered < data_end) {
    return BOOT_INVALID_FRAMEBUFFER;
  }
  *out_aperture = (BootFramebufferAperture){first, page_end - first};
  return BOOT_OK;
}

BootStatus boot_validate_module(const struct limine_module_response* response,
                                const char* tag,
                                uint64_t hhdm,
                                BootModule* out_module) {
  enum {
    TAG_BYTES = 64,
    MODULE_LIMIT = 64
  };
  if (tag == NULL || out_module == NULL) {
    return BOOT_INVALID_ARGUMENT;
  }
  size_t length = 0;
  while (length < TAG_BYTES && tag[length] != '\0') {
    ++length;
  }
  if (length == 0 || length == TAG_BYTES) {
    return BOOT_INVALID_ARGUMENT;
  }
  if (response == NULL || response->module_count == 0) {
    return BOOT_MODULE_NOT_FOUND;
  }
  if (response->module_count > MODULE_LIMIT || response->modules == NULL) {
    return BOOT_INVALID_MODULE;
  }
  BootModule chosen = {0};
  for (size_t i = 0; i < response->module_count; ++i) {
    const struct limine_file* file = response->modules[i];
    if (file == NULL || file->string == NULL) {
      return BOOT_INVALID_MODULE;
    }
    if (!command_matches(file->string, tag, length + 1U)) {
      continue;
    }
    uintptr_t address = (uintptr_t)file->address;
    if (chosen.bytes != 0 || address <= hhdm || (address - hhdm) % PMM_PAGE_SIZE != 0 ||
        file->size == 0 || file->size - 1U > UINTPTR_MAX - address) {
      return BOOT_INVALID_MODULE;
    }
    chosen = (BootModule){address - hhdm, (size_t)file->size};
  }
  if (chosen.bytes == 0) {
    return BOOT_MODULE_NOT_FOUND;
  }
  *out_module = chosen;
  return BOOT_OK;
}

static bool command_matches(const char* command, const char* expected, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    if (command[i] != expected[i]) {
      return false;
    }
  }
  return true;
}

static DesktopOptions desktop_options(const char* command) {
  enum {
    COMMAND_LIMIT = 256
  };
  size_t length = 0;
  while (length < COMMAND_LIMIT && command[length] != '\0') {
    ++length;
  }
  DesktopOptions options = {0};
  if (length == COMMAND_LIMIT) {
    return options;
  }
  for (size_t start = 0; start < length;) {
    if (command_space(command[start])) {
      ++start;
      continue;
    }
    size_t end = start + 1;
    while (end < length && !command_space(command[end])) {
      ++end;
    }
    size_t bytes = end - start;
    static const char k_reduced[] = "reduced-motion";
    if (bytes == sizeof k_reduced - 1 && command_matches(command + start, k_reduced, bytes)) {
      options.reduced_motion = true;
    } else {
      uint16_t scale = scale_token(command + start, bytes);
      if (scale != DISPLAY_SCALE_AUTO) {
        options.scale = scale;
      }
    }
    start = end;
  }
  return options;
}

static uint16_t scale_token(const char* token, size_t bytes) {
  static const char k_prefix[] = "desktop-scale=";
  size_t prefix = sizeof k_prefix - 1;
  if (bytes != prefix + 3 || !command_matches(token, k_prefix, prefix)) {
    return DISPLAY_SCALE_AUTO;
  }
  uint16_t scale = 0;
  for (size_t i = prefix; i < bytes; ++i) {
    if (token[i] < '0' || token[i] > '9') {
      return DISPLAY_SCALE_AUTO;
    }
    scale = (uint16_t)((scale * 10U) + (unsigned int)(token[i] - '0'));
  }
  return display_scale_valid(scale) ? scale : DISPLAY_SCALE_AUTO;
}

static bool command_space(char byte) {
  return (byte == ' ' || byte == '\t') != 0;
}

static BootTestMode command_test_mode(const char* command) {
  if (command_matches(command, "smoke", sizeof "smoke")) {
    return BOOT_TEST_SMOKE;
  }
  if (command_matches(command, "smoke-bp", sizeof "smoke-bp")) {
    return BOOT_TEST_BREAKPOINT;
  }
  if (command_matches(command, "smoke-ud2", sizeof "smoke-ud2")) {
    return BOOT_TEST_INVALID_OPCODE;
  }
  if (command_matches(command, "smoke-pf", sizeof "smoke-pf")) {
    return BOOT_TEST_PAGE_FAULT;
  }
  if (command_matches(command, "smoke-df", sizeof "smoke-df")) {
    return BOOT_TEST_DOUBLE_FAULT;
  }
  if (command_matches(command, "smoke-ro", sizeof "smoke-ro")) {
    return BOOT_TEST_WRITE_PROTECT;
  }
  if (command_matches(command, "smoke-nx", sizeof "smoke-nx")) {
    return BOOT_TEST_EXECUTE_PROTECT;
  }
  if (command_matches(command, "smoke-unmap", sizeof "smoke-unmap")) {
    return BOOT_TEST_UNMAPPED;
  }
  if (command_matches(command, "smoke-guard-low", sizeof "smoke-guard-low")) {
    return BOOT_TEST_GUARD_LOW;
  }
  if (command_matches(command, "smoke-guard-high", sizeof "smoke-guard-high")) {
    return BOOT_TEST_GUARD_HIGH;
  }
  return BOOT_TEST_NONE;
}

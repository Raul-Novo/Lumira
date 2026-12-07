// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>

#include <limine.h>

#include "lumira/boot.h"

[[nodiscard]] BootStatus boot_validate_topology(const struct limine_mp_response* response,
                                                BootCpuTopology* out_topology);

// Private to the boot adapter and its tests. Borrowed readable response objects.
typedef struct BootResponses {
  const struct limine_bootloader_info_response* loader;
  const struct limine_firmware_type_response* firmware;
  const struct limine_memmap_response* memory;
  const struct limine_hhdm_response* hhdm;
  const struct limine_framebuffer_response* framebuffer;
  const struct limine_executable_address_response* executable;
  const struct limine_executable_cmdline_response* command;
  const struct limine_rsdp_response* rsdp;
  const struct limine_date_at_boot_response* date;
} BootResponses;

[[nodiscard]] BootStatus boot_validate(const BootResponses* responses, BootInfo* out_info);
[[nodiscard]] BootStatus boot_validate_module(const struct limine_module_response* response,
                                              const char* tag,
                                              uint64_t hhdm,
                                              BootModule* out_module);
[[nodiscard]] BootStatus boot_normalize_memory(const struct limine_memmap_response* memory,
                                               MemoryRange* out_ranges,
                                               size_t capacity,
                                               size_t* out_count);

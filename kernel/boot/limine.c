// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <limine.h>

#include "boot_internal.h"
#include "lumira/boot.h"
#include "lumira/memory_map.h"

static bool s_retired;

// MSVC/clang-cl COFF subsections are sorted lexically, merged to .lmreq.
// RW because the loader updates the base revision and response pointers.
#pragma section(".lmreq$a", read, write)
#pragma section(".lmreq$m", read, write)
#pragma section(".lmreq$z", read, write)

__declspec(allocate(".lmreq$a")) static volatile uint64_t s_start[4] = LIMINE_REQUESTS_START_MARKER;
__declspec(allocate(".lmreq$z")) static volatile uint64_t s_end[2] = LIMINE_REQUESTS_END_MARKER;
__declspec(allocate(".lmreq$m")) static volatile uint64_t s_revision[3] = LIMINE_BASE_REVISION(6);
__declspec(allocate(".lmreq$m")) static volatile struct limine_bootloader_info_request s_loader = {
    .id = LIMINE_BOOTLOADER_INFO_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_firmware_type_request s_firmware = {
    .id = LIMINE_FIRMWARE_TYPE_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_memmap_request s_memory = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_hhdm_request s_hhdm = {
    .id = LIMINE_HHDM_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_framebuffer_request s_framebuffer = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
};
__declspec(allocate(
    ".lmreq$m")) static volatile struct limine_executable_address_request s_executable = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
};
__declspec(allocate(
    ".lmreq$m")) static volatile struct limine_executable_cmdline_request s_command = {
    .id = LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_date_at_boot_request s_date = {
    .id = LIMINE_DATE_AT_BOOT_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_rsdp_request s_rsdp = {
    .id = LIMINE_RSDP_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_mp_request s_mp = {
    .id = LIMINE_MP_REQUEST_ID,
};
__declspec(allocate(".lmreq$m")) static volatile struct limine_module_request s_modules = {
    .id = LIMINE_MODULE_REQUEST_ID,
};
static bool s_processors_released;

static_assert(sizeof(void*) == 8, "64-bit target required");
static_assert(sizeof(struct limine_memmap_entry) == 24, "Limine memory entry layout");
static_assert(offsetof(struct limine_memmap_request, response) == 40, "Limine response offset");
static_assert(offsetof(struct limine_framebuffer, bpp) == 32, "Limine framebuffer layout");
static_assert(_Alignof(struct limine_memmap_request) == 8, "Limine request alignment");
static_assert(offsetof(struct limine_mp_info, extra_argument) == 24, "AP shim argument offset");
static_assert(offsetof(struct limine_mp_info, goto_address) == 16, "AP entry pointer alignment");

// The loader calls this entry via System V. C only passes its address to MASM.
[[noreturn]] void x64_limine_ap_entry(struct limine_mp_info* cpu);
void x64_limine_publish(struct limine_mp_info* cpu, limine_goto_address entry, uintptr_t argument);

static bool revision_is_supported(void);

BootStatus boot_query(BootInfo* out_info) {
  if (s_retired) {
    return BOOT_RETIRED;
  }
  if (out_info == NULL) {
    return BOOT_INVALID_ARGUMENT;
  }
  if (!revision_is_supported()) {
    return BOOT_UNSUPPORTED_REVISION;
  }
  BootResponses responses = {
      .loader = s_loader.response,
      .firmware = s_firmware.response,
      .memory = s_memory.response,
      .hhdm = s_hhdm.response,
      .framebuffer = s_framebuffer.response,
      .executable = s_executable.response,
      .command = s_command.response,
      .rsdp = s_rsdp.response,
      .date = s_date.response,
  };
  return boot_validate(&responses, out_info);
}

BootStatus boot_copy_memory_map(MemoryRange* out_ranges, size_t capacity, size_t* out_count) {
  if (s_retired) {
    return BOOT_RETIRED;
  }
  if (!revision_is_supported()) {
    return BOOT_UNSUPPORTED_REVISION;
  }
  return boot_normalize_memory(s_memory.response, out_ranges, capacity, out_count);
}

BootStatus boot_find_module(const char* tag, uint64_t hhdm, BootModule* out_module) {
  if (s_retired) {
    return BOOT_RETIRED;
  }
  if (!revision_is_supported()) {
    return BOOT_UNSUPPORTED_REVISION;
  }
  return boot_validate_module(s_modules.response, tag, hhdm, out_module);
}

BootStatus boot_copy_cpu_topology(BootCpuTopology* out_topology) {
  if (s_retired) {
    return BOOT_RETIRED;
  }
  if (s_processors_released) {
    return BOOT_PROCESSORS_RELEASED;
  }
  if (!revision_is_supported()) {
    return BOOT_UNSUPPORTED_REVISION;
  }
  return boot_validate_topology(s_mp.response, out_topology);
}

BootStatus boot_release_aps(const uintptr_t* arguments, size_t count) {
  BootCpuTopology topology;
  BootStatus status = boot_copy_cpu_topology(&topology);
  if (status != BOOT_OK) {
    return status;
  }
  if (arguments == NULL || count != topology.count) {
    return BOOT_INVALID_ARGUMENT;
  }
  for (size_t i = 0; i < count; ++i) {
    if ((i == topology.bsp_index) != (arguments[i] == 0)) {
      return BOOT_INVALID_ARGUMENT;
    }
  }
  struct limine_mp_info** cpus = s_mp.response->cpus;
  s_processors_released = true;
  for (size_t i = 0; i < count; ++i) {
    if (i != topology.bsp_index) {
      x64_limine_publish(cpus[i], x64_limine_ap_entry, arguments[i]);
    }
  }
  return BOOT_OK;
}

void boot_retire(void) {
  s_retired = true;
}

static bool revision_is_supported(void) {
  // Reads also retain delimiters under section/data optimization.
  return (s_start[0] == UINT64_C(0xf6b8f4b39de7d1ae) && s_end[0] == UINT64_C(0xadc0e0531bb10d03) &&
          LIMINE_BASE_REVISION_SUPPORTED(s_revision)) != 0;
}

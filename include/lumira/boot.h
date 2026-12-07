// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/display.h"
#include "lumira/framebuffer.h"
#include "lumira/memory_map.h"

enum {
  BOOT_MAX_MEMORY_RANGES = 4096,
  BOOT_MAX_CPUS = 32,
};

typedef enum BootTestMode {
  BOOT_TEST_NONE,
  BOOT_TEST_SMOKE,
  BOOT_TEST_INVALID_OPCODE,
  BOOT_TEST_PAGE_FAULT,
  BOOT_TEST_DOUBLE_FAULT,
  BOOT_TEST_WRITE_PROTECT,
  BOOT_TEST_EXECUTE_PROTECT,
  BOOT_TEST_UNMAPPED,
  BOOT_TEST_GUARD_LOW,
  BOOT_TEST_GUARD_HIGH,
  BOOT_TEST_BREAKPOINT,
} BootTestMode;

typedef struct BootFramebuffer {
  uint64_t physical;
  FrameLayout layout;
  DisplaySize monitor;
} BootFramebuffer;

// Internal C ABI v7, rebuild all consumers on layout changes.
// Snapshot owns its values. No Limine types or bootloader pointers escape.
typedef struct BootInfo {
  uint64_t memory_entries;
  uint64_t usable_bytes;
  uint64_t hhdm_offset;
  uint64_t kernel_physical;
  uint64_t kernel_virtual;
  uint64_t rsdp_physical;
  uint64_t utc_seconds;
  bool utc_available;
  BootFramebuffer framebuffer;
  BootTestMode test_mode;
  bool reduced_motion;
  uint16_t desktop_scale;
} BootInfo;

typedef enum BootStatus {
  BOOT_OK,
  BOOT_INVALID_ARGUMENT,
  BOOT_UNSUPPORTED_REVISION,
  BOOT_MISSING_RESPONSE,
  BOOT_INVALID_MEMORY_MAP,
  BOOT_INVALID_FRAMEBUFFER,
  BOOT_INVALID_ENVIRONMENT,
  BOOT_BUFFER_TOO_SMALL,
  BOOT_RETIRED,
  BOOT_PROCESSORS_RELEASED,
  BOOT_MODULE_NOT_FOUND,
  BOOT_INVALID_MODULE,
} BootStatus;

typedef struct BootFramebufferAperture {
  uint64_t base;
  uint64_t bytes;
} BootFramebufferAperture;

typedef struct BootModule {
  uint64_t physical;
  size_t bytes;
} BootModule;

typedef struct BootCpuTopology {
  size_t count;
  size_t bsp_index;
  uint32_t lapic_ids[BOOT_MAX_CPUS];
} BootCpuTopology;

// BSP only, before boot_retire(). Output unchanged on failure.
// Limine is trusted to supply accessible pointers; semantic fields are checked.
[[nodiscard]] BootStatus boot_query(BootInfo* out_info);

// Copies the validated map into caller-owned value records; no borrowed pointers.
// BSP only, before boot_retire(). All outputs unchanged on failure.
[[nodiscard]] BootStatus
boot_copy_memory_map(MemoryRange* out_ranges, size_t capacity, size_t* out_count);

// Accepts the sorted, disjoint map returned by boot_copy_memory_map. The
// exact byte span must be FRAMEBUFFER. Only gaps in the edge page padding
// are allowed. No other memory type may share a page. Output stays unchanged
// on failure.
[[nodiscard]] BootStatus boot_framebuffer_aperture(const MemoryRange* ranges,
                                                   size_t count,
                                                   uint64_t physical,
                                                   size_t bytes,
                                                   BootFramebufferAperture* out_aperture);

// Locate a unique module by its configuration string before boot_retire().
// Snapshot is independent of the loader. The caller still verifies page ownership.
[[nodiscard]] BootStatus boot_find_module(const char* tag, uint64_t hhdm, BootModule* out_module);

// Copy boot CPU order and xAPIC IDs before AP publication and boot_retire().
// Output is unchanged on failure. The BSP index need not be zero.
[[nodiscard]] BootStatus boot_copy_cpu_topology(BootCpuTopology* out_topology);

// Once on the BSP, before boot_retire(). Array follows topology order. The
// BSP argument is zero; AP arguments address initialized kernel-owned records.
// Errors leave all APs parked. Successful publication cannot be rolled back.
[[nodiscard]] BootStatus boot_release_aps(const uintptr_t* arguments, size_t count);

// Permanently stops reading borrowed responses before their mappings are removed.
// Later queries return BOOT_RETIRED without accessing the bootloader's memory.
void boot_retire(void);

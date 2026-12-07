// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/paging.h"
#include "address_windows.h"
#include "clock_service_startup.h"
#include "input_startup.h"
#include "lumira/acpi.h"
#include "lumira/boot.h"
#include "lumira/cpu.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/kernel_image.h"
#include "lumira/local_apic.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "native_probe.h"
#include "smp_startup.h"
#include "smp_tlb.h"
#include "startup.h"
#include "user_startup.h"

static Vmm* s_virtual;
static Pmm* s_allocator;
static uint64_t s_direct_map;
static const uint64_t k_test_address = KERNEL_WINDOW_MEMORY_TEST;
static const uint64_t k_apic_window = KERNEL_WINDOW_LOCAL_APIC;

static bool map_direct(const MemoryRange* ranges, size_t count, uint64_t hhdm);
static bool
map_image(const BootInfo* info, const MemoryRange* ranges, size_t count, uint64_t* out_size);
static bool map_boot_memory(const BootInfo* info,
                            const MemoryRange* ranges,
                            size_t count,
                            NativeProbeFile* probe);
static bool test_mappings(void);
static bool check_kernel_mappings(const BootInfo* info);
static bool initialize_devices(const AcpiHpet* hpet, const MemoryRange* ranges, size_t count);

bool kernel_virtual_initialize(const BootInfo* info,
                               Pmm* physical,
                               const MemoryRange* ranges,
                               size_t count) {
  unsigned int bits = x64_paging_capabilities();
  if (bits == 0 || s_virtual != NULL) {
    return false;
  }
  PlatformBootInfo platform;
  if (!kernel_platform_discover(info, ranges, count, &platform)) {
    return false;
  }
  uint64_t old_root = x64_paging_root();
  s_allocator = physical;
  s_direct_map = info->hhdm_offset;
  if (vmm_create(physical, s_direct_map, bits, &s_virtual) != VMM_OK) {
    return false;
  }
  NativeProbeFile native_file;
  if (!map_boot_memory(info, ranges, count, &native_file)) {
    return false;
  }
  VmmMapping probe;
  if (vmm_query(s_virtual, k_test_address, &probe) != VMM_NOT_MAPPED ||
      vmm_query(s_virtual, 0, &probe) != VMM_NOT_MAPPED) {
    return false;
  }
  VmArena* arena;
  if (!kernel_arena_prepare(physical, s_virtual, s_direct_map, &arena)) {
    static const char k_arena_failure[] = "ARENA:FAIL\r\n";
    diag_write(k_arena_failure, sizeof k_arena_failure - 1);
    return false;
  }
  uint64_t apic_physical = hal_local_apic_physical();
  if (!kernel_map_device(s_virtual, k_apic_window, apic_physical, ranges, count) ||
      !kernel_smp_launch(arena, s_virtual, (uintptr_t)k_apic_window, apic_physical)) {
    static const char k_smp_failure[] = "SMP:LAUNCH:FAIL\r\n";
    diag_write(k_smp_failure, sizeof k_smp_failure - 1);
    return false;
  }
  boot_retire();
  if (vmm_activate(s_virtual) != VMM_OK || boot_query(NULL) != BOOT_RETIRED) {
    return false;
  }
  VmmStats stats;
  if (vmm_get_stats(s_virtual, &stats) != VMM_OK || stats.root_physical == old_root ||
      !stats.active || pmm_check(physical) != PMM_OK || !check_kernel_mappings(info)) {
    return false;
  }
  static const char k_root[] = "VMM:CR3=";
  static const char k_tables[] = "VMM:TABLES=";
  static const char k_ready[] = "VMM:READY\r\n";
  diag_value(k_root, sizeof k_root - 1, stats.root_physical);
  diag_value(k_tables, sizeof k_tables - 1, stats.table_pages);
  if (!kernel_arena_initialize(info, physical, s_virtual)) {
    static const char k_arena_failure[] = "ARENA:FAIL\r\n";
    diag_write(k_arena_failure, sizeof k_arena_failure - 1);
    return false;
  }
  if (!initialize_devices(&platform.hpet, ranges, count)) {
    return false;
  }
  kernel_input_prepare(s_virtual, &platform, ranges, count);
  if (!kernel_smp_wait(s_virtual)) {
    static const char k_wait_failure[] = "SMP:WAIT:FAIL\r\n";
    diag_write(k_wait_failure, sizeof k_wait_failure - 1);
    return false;
  }
  if (!kernel_timer_calibrate_secondaries()) {
    static const char k_ap_timer_failure[] = "TIMER:AP:FAIL:INIT\r\n";
    diag_write(k_ap_timer_failure, sizeof k_ap_timer_failure - 1);
    return false;
  }
  if (info->test_mode != BOOT_TEST_NONE) {
    if (!test_mappings()) {
      return false;
    }
    static const char k_test[] = "VMM:SELFTEST:OK\r\n";
    diag_write(k_test, sizeof k_test - 1);
  }
  if (info->test_mode == BOOT_TEST_SMOKE &&
      (!kernel_user_probe(s_virtual, arena, physical, s_direct_map) ||
       !kernel_native_probe_run(s_virtual, arena, physical, s_direct_map, &native_file))) {
    return false;
  }
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

static bool initialize_devices(const AcpiHpet* hpet, const MemoryRange* ranges, size_t count) {
  if (!kernel_timer_initialize()) {
    static const char k_timer_failure[] = "TIMER:XAPIC:FAIL\r\n";
    diag_write(k_timer_failure, sizeof k_timer_failure - 1);
    return false;
  }
  if (!kernel_clock_initialize(s_virtual, hpet, ranges, count) || !kernel_timer_calibrate()) {
    static const char k_clock_failure[] = "CLOCK:FAIL\r\n";
    diag_write(k_clock_failure, sizeof k_clock_failure - 1);
    return false;
  }
  return true;
}

static bool check_kernel_mappings(const BootInfo* info) {
  VmmMapping mapping;
  if (vmm_query(s_virtual, (uintptr_t)kernel_virtual_initialize, &mapping) != VMM_OK ||
      mapping.access != VMM_READ_EXECUTE ||
      vmm_query(s_virtual, (uintptr_t)&s_virtual, &mapping) != VMM_OK ||
      mapping.access != VMM_READ_WRITE ||
      vmm_query(s_virtual, (uintptr_t)&k_test_address, &mapping) != VMM_OK ||
      mapping.access != VMM_READ_ONLY ||
      vmm_query(s_virtual, info->kernel_virtual, &mapping) != VMM_OK ||
      mapping.access != VMM_READ_ONLY ||
      vmm_query(s_virtual, s_direct_map + info->kernel_physical, &mapping) != VMM_NOT_MAPPED ||
      vmm_query(s_virtual, s_direct_map + info->framebuffer.physical, &mapping) != VMM_NOT_MAPPED) {
    return false;
  }
  static const char k_permissions[] = "VMM:PERMISSIONS:OK\r\n";
  diag_write(k_permissions, sizeof k_permissions - 1);
  return true;
}

void kernel_memory_test_fault(BootTestMode mode) {
  uint64_t physical;
  if (s_virtual == NULL || pmm_allocate(s_allocator, &physical) != PMM_OK) {
    hal_halt();
  }
  volatile uint64_t* page = (volatile uint64_t*)(uintptr_t)(s_direct_map + physical);
  for (size_t i = 0; i < PMM_PAGE_SIZE / sizeof *page; ++i) {
    page[i] = 0;
  }
  // UD2 at offset zero would distinguish accidental execution from an NX #PF.
  page[0] = 0x0b0f;
  if (vmm_map(s_virtual, k_test_address, physical, VMM_READ_WRITE) != VMM_OK) {
    hal_halt();
  }
  // Populate TLB before removing write permission or the entire mapping.
  volatile uint64_t* alias = (volatile uint64_t*)(uintptr_t)k_test_address;
  *alias = page[0];
  if (mode == BOOT_TEST_WRITE_PROTECT) {
    if (vmm_protect(s_virtual, k_test_address, VMM_READ_ONLY) == VMM_OK) {
      cpu_run_fault_test(CPU_FAULT_WRITE_PROTECT, k_test_address);
    }
  } else if (mode == BOOT_TEST_EXECUTE_PROTECT) {
    cpu_run_fault_test(CPU_FAULT_EXECUTE_PROTECT, k_test_address);
  } else if (mode == BOOT_TEST_UNMAPPED && vmm_unmap(s_virtual, k_test_address) == VMM_OK) {
    cpu_run_fault_test(CPU_FAULT_UNMAPPED, k_test_address);
  }
  hal_halt();
}

static bool map_direct(const MemoryRange* ranges, size_t count, uint64_t hhdm) {
  // Only owned usable RAM needs a direct mapping. Other regions remain reserved;
  // boot services are retired before CR3 changes, and MMIO is not mapped as RAM.
  for (size_t i = 0; i < count; ++i) {
    if (ranges[i].kind != MEMORY_USABLE) {
      continue;
    }
    for (uint64_t offset = 0; offset < ranges[i].length; offset += PMM_PAGE_SIZE) {
      uint64_t physical = ranges[i].base + offset;
      if (vmm_map(s_virtual, hhdm + physical, physical, VMM_READ_WRITE) != VMM_OK) {
        return false;
      }
    }
  }
  return true;
}

static bool
map_image(const BootInfo* info, const MemoryRange* ranges, size_t count, uint64_t* out_size) {
  // Use HHDM for resident headers: their higher-half image alias need not exist yet.
  uint64_t available = 0;
  for (size_t i = 0; i < count; ++i) {
    if (ranges[i].kind == MEMORY_KERNEL_MODULES && info->kernel_physical >= ranges[i].base &&
        info->kernel_physical - ranges[i].base < ranges[i].length) {
      available = ranges[i].length - (info->kernel_physical - ranges[i].base);
      break;
    }
  }
  if (available < KERNEL_IMAGE_HEADER_BYTES || info->kernel_physical > UINT64_MAX - s_direct_map ||
      available - 1 > UINT64_MAX - s_direct_map - info->kernel_physical) {
    return false;
  }
  const unsigned char* headers =
      (const unsigned char*)(uintptr_t)(s_direct_map + info->kernel_physical);
  KernelImage image;
  if (!kernel_image_layout(headers, KERNEL_IMAGE_HEADER_BYTES, &image) || image.size > available ||
      image.base != info->kernel_virtual || info->kernel_physical % PMM_PAGE_SIZE != 0) {
    return false;
  }
  for (size_t i = 0; i < image.region_count; ++i) {
    const KernelImageRegion* region = &image.regions[i];
    for (uint64_t offset = 0; offset < region->size; offset += PMM_PAGE_SIZE) {
      if (vmm_map(s_virtual,
                  image.base + region->offset + offset,
                  info->kernel_physical + region->offset + offset,
                  region->access) != VMM_OK) {
        return false;
      }
    }
  }
  *out_size = image.size;
  return true;
}

static bool map_boot_memory(const BootInfo* info,
                            const MemoryRange* ranges,
                            size_t count,
                            NativeProbeFile* probe) {
  uint64_t image_size;
  if (!map_direct(ranges, count, s_direct_map) || !map_image(info, ranges, count, &image_size) ||
      !kernel_wallpaper_prepare(info, s_virtual, ranges, count, image_size)) {
    // Boot is terminal on failure; no partially built root is activated.
    return false;
  }
  if (info->test_mode == BOOT_TEST_SMOKE &&
      !kernel_native_probe_prepare(info, s_virtual, ranges, count, image_size, probe)) {
    return false;
  }
  if (info->test_mode == BOOT_TEST_NONE &&
      !kernel_clock_service_prepare(info, s_virtual, ranges, count, image_size)) {
    return false;
  }
  if (!kernel_framebuffer_prepare(info, s_virtual, ranges, count)) {
    static const char k_display_failure[] = "FRAMEBUFFER:FAIL:MAP\r\n";
    diag_write(k_display_failure, sizeof k_display_failure - 1);
    return false;
  }
  return true;
}

static bool test_mappings(void) {
  uint64_t first;
  uint64_t second;
  PmmStats before;
  if (pmm_get_stats(s_allocator, &before) != PMM_OK ||
      pmm_allocate(s_allocator, &first) != PMM_OK || pmm_allocate(s_allocator, &second) != PMM_OK) {
    return false;
  }
  volatile uint64_t* first_page = (volatile uint64_t*)(uintptr_t)(s_direct_map + first);
  volatile uint64_t* second_page = (volatile uint64_t*)(uintptr_t)(s_direct_map + second);
  *first_page = UINT64_C(0x123456789abcdef0);
  *second_page = UINT64_C(0xfedcba9876543210);
  volatile uint64_t* alias = (volatile uint64_t*)(uintptr_t)k_test_address;
  // Keep the leaf table resident across the remap, so obtaining the old
  // data page again does not depend on the order in which tables are freed.
  uint64_t neighbor = k_test_address + PMM_PAGE_SIZE;
  if (vmm_map(s_virtual, neighbor, second, VMM_READ_ONLY) != VMM_OK ||
      vmm_map(s_virtual, k_test_address, first, VMM_READ_WRITE) != VMM_OK ||
      *alias != *first_page) {
    return false;
  }
  *alias = 123;
  const uint64_t starting_receipts = smp_tlb_receipts();
  uint64_t reused;
  if (*first_page != 123 || !smp_tlb_verify_read(k_test_address, 123) ||
      vmm_unmap(s_virtual, k_test_address) != VMM_OK || pmm_free(s_allocator, first) != PMM_OK ||
      pmm_allocate(s_allocator, &reused) != PMM_OK || reused != first) {
    return false;
  }
  *first_page = 789;  // An AP using the retired translation would read this value.
  if (vmm_map(s_virtual, k_test_address, second, VMM_READ_WRITE) != VMM_OK ||
      *alias != *second_page || !smp_tlb_verify_read(k_test_address, *second_page)) {
    return false;
  }
  VmmMapping mapping;
  if (vmm_protect(s_virtual, k_test_address, VMM_READ_ONLY) != VMM_OK ||
      vmm_query(s_virtual, k_test_address + 7, &mapping) != VMM_OK ||
      mapping.physical != second + 7 || mapping.access != VMM_READ_ONLY ||
      vmm_protect(s_virtual, k_test_address, VMM_READ_WRITE) != VMM_OK) {
    return false;
  }
  *alias = 456;
  if (*second_page != 456 || vmm_unmap(s_virtual, k_test_address) != VMM_OK ||
      vmm_unmap(s_virtual, neighbor) != VMM_OK || pmm_free(s_allocator, reused) != PMM_OK ||
      pmm_free(s_allocator, second) != PMM_OK) {
    return false;
  }
  PmmStats after;
  if (vmm_query(s_virtual, k_test_address, &mapping) != VMM_NOT_MAPPED ||
      pmm_get_stats(s_allocator, &after) != PMM_OK || after.free_pages != before.free_pages ||
      pmm_check(s_allocator) != PMM_OK) {
    return false;
  }
  static const char k_receipts[] = "VMM:TLB:ACKS=";
  static const char k_ready[] = "VMM:TLB:OK\r\n";
  diag_value(k_receipts, sizeof k_receipts - 1, smp_tlb_receipts() - starting_receipts);
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

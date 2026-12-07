// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <limine.h>

#include "../kernel/boot/boot_internal.h"
#include "lumira/boot.h"
#include "lumira/civil_time.h"
#include "lumira/memory_map.h"

static int s_failures;

static void expect(BootStatus actual, BootStatus expected, const char* name);
static void test_memory_normalization(void);
static void test_framebuffer_handoff(const BootResponses* responses, const BootInfo* snapshot);
static void test_boot_commands(const BootResponses* responses,
                               struct limine_executable_cmdline_response* command);
static void test_memory_commands(const BootResponses* responses);
static void test_rsdp_handoff(const BootResponses* responses);
static void test_date_handoff(const BootResponses* responses);
static void test_edid(const BootResponses* responses, struct limine_framebuffer* frame);
static void test_mp_handoff(void);
static void test_module_handoff(void);
static void test_framebuffer_aperture(void);
static void unexpected_ap_entry(struct limine_mp_info* cpu);

int main(void) {
  test_memory_normalization();
  test_mp_handoff();
  test_module_handoff();
  test_framebuffer_aperture();
  struct limine_memmap_entry entry = {.base = 0x1000, .length = 0x10000, .type = 0};
  struct limine_memmap_entry* entries[] = {&entry, &entry};
  struct limine_memmap_response memory = {.entry_count = 1, .entries = entries};
  struct limine_bootloader_info_response loader = {.name = "fixture", .version = "1"};
  struct limine_firmware_type_response firmware = {.firmware_type = 2};
  struct limine_hhdm_response hhdm = {.offset = UINT64_C(0xffff800000000000)};
  struct limine_framebuffer fb = {.address = (void*)(uintptr_t)(hhdm.offset + 0xe0000000U),
                                  .width = 1024,
                                  .height = 768,
                                  .pitch = 4096,
                                  .bpp = 32,
                                  .memory_model = 1,
                                  .red_mask_size = 8,
                                  .red_mask_shift = 16,
                                  .green_mask_size = 8,
                                  .green_mask_shift = 8,
                                  .blue_mask_size = 8,
                                  .blue_mask_shift = 0};
  struct limine_framebuffer* buffers[] = {&fb};
  struct limine_framebuffer_response graphics = {.framebuffer_count = 1, .framebuffers = buffers};
  struct limine_executable_address_response executable = {.physical_base = 0x100000,
                                                          .virtual_base =
                                                              UINT64_C(0xffffffff80000000)};
  struct limine_executable_cmdline_response command = {.cmdline = "smoke"};
  // Synthetic HHDM value. The boot adapter copies the physical address only.
  struct limine_rsdp_response rsdp = {.address = (void*)(uintptr_t)(hhdm.offset + 0x5000U)};
  BootResponses responses =
      {&loader, &firmware, &memory, &hhdm, &graphics, &executable, &command, &rsdp, NULL};
  BootInfo info = {0};
  expect(boot_validate(&responses, &info), BOOT_OK, "valid handoff");
  if (info.test_mode != BOOT_TEST_SMOKE || info.reduced_motion || info.usable_bytes != 0x10000 ||
      info.framebuffer.layout.width != 1024 || info.framebuffer.physical != 0xe0000000U ||
      info.framebuffer.layout.red.shift != 16 || info.rsdp_physical != 0x5000U) {
    ++s_failures;
  }
  expect(boot_validate(NULL, &info), BOOT_INVALID_ARGUMENT, "null input");
  expect(boot_validate(&responses, NULL), BOOT_INVALID_ARGUMENT, "null output");
  responses.loader = NULL;
  expect(boot_validate(&responses, &info), BOOT_MISSING_RESPONSE, "missing loader");
  responses.loader = &loader;
  firmware.firmware_type = 0;
  expect(boot_validate(&responses, &info), BOOT_INVALID_ENVIRONMENT, "wrong firmware");
  firmware.firmware_type = 2;
  memory.entry_count = 0;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "empty map");
  memory.entry_count = 4097;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "excessive count");
  memory.entry_count = 2;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "overlap");
  memory.entry_count = 1;
  entry.base = UINT64_MAX - 1;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "range overflow");
  entry.base = 1;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "unaligned usable");
  entry.base = 0x1000;
  entry.type = LIMINE_MEMMAP_RESERVED;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "no usable memory");
  entry.type = LIMINE_MEMMAP_USABLE;
  entries[0] = NULL;
  expect(boot_validate(&responses, &info), BOOT_INVALID_MEMORY_MAP, "null entry");
  entries[0] = &entry;
  test_framebuffer_handoff(&responses, &info);
  test_edid(&responses, &fb);
  if (info.usable_bytes != 0x10000 || info.test_mode != BOOT_TEST_SMOKE) {
    ++s_failures;  // All failed calls must leave the previous output intact.
  }
  test_boot_commands(&responses, &command);
  test_memory_commands(&responses);
  test_rsdp_handoff(&responses);
  test_date_handoff(&responses);
  printf("boot validation: %s\n", s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void test_boot_commands(const BootResponses* responses,
                               struct limine_executable_cmdline_response* command) {
  BootInfo info = {0};
  command->cmdline = "smoke-extra";
  expect(boot_validate(responses, &info), BOOT_OK, "exact command match");
  if (info.test_mode != BOOT_TEST_NONE) {
    ++s_failures;
  }
  command->cmdline = "reduced-motion";
  expect(boot_validate(responses, &info), BOOT_OK, "reduced motion");
  if (!info.reduced_motion || info.test_mode != BOOT_TEST_NONE) {
    ++s_failures;
  }
  command->cmdline = "desktop-scale=125  reduced-motion\tdesktop-scale=175";
  expect(boot_validate(responses, &info), BOOT_OK, "combined desktop preferences");
  if (info.desktop_scale != 175 || !info.reduced_motion || info.test_mode != BOOT_TEST_NONE) {
    ++s_failures;
  }
  command->cmdline = "not-reduced-motion desktop-scale=140 desktop-scale=150extra";
  expect(boot_validate(responses, &info), BOOT_OK, "invalid desktop tokens");
  if (info.desktop_scale != 0 || info.reduced_motion) {
    ++s_failures;
  }
  command->cmdline = "";
  expect(boot_validate(responses, &info), BOOT_OK, "empty command");
  if (info.reduced_motion) {
    ++s_failures;
  }
  command->cmdline = "smoke-bp";
  expect(boot_validate(responses, &info), BOOT_OK, "unhandled breakpoint command");
  if (info.test_mode != BOOT_TEST_BREAKPOINT) {
    ++s_failures;
  }
  command->cmdline = "smoke-ud2";
  expect(boot_validate(responses, &info), BOOT_OK, "invalid opcode command");
  if (info.test_mode != BOOT_TEST_INVALID_OPCODE) {
    ++s_failures;
  }
  command->cmdline = "smoke-pf";
  expect(boot_validate(responses, &info), BOOT_OK, "page fault command");
  if (info.test_mode != BOOT_TEST_PAGE_FAULT) {
    ++s_failures;
  }
  command->cmdline = "smoke-df";
  expect(boot_validate(responses, &info), BOOT_OK, "double fault command");
  if (info.test_mode != BOOT_TEST_DOUBLE_FAULT) {
    ++s_failures;
  }
}

static void test_framebuffer_aperture(void) {
  const MemoryRange valid[] = {
      {0x1001, 0x500, MEMORY_FRAMEBUFFER},
      {0x1501, 0xfff, MEMORY_FRAMEBUFFER},
      {0x3000, 0x1000, MEMORY_USABLE},
  };
  BootFramebufferAperture aperture = {0};
  expect(boot_framebuffer_aperture(valid, 3, 0x1001, 0x14ff, &aperture),
         BOOT_OK,
         "framebuffer bytes cover partial first and last pages");
  if (aperture.base != 0x1000 || aperture.bytes != 0x2000) {
    ++s_failures;
  }
  const MemoryRange conflict[] = {
      {0x1001, 0x14ff, MEMORY_FRAMEBUFFER},
      {0x2500, 0x100, MEMORY_ACPI_NVS},
  };
  expect(boot_framebuffer_aperture(conflict, 2, 0x1001, 0x14ff, &aperture),
         BOOT_INVALID_FRAMEBUFFER,
         "WC page cannot overlap other data in its padding");
  expect(boot_framebuffer_aperture(valid, 1, 0x1001, 0x14ff, &aperture),
         BOOT_INVALID_FRAMEBUFFER,
         "gap inside the pixel span");
  if (aperture.base != 0x1000 || aperture.bytes != 0x2000) {
    ++s_failures;
  }
}

static void test_module_handoff(void) {
  uint64_t hhdm = UINT64_C(0xffff800000000000);
  struct limine_file file = {.address = (void*)(uintptr_t)(hhdm + 0x8000U),
                             .size = 112,
                             .string = "wallpaper"};
  struct limine_file other = {.string = "wallpaper-extra"};
  struct limine_file* files[] = {&other, &file, &file};
  struct limine_module_response response = {.module_count = 2, .modules = files};
  BootModule module = {0};
  expect(boot_validate_module(NULL, "wallpaper", hhdm, &module),
         BOOT_MODULE_NOT_FOUND,
         "optional missing module");
  expect(boot_validate_module(&response, "wallpaper", hhdm, &module), BOOT_OK, "exact tag");
  if (module.physical != 0x8000U || module.bytes != 112) {
    ++s_failures;
  }
  response.module_count = 3;
  expect(boot_validate_module(&response, "wallpaper", hhdm, &module),
         BOOT_INVALID_MODULE,
         "ambiguous tag");
  response.module_count = 2;
  file.address = (void*)(uintptr_t)(hhdm + 0x8001U);
  expect(boot_validate_module(&response, "wallpaper", hhdm, &module),
         BOOT_INVALID_MODULE,
         "unaligned module");
  file.address = (void*)(uintptr_t)(UINTPTR_MAX - 0xfffU);
  file.size = 4097;
  expect(boot_validate_module(&response, "wallpaper", hhdm, &module),
         BOOT_INVALID_MODULE,
         "wrapped module");
  if (module.physical != 0x8000U || module.bytes != 112) {
    ++s_failures;
  }
}

static void expect(BootStatus actual, BootStatus expected, const char* name) {
  if (actual != expected) {
    fprintf_s(stderr, "%s: expected %d, received %d\n", name, (int)expected, (int)actual);
    ++s_failures;
  }
}

static void test_framebuffer_handoff(const BootResponses* responses, const BootInfo* snapshot) {
  BootResponses copy = *responses;
  BootInfo output = *snapshot;
  struct limine_framebuffer fb = *responses->framebuffer->framebuffers[0];
  struct limine_framebuffer* buffers[] = {&fb};
  struct limine_framebuffer_response graphics = {.framebuffer_count = 1, .framebuffers = buffers};
  copy.framebuffer = &graphics;

  fb.pitch = 1;
  expect(boot_validate(&copy, &output), BOOT_INVALID_FRAMEBUFFER, "short pitch");
  fb.pitch = 4096;
  fb.height = UINT64_MAX;
  expect(boot_validate(&copy, &output), BOOT_INVALID_FRAMEBUFFER, "framebuffer overflow");
  fb.height = 768;
  fb.red_mask_shift = 8;
  expect(boot_validate(&copy, &output), BOOT_INVALID_FRAMEBUFFER, "overlapping RGB masks");
  fb.red_mask_shift = 16;
  fb.address = (void*)(uintptr_t)0xe0000000U;
  expect(boot_validate(&copy, &output), BOOT_INVALID_FRAMEBUFFER, "framebuffer outside HHDM");
  fb.address = (void*)(uintptr_t)(UINTPTR_MAX - 1);
  expect(boot_validate(&copy, &output), BOOT_INVALID_FRAMEBUFFER, "framebuffer end wraps");
  if (output.framebuffer.physical != snapshot->framebuffer.physical ||
      output.framebuffer.layout.pitch != snapshot->framebuffer.layout.pitch) {
    ++s_failures;
  }
}

static void test_edid(const BootResponses* responses, struct limine_framebuffer* frame) {
  unsigned char block[128] = {0, 255, 255, 255, 255, 255, 255, 0};
  block[18] = 1;
  block[19] = 4;
  block[21] = 30;
  block[22] = 17;
  uint32_t sum = 0;
  for (size_t i = 0; i < sizeof block; ++i) {
    sum += block[i];
  }
  block[127] = (unsigned char)((0U - sum) & 255U);
  frame->edid = block;
  frame->edid_size = sizeof block;
  BootInfo info = {0};
  expect(boot_validate(responses, &info), BOOT_OK, "EDID snapshot");
  if (info.framebuffer.monitor.width_mm != 300 || info.framebuffer.monitor.height_mm != 170) {
    ++s_failures;
  }
  --frame->edid_size;
  expect(boot_validate(responses, &info), BOOT_OK, "truncated optional EDID");
  if (info.framebuffer.monitor.width_mm != 0 || info.framebuffer.monitor.height_mm != 0) {
    ++s_failures;
  }
  frame->edid_size = sizeof block;
  ++block[127];
  expect(boot_validate(responses, &info), BOOT_OK, "optional EDID checksum");
  if (info.framebuffer.monitor.width_mm != 0 || info.framebuffer.monitor.height_mm != 0) {
    ++s_failures;
  }
  block[127] = (unsigned char)(block[127] + 29U);
  block[21] = 0;
  expect(boot_validate(responses, &info), BOOT_OK, "EDID 1.4 aspect ratio without physical size");
  if (info.framebuffer.monitor.width_mm != 0 || info.framebuffer.monitor.height_mm != 0) {
    ++s_failures;
  }
  frame->edid = NULL;
  frame->edid_size = 0;
}

static void test_date_handoff(const BootResponses* responses) {
  BootInfo info = {0};
  BootResponses copy = *responses;
  struct limine_date_at_boot_response date = {.timestamp = 0};
  expect(boot_validate(&copy, &info), BOOT_OK, "missing optional UTC");
  if (info.utc_available) {
    ++s_failures;
  }
  copy.date = &date;
  expect(boot_validate(&copy, &info), BOOT_OK, "epoch is a valid UTC timestamp");
  if (!info.utc_available || info.utc_seconds != 0) {
    ++s_failures;
  }
  date.timestamp = (int64_t)CIVIL_LAST_SECOND;
  expect(boot_validate(&copy, &info), BOOT_OK, "last valid UTC timestamp");
  date.timestamp = -1;
  if (!info.utc_available || info.utc_seconds != CIVIL_LAST_SECOND) {
    ++s_failures;
  }
  expect(boot_validate(&copy, &info), BOOT_OK, "negative optional UTC");
  if (info.utc_available || info.utc_seconds != 0) {
    ++s_failures;
  }
  date.timestamp = (int64_t)CIVIL_LAST_SECOND + 1;
  expect(boot_validate(&copy, &info), BOOT_OK, "out of range optional UTC");
  if (info.utc_available || info.utc_seconds != 0) {
    ++s_failures;
  }
}

static void test_rsdp_handoff(const BootResponses* responses) {
  BootResponses copy = *responses;
  BootInfo output = {.rsdp_physical = 17};
  copy.rsdp = NULL;
  expect(boot_validate(&copy, &output), BOOT_MISSING_RESPONSE, "missing RSDP response");
  struct limine_rsdp_response rsdp = {.address = (void*)(uintptr_t)0x5000U};
  copy.rsdp = &rsdp;
  expect(boot_validate(&copy, &output), BOOT_INVALID_ENVIRONMENT, "physical RSDP is not HHDM");
  rsdp.address = (void*)(uintptr_t)copy.hhdm->offset;
  expect(boot_validate(&copy, &output), BOOT_INVALID_ENVIRONMENT, "zero physical RSDP");
  if (output.rsdp_physical != 17) {
    ++s_failures;
  }
}

static void test_memory_commands(const BootResponses* responses) {
  char commands[][sizeof "smoke-guard-high-extra"] = {"smoke-ro",
                                                      "smoke-nx",
                                                      "smoke-unmap",
                                                      "smoke-rox",
                                                      "smoke-nx-extra",
                                                      "smoke-unmap-extra",
                                                      "smoke-guard-low",
                                                      "smoke-guard-high",
                                                      "smoke-guard-low-extra",
                                                      "smoke-guard-high-extra"};
  static const BootTestMode k_modes[] = {BOOT_TEST_WRITE_PROTECT,
                                         BOOT_TEST_EXECUTE_PROTECT,
                                         BOOT_TEST_UNMAPPED,
                                         BOOT_TEST_NONE,
                                         BOOT_TEST_NONE,
                                         BOOT_TEST_NONE,
                                         BOOT_TEST_GUARD_LOW,
                                         BOOT_TEST_GUARD_HIGH,
                                         BOOT_TEST_NONE,
                                         BOOT_TEST_NONE};
  BootResponses copy = *responses;
  for (size_t i = 0; i < sizeof k_modes / sizeof k_modes[0]; ++i) {
    struct limine_executable_cmdline_response command = {.cmdline = commands[i]};
    copy.command = &command;
    BootInfo info;
    expect(boot_validate(&copy, &info), BOOT_OK, "memory test command");
    if (info.test_mode != k_modes[i]) {
      ++s_failures;
    }
  }
}

static void test_memory_normalization(void) {
  static const uint64_t k_types[] = {LIMINE_MEMMAP_USABLE,
                                     LIMINE_MEMMAP_RESERVED,
                                     LIMINE_MEMMAP_ACPI_RECLAIMABLE,
                                     LIMINE_MEMMAP_ACPI_NVS,
                                     LIMINE_MEMMAP_BAD_MEMORY,
                                     LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE,
                                     LIMINE_MEMMAP_EXECUTABLE_AND_MODULES,
                                     LIMINE_MEMMAP_FRAMEBUFFER,
                                     LIMINE_MEMMAP_RESERVED_MAPPED,
                                     UINT64_MAX};
  static const MemoryKind k_expected[] = {MEMORY_USABLE,
                                          MEMORY_RESERVED,
                                          MEMORY_ACPI_RECLAIMABLE,
                                          MEMORY_ACPI_NVS,
                                          MEMORY_BAD,
                                          MEMORY_BOOT_RECLAIMABLE,
                                          MEMORY_KERNEL_MODULES,
                                          MEMORY_FRAMEBUFFER,
                                          MEMORY_RESERVED_MAPPED,
                                          MEMORY_RESERVED};
  enum {
    RANGE_COUNT = sizeof k_types / sizeof k_types[0]
  };
  struct limine_memmap_entry entries[RANGE_COUNT];
  struct limine_memmap_entry* pointers[RANGE_COUNT];
  MemoryRange copied[RANGE_COUNT];
  for (size_t i = 0; i < RANGE_COUNT; ++i) {
    entries[i] = (struct limine_memmap_entry){i * 4096, 4096, k_types[i]};
    pointers[i] = &entries[i];
    copied[i] = (MemoryRange){9, 7, MEMORY_BAD};
  }
  struct limine_memmap_response source = {.entry_count = RANGE_COUNT, .entries = pointers};
  size_t count = 123;
  expect(boot_normalize_memory(&source, copied, RANGE_COUNT - 1, &count),
         BOOT_BUFFER_TOO_SMALL,
         "short normalized map buffer");
  pointers[RANGE_COUNT - 1] = NULL;
  expect(boot_normalize_memory(&source, copied, RANGE_COUNT, &count),
         BOOT_INVALID_MEMORY_MAP,
         "late invalid map entry");
  pointers[RANGE_COUNT - 1] = &entries[RANGE_COUNT - 1];
  expect(boot_normalize_memory(NULL, copied, RANGE_COUNT, &count),
         BOOT_INVALID_MEMORY_MAP,
         "absent memory response");
  expect(boot_normalize_memory(&source, NULL, RANGE_COUNT, &count),
         BOOT_INVALID_ARGUMENT,
         "null copied map");
  expect(boot_normalize_memory(&source, copied, RANGE_COUNT, NULL),
         BOOT_INVALID_ARGUMENT,
         "null map count");
  if (count != 123) {
    ++s_failures;
  }
  for (size_t i = 0; i < RANGE_COUNT; ++i) {
    if (copied[i].base != 9 || copied[i].length != 7 || copied[i].kind != MEMORY_BAD) {
      ++s_failures;
    }
  }
  expect(boot_normalize_memory(&source, copied, RANGE_COUNT, &count), BOOT_OK, "copy map");
  if (count != RANGE_COUNT) {
    ++s_failures;
  }
  for (size_t i = 0; i < RANGE_COUNT; ++i) {
    entries[i].base = 0;  // The normalized copy must remain independent.
    if (copied[i].base != i * 4096 || copied[i].length != 4096 || copied[i].kind != k_expected[i]) {
      ++s_failures;
    }
  }
}

static void test_mp_handoff(void) {
  struct limine_mp_info first = {.lapic_id = 3};
  struct limine_mp_info bsp = {.lapic_id = 7};
  struct limine_mp_info last = {.lapic_id = UINT8_MAX - 1U};
  struct limine_mp_info* slots[] = {&first, &bsp, &last};
  struct limine_mp_response response = {.bsp_lapic_id = 7, .cpu_count = 3, .cpus = slots};
  BootCpuTopology value = {.count = 19, .bsp_index = 17, .lapic_ids = {11, 12, 13}};
  expect(boot_validate_topology(NULL, &value), BOOT_MISSING_RESPONSE, "missing MP response");
  expect(boot_validate_topology(&response, NULL), BOOT_INVALID_ARGUMENT, "missing MP output");
  response.flags = LIMINE_MP_RESPONSE_X86_64_X2APIC;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "x2APIC profile");
  response.flags = 0;
  response.cpu_count = BOOT_MAX_CPUS + 1;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "bounded MP count");
  response.cpu_count = 0;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "empty MP response");
  response.cpu_count = 3;
  slots[2] = NULL;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "missing AP entry");
  slots[2] = &first;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "duplicate APIC ID");
  slots[2] = &last;
  last.lapic_id = UINT8_MAX + 1U;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "APIC ID width");
  last.lapic_id = UINT8_MAX;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "broadcast APIC ID");
  last.lapic_id = UINT8_MAX - 1U;
  last.goto_address = unexpected_ap_entry;
  expect(boot_validate_topology(&response, &value),
         BOOT_INVALID_ENVIRONMENT,
         "AP already released");
  last.goto_address = NULL;
  response.bsp_lapic_id = 19;
  expect(boot_validate_topology(&response, &value), BOOT_INVALID_ENVIRONMENT, "missing BSP");
  if (value.count != 19 || value.bsp_index != 17 || value.lapic_ids[0] != 11 ||
      value.lapic_ids[1] != 12 || value.lapic_ids[2] != 13) {
    ++s_failures;
  }
  response.bsp_lapic_id = bsp.lapic_id;
  expect(boot_validate_topology(&response, &value), BOOT_OK, "BSP in the middle of the MP array");
  bsp.lapic_id = 5;
  if (value.count != 3 || value.bsp_index != 1 || value.lapic_ids[0] != 3 ||
      value.lapic_ids[1] != 7 || value.lapic_ids[2] != UINT8_MAX - 1U) {
    ++s_failures;
  }
  response.cpu_count = 1;
  response.bsp_lapic_id = first.lapic_id;
  expect(boot_validate_topology(&response, &value), BOOT_OK, "single CPU MP response");
  if (value.count != 1 || value.bsp_index != 0 || value.lapic_ids[0] != first.lapic_id) {
    ++s_failures;
  }
}

static void unexpected_ap_entry(struct limine_mp_info* cpu) {
  (void)cpu;
  ++s_failures;
}

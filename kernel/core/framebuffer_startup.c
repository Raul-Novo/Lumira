// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/framebuffer.h"
#include "../graphics/desktop.h"
#include "address_windows.h"
#include "lumira/boot.h"
#include "lumira/diagnostic.h"
#include "lumira/framebuffer.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vmm.h"
#include "startup.h"

static const uint64_t k_window = KERNEL_WINDOW_FRAMEBUFFER;
static const uint64_t k_window_bytes = UINT64_C(256) * 1024 * 1024;
static Framebuffer s_frame;

bool kernel_framebuffer_prepare(const BootInfo* info,
                                Vmm* virtual_memory,
                                const MemoryRange* ranges,
                                size_t count) {
  const BootFramebuffer* boot = &info->framebuffer;
  size_t bytes;
  if (!framebuffer_footprint(&boot->layout, &bytes) || bytes > k_window_bytes) {
    return false;
  }
  BootFramebufferAperture aperture;
  if (boot_framebuffer_aperture(ranges, count, boot->physical, bytes, &aperture) != BOOT_OK ||
      aperture.bytes > k_window_bytes) {
    return false;
  }

  // The boot caller owns the inactive root. A partial map is never activated.
  for (uint64_t page = 0; page < aperture.bytes; page += PMM_PAGE_SIZE) {
    VmmMapping mapping;
    if (vmm_map_framebuffer(virtual_memory, k_window + page, aperture.base + page) != VMM_OK ||
        vmm_query(virtual_memory, k_window + page, &mapping) != VMM_OK ||
        mapping.physical != aperture.base + page || mapping.access != VMM_READ_WRITE ||
        mapping.type != VMM_WRITE_COMBINING) {
      return false;
    }
  }
  uint64_t offset = boot->physical - aperture.base;
  s_frame = (Framebuffer){(volatile uint8_t*)(uintptr_t)(k_window + offset), bytes, boot->layout};
  return true;
}

const Framebuffer* kernel_framebuffer_target(void) {
  return &s_frame;
}

bool kernel_framebuffer_draw(void) {
  if (s_frame.pixels == NULL || !desktop_draw(&s_frame)) {
    return false;
  }
  x64_framebuffer_flush();
  static const char k_ready[] = "FRAMEBUFFER:READY\r\n";
  diag_write(k_ready, sizeof k_ready - 1);
  return true;
}

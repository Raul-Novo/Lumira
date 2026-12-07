// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../graphics/wallpaper.h"
#include "address_windows.h"
#include "lumira/boot.h"
#include "lumira/diagnostic.h"
#include "lumira/framebuffer.h"
#include "lumira/memory_map.h"
#include "lumira/vmm.h"
#include "module_startup.h"
#include "startup.h"

static const uint64_t k_wallpaper_window = KERNEL_WINDOW_WALLPAPER;
static FrameBgrImage s_wallpaper;

bool kernel_wallpaper_prepare(const BootInfo* info,
                              Vmm* virtual_memory,
                              const MemoryRange* ranges,
                              size_t count,
                              uint64_t image_size) {
  KernelModule module;
  KernelModuleStatus status = kernel_module_lookup(info,
                                                   ranges,
                                                   count,
                                                   image_size,
                                                   "lumira-wallpaper-v1",
                                                   WALLPAPER_MAX_BYTES,
                                                   &module);
  if (status == KERNEL_MODULE_ABSENT) {
    return true;
  }
  if (status == KERNEL_MODULE_INVALID) {
    static const char k_rejected[] = "WALLPAPER:REJECTED:MODULE\r\n";
    diag_write(k_rejected, sizeof k_rejected - 1);
    return true;
  }
  if (status == KERNEL_MODULE_RANGE) {
    static const char k_rejected[] = "WALLPAPER:REJECTED:RANGE\r\n";
    diag_write(k_rejected, sizeof k_rejected - 1);
    return true;
  }
  FrameBgrImage image;
  if (!wallpaper_open(module.borrowed, module.bytes, &image)) {
    static const char k_rejected[] = "WALLPAPER:REJECTED:FORMAT\r\n";
    diag_write(k_rejected, sizeof k_rejected - 1);
    return true;
  }
  if (!kernel_module_map(virtual_memory, k_wallpaper_window, &module)) {
    static const char k_failure[] = "WALLPAPER:FAIL:MAP\r\n";
    diag_write(k_failure, sizeof k_failure - 1);
    return false;  // The caller discards a partially prepared, inactive root.
  }
  image.pixels = (const uint8_t*)(uintptr_t)(k_wallpaper_window + WALLPAPER_HEADER_BYTES);
  s_wallpaper = image;
  return true;
}

const FrameBgrImage* kernel_wallpaper_get(void) {
  return s_wallpaper.pixels != NULL ? &s_wallpaper : NULL;
}

// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/memory_map.h"
#include "lumira/pmm.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

typedef struct NativeProbeFile {
  size_t bytes;
  uint64_t span;
} NativeProbeFile;

// Used only by smoke boots. Maps the independently linked application file.
[[nodiscard]] bool kernel_native_probe_prepare(const BootInfo* info,
                                               Vmm* kernel,
                                               const MemoryRange* ranges,
                                               size_t count,
                                               uint64_t image_size,
                                               NativeProbeFile* out);
// Exercise process lifecycle, including reclamation. Release the source alias.
[[nodiscard]] bool kernel_native_probe_run(Vmm* kernel,
                                           VmArena* arena,
                                           Pmm* physical,
                                           uint64_t direct_map,
                                           const NativeProbeFile* file);

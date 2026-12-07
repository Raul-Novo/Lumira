// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/input.h"
#include "lumira/memory_map.h"
#include "lumira/ps2.h"
#include "lumira/scheduler.h"
#include "lumira/vmm.h"
#include "startup.h"

// BSP with IF=0. Prepare optional 8042 routing and own the MMIO mappings.
void kernel_input_prepare(Vmm* virtual_memory,
                          const PlatformBootInfo* platform,
                          const MemoryRange* ranges,
                          size_t count);
// BSP, IF=0, after scheduler and clock initialization. The desktop owns
// the shared wake event and keeps it alive until kernel_input_stop returns.
// A NULL event enables polling.
[[nodiscard]] bool kernel_input_start(Scheduler* scheduler, KernelEvent* wake);
void kernel_input_stop(void);

[[nodiscard]] Ps2ReadResult kernel_input_read(InputEvent* out_event);
[[nodiscard]] bool kernel_input_interrupt_driven(void);

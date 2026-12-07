// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/boot.h"
#include "lumira/memory_map.h"
#include "lumira/scheduler.h"
#include "lumira/session_clock.h"
#include "lumira/user_image.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

// Before boot retirement, install the optional native clock images read-only.
[[nodiscard]] bool kernel_clock_service_prepare(const BootInfo* info,
                                                Vmm* kernel,
                                                const MemoryRange* ranges,
                                                size_t count,
                                                uint64_t image_size);
// Once on the BSP after timer preemption is enabled. Missing service leaves
// the desktop's kernel clock available. The supervisor owns its processes.
void kernel_clock_service_schedule(Scheduler* scheduler,
                                   VmArena* arena,
                                   const UserImageMemory* memory);
// BSP with IF=0. Reap the supervisor's kernel stack after it returns.
void kernel_clock_service_collect(void);

// BSP with IF=0. The desktop owns the optional shared wake event and must
// detach it before release. NULL detaches. Publishers never enter the UI.
void kernel_clock_service_watch(KernelEvent* wake);
[[nodiscard]] SessionClockSample kernel_clock_service_sample(void);

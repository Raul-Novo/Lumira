// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/scheduler.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

typedef struct SmpExecutionTarget {
  Scheduler* scheduler;
  uint32_t id;
} SmpExecutionTarget;

// Boot smoke only, BSP with IF=0. targets contains all online AP queues.
// Verifies exclusive ownership and an actual TLB shootdown on worker stacks.
[[nodiscard]] bool kernel_smp_execution_probe(Vmm* vmm,
                                              VmArena* arena,
                                              const SmpExecutionTarget* targets,
                                              size_t count);

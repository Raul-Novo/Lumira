// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lumira/pmm.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"

// BSP smoke only. IF=0 after the kernel root, arena and SMP are ready.
[[nodiscard]] bool
kernel_user_probe(Vmm* kernel, VmArena* arena, Pmm* physical, uint64_t direct_map);
